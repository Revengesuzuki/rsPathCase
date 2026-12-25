// Spike: run a program, watch its path syscalls, compare names that were not
// found with what is really on disk. Linux x86_64 only.
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
namespace fs = std::filesystem;
using std::string;

struct Call { const char* name; int nr; int dirArg; int pathArg; bool opens; };
static const Call kCalls[] = {
  {"open", SYS_open, -1, 0, true},          {"openat", SYS_openat, 0, 1, true},
  {"openat2", SYS_openat2, 0, 1, true},     {"stat", SYS_stat, -1, 0, false},
  {"lstat", SYS_lstat, -1, 0, false},       {"newfstatat", SYS_newfstatat, 0, 1, false},
  {"statx", SYS_statx, 0, 1, false},        {"access", SYS_access, -1, 0, false},
  {"faccessat", SYS_faccessat, 0, 1, false},{"faccessat2", SYS_faccessat2, 0, 1, false},
  {"readlink", SYS_readlink, -1, 0, false}, {"readlinkat", SYS_readlinkat, 0, 1, false},
  {"execve", SYS_execve, -1, 0, true},      {"chdir", SYS_chdir, -1, 0, true},
};
static const Call* find(long nr) { for (auto& c : kCalls) if (c.nr == nr) return &c; return nullptr; }

static void installFilter() {
  std::vector<sock_filter> f;
  f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)));
  for (auto& c : kCalls) {
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)c.nr, 0, 1));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRACE));
  }
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
  sock_fprog p{(unsigned short)f.size(), f.data()};
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p)) {
    perror("seccomp"); _exit(126);
  }
}

static std::optional<string> readStr(pid_t pid, unsigned long addr) {
  string s; char buf[256];
  while (s.size() < 4096) {
    size_t n = std::min<size_t>(sizeof buf, 4096 - (addr & 4095));
    iovec l{buf, n}, r{(void*)addr, n};
    ssize_t got = process_vm_readv(pid, &l, 1, &r, 1, 0);
    if (got <= 0) return std::nullopt;
    if (void* z = memchr(buf, 0, got)) { s.append(buf, (char*)z - buf); return s; }
    s.append(buf, got); addr += got;
  }
  return std::nullopt;
}
static string link(const string& p) { std::error_code e; auto r = fs::read_symlink(p, e); return e ? "" : r.string(); }
static string lower(string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

// Walk the path one component at a time. Returns the on-disk spelling when the
// only thing wrong is letter case; empty when the file is missing for real.
static string realName(const string& path) {
  string cur = "/"; bool differs = false; size_t i = 0;
  while (i < path.size()) {
    size_t j = path.find('/', i); if (j == string::npos) j = path.size();
    string part = path.substr(i, j - i); i = j + 1;
    if (part.empty() || part == ".") continue;
    string next = cur + (cur.back() == '/' ? "" : "/") + part;
    struct stat st;
    if (lstat(next.c_str(), &st) == 0) { cur = next; continue; }
    std::error_code e; string hit;
    for (auto& d : fs::directory_iterator(cur, e))
      if (lower(d.path().filename()) == lower(part)) { hit = d.path().filename(); break; }
    if (hit.empty()) return "";
    cur += (cur.back() == '/' ? "" : "/") + hit; differs = true;
  }
  return differs ? cur : "";
}

struct Finding { string real, call, comm; int count = 0; bool opened = false; long order = 0; };

int main(int argc, char** argv) {
  string root, out; int a = 1; bool keep = false;
  for (; a < argc && argv[a][0] == '-'; ++a) {
    if (!strcmp(argv[a], "--")) { ++a; break; }
    if (!strcmp(argv[a], "--root")) root = argv[++a];
    else if (!strcmp(argv[a], "--out")) out = argv[++a];
    else if (!strcmp(argv[a], "--keep-going")) keep = true;
  }
  if (a >= argc) { fprintf(stderr, "usage: spike [--root DIR] [--out FILE] -- cmd...\n"); return 2; }
  root = fs::canonical(root.empty() ? "." : root);
  int pp[2]; if (pipe(pp)) return 2;
  pid_t child = fork();
  if (!child) {
    char c; close(pp[1]); if (read(pp[0], &c, 1) != 1) _exit(126); close(pp[0]);
    installFilter(); execvp(argv[a], argv + a); perror(argv[a]); _exit(127);
  }
  close(pp[0]);
  long opt = PTRACE_O_TRACESECCOMP | PTRACE_O_TRACEFORK | PTRACE_O_TRACEVFORK | PTRACE_O_TRACECLONE |
             PTRACE_O_TRACEEXEC | PTRACE_O_TRACESYSGOOD | PTRACE_O_EXITKILL;
  if (ptrace(PTRACE_SEIZE, child, 0, opt)) { perror("seize"); return 2; }
  if (write(pp[1], "x", 1) != 1) return 2; close(pp[1]);

  struct Pending { const Call* c; string path; unsigned long oldArg = 0; bool fixed = false; };
  std::map<pid_t, Pending> redo;
  std::map<pid_t, Pending> pend;
  std::map<string, Finding> found;
  std::map<string, long> okPaths;   // path -> order of last success
  long calls = 0, misses = 0, unread = 0, order = 0; int exitCode = 0;
  for (int st;;) {
    pid_t pid = waitpid(-1, &st, __WALL);
    if (pid < 0) { if (errno == EINTR) continue; break; }
    if (WIFEXITED(st) || WIFSIGNALED(st)) {
      if (pid == child) exitCode = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
      pend.erase(pid); continue;
    }
    int sig = WSTOPSIG(st), ev = st >> 16;
    if (ev == PTRACE_EVENT_SECCOMP) {
      user_regs_struct r; ptrace(PTRACE_GETREGS, pid, 0, &r);
      unsigned long args[] = {r.rdi, r.rsi, r.rdx};
      const Call* c = find(r.orig_rax);
      auto s = c ? readStr(pid, args[c->pathArg]) : std::nullopt;
      if (auto rd = redo.find(pid); rd != redo.end()) {
        pend[pid] = rd->second; redo.erase(rd); ptrace(PTRACE_SYSCALL, pid, 0, 0); continue;
      }
      ++calls;
      if (!s) ++unread;
      if (s && !s->empty()) {
        string p = *s;
        if (p[0] != '/') {
          int fd = c->dirArg >= 0 ? (int)args[c->dirArg] : AT_FDCWD;
          string base = fd == AT_FDCWD ? link("/proc/" + std::to_string(pid) + "/cwd")
                                       : link("/proc/" + std::to_string(pid) + "/fd/" + std::to_string(fd));
          p = base + "/" + p;
        }
        pend[pid] = {c, p};
        ptrace(PTRACE_SYSCALL, pid, 0, 0); continue;
      }
      ptrace(PTRACE_CONT, pid, 0, 0); continue;
    }
    if (sig == (SIGTRAP | 0x80)) {
      auto it = pend.find(pid);
      if (it != pend.end()) {
        user_regs_struct r; ptrace(PTRACE_GETREGS, pid, 0, &r);
        long rv = (long)r.rax; ++order;
        auto& [c, p, oldArg, fixed] = it->second;
        auto argReg = [&](user_regs_struct& q) -> unsigned long long& { return c->pathArg == 0 ? q.rdi : q.rsi; };
        if (fixed) {   // second try is done: put the caller's register back
          argReg(r) = oldArg; ptrace(PTRACE_SETREGS, pid, 0, &r);
          pend.erase(it); ptrace(PTRACE_CONT, pid, 0, 0); continue;
        }
        if (rv >= 0) okPaths[fs::path(p).lexically_normal()] = order;
        else if (rv == -ENOENT) {
          ++misses;
          string real = realName(p);
          if (!real.empty()) {
            auto& f = found[p];
            if (!f.count) {
              f.real = real; f.call = c->name; f.order = order;
              std::ifstream cm("/proc/" + std::to_string(pid) + "/comm"); std::getline(cm, f.comm);
            }
            ++f.count; f.opened |= c->opens;
            bool in = real.compare(0, root.size() + 1, root + "/") == 0;
            if (keep && in && c->nr != SYS_execve) {
              // Repeat the call with the on-disk name, stored below the red zone.
              unsigned long at = (r.rsp - 1024 - real.size()) & ~15ul;
              iovec l{(void*)real.c_str(), real.size() + 1}, rm{(void*)at, real.size() + 1};
              if (process_vm_writev(pid, &l, 1, &rm, 1, 0) == (ssize_t)real.size() + 1) {
                redo[pid] = {c, p, (unsigned long)argReg(r), true};
                argReg(r) = at; r.rax = c->nr; r.rip -= 2;
                ptrace(PTRACE_SETREGS, pid, 0, &r);
              }
            }
          }
        }
        pend.erase(it);
      }
      ptrace(PTRACE_CONT, pid, 0, 0); continue;
    }
    if (ev == PTRACE_EVENT_STOP) {
      bool group = sig == SIGSTOP || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU;
      ptrace(group ? PTRACE_LISTEN : PTRACE_CONT, pid, 0, 0); continue;
    }
    if (ev) { ptrace(PTRACE_CONT, pid, 0, 0); continue; }
    ptrace(PTRACE_CONT, pid, 0, sig);
  }

  FILE* o = out.empty() ? stderr : fopen(out.c_str(), "w");
  int inRoot = 0;
  for (auto& [p, f] : found) {
    // Was the request satisfied by another spelling or another directory later?
    string why = "-", name = fs::path(p).filename();
    if (auto k = okPaths.find(fs::path(f.real).lexically_normal()); k != okPaths.end()) why = "real-name-also-used";
    for (auto& [q, n] : okPaths) {
      if (n < f.order) continue;
      string qn = fs::path(q).filename();
      if (qn == name) { why = "same-name-found-elsewhere"; break; }
      if (qn.size() > name.size() && qn.compare(0, name.size() + 1, name + ".") == 0) { why = "found-with-extension"; break; }
    }
    bool in = f.real.compare(0, root.size() + 1, root + "/") == 0; inRoot += in;
    fprintf(o, "%s\t%s\t%s\t%d\t%s\t%s\t%s\n", in ? "project" : "outside", f.opened ? "open" : "check", f.call.c_str(),
            f.count, why.c_str(), p.c_str(), f.real.c_str());
  }
  fprintf(o, "# calls=%ld enoent=%ld unread=%ld case=%zu in_project=%d exit=%d\n", calls, misses, unread, found.size(), inRoot, exitCode);
  return inRoot ? 1 : exitCode;
}
