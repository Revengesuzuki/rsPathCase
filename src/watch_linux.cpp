// Linux: ptrace, with a seccomp filter so that only path calls stop the program.
#include "watch.hpp"

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <optional>

namespace {

struct Call {
  const char* name;
  long nr;
  int dirArg;     // -1 when relative paths start at the current folder
  int pathArg;
  int flagsArg;   // open flags, -1 when there are none
  bool checkOnly;
};

constexpr Call kCalls[] = {
    {"open", SYS_open, -1, 0, 1, false},
    {"creat", SYS_creat, -1, 0, -1, false},
    {"openat", SYS_openat, 0, 1, 2, false},
    {"openat2", SYS_openat2, 0, 1, 2, false},
    {"execve", SYS_execve, -1, 0, -1, false},
    {"execveat", SYS_execveat, 0, 1, -1, false},
    {"chdir", SYS_chdir, -1, 0, -1, false},
    {"truncate", SYS_truncate, -1, 0, -1, false},
    {"stat", SYS_stat, -1, 0, -1, true},
    {"lstat", SYS_lstat, -1, 0, -1, true},
    {"newfstatat", SYS_newfstatat, 0, 1, -1, true},
    {"statx", SYS_statx, 0, 1, -1, true},
    {"access", SYS_access, -1, 0, -1, true},
    {"faccessat", SYS_faccessat, 0, 1, -1, true},
    {"faccessat2", SYS_faccessat2, 0, 1, -1, true},
    {"readlink", SYS_readlink, -1, 0, -1, true},
    {"readlinkat", SYS_readlinkat, 0, 1, -1, true},
};

const Call* findCall(long nr) {
  for (auto& c : kCalls)
    if (c.nr == nr) return &c;
  return nullptr;
}

bool installFilter() {
  std::vector<sock_filter> f;
  f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)));
  f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0));
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
  f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)));
  // Opens made through io_uring are invisible to ptrace. Without it, programs use the normal calls.
  f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_io_uring_setup, 0, 1));
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS));
  for (auto& c : kCalls) {
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)c.nr, 0, 1));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRACE));
  }
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
  sock_fprog p{(unsigned short)f.size(), f.data()};
  return !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) && !prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p);
}

bool readMemory(pid_t pid, unsigned long at, void* to, size_t n) {
  iovec l{to, n}, r{(void*)at, n};
  return process_vm_readv(pid, &l, 1, &r, 1, 0) == (ssize_t)n;
}

std::optional<std::string> readString(pid_t pid, unsigned long at) {
  std::string s;
  char buf[512];
  while (s.size() < 4096) {
    size_t n = std::min<size_t>(sizeof buf, 4096 - (at & 4095));   // stay inside one page
    if (!readMemory(pid, at, buf, n)) return std::nullopt;
    if (void* z = std::memchr(buf, 0, n)) return s.append(buf, (char*)z - buf);
    s.append(buf, n);
    at += n;
  }
  return std::nullopt;
}

// /proc/PID/mem also reaches read-only pages, where string literals live.
bool writeMemory(pid_t pid, unsigned long at, const std::string& bytes) {
  int fd = open(("/proc/" + std::to_string(pid) + "/mem").c_str(), O_WRONLY | O_CLOEXEC);
  if (fd < 0) return false;
  bool ok = pwrite(fd, bytes.data(), bytes.size(), (off_t)at) == (ssize_t)bytes.size();
  close(fd);
  return ok;
}

std::string readLink(const std::string& p) {
  std::error_code ec;
  auto r = std::filesystem::read_symlink(p, ec);
  return ec ? "" : r.string();
}

std::string proc(pid_t pid, const char* what) { return "/proc/" + std::to_string(pid) + "/" + what; }

// Puts the on-disk case into the string the program passed. Only letters change,
// so the length stays the same. Empty when the two do not line up.
std::string respell(const std::string& raw, const std::string& real) {
  std::string out = raw;
  size_t r = raw.size(), d = real.size();
  auto last = [](const std::string& s, size_t& end, size_t& len) {
    while (end && s[end - 1] == '/') --end;
    size_t start = end;
    while (start && s[start - 1] != '/') --start;
    len = end - start;
    end = start;
    return len > 0;
  };
  size_t rl, dl;
  while (last(raw, r, rl)) {
    if (rl == 1 && raw[r] == '.') continue;
    if (!last(real, d, dl) || rl != dl) return "";
    if (foldCase(raw.substr(r, rl)) != foldCase(real.substr(d, dl))) return "";
    out.replace(r, rl, real, d, dl);
  }
  return out == raw ? "" : out;
}

volatile sig_atomic_t gStop = 0;
void onTick(int) {}
void onTerm(int) { gStop = 1; }

class Tracer {
 public:
  Tracer(const WatchOptions& o, const Disk& d, Recorder& r) : options_(o), disk_(d), recorder_(r) {}
  WatchResult run();

 private:
  struct Pending {
    const Call* call = nullptr;
    std::string raw, path;
    unsigned long at = 0;     // where the program keeps the string
    bool creates = false;
    bool repeat = false;      // second try with the real name
  };
  struct Task {
    pid_t group = 0;
    std::optional<Pending> pending;
  };
  struct Group {
    int id = 0;
    std::string program;
    bool foreign = false;     // sees another file tree, or cannot be watched
  };

  Task& task(pid_t tid);
  Group& group(pid_t tid) { return groups_[task(tid).group]; }
  void inspect(pid_t tid);
  void onCall(pid_t tid);
  void onReturn(pid_t tid);
  void onExec(pid_t tid);
  void onExit(pid_t tid);
  void signalAll(int sig);
  bool start(int& errorPipe);

  const WatchOptions& options_;
  const Disk& disk_;
  Recorder& recorder_;
  WatchResult result_;
  pid_t main_ = 0;
  int nextId_ = 0;
  std::string ownMounts_ = readLink("/proc/self/ns/mnt");
  std::unordered_map<pid_t, Task> tasks_;
  std::unordered_map<pid_t, Group> groups_;
};

Tracer::Task& Tracer::task(pid_t tid) {
  Task& t = tasks_[tid];
  if (!t.group) {
    std::ifstream f(proc(tid, "status"));
    for (std::string line; std::getline(f, line);)
      if (line.rfind("Tgid:", 0) == 0) t.group = (pid_t)std::strtol(line.c_str() + 5, nullptr, 10);
    if (!t.group) t.group = tid;
    if (!groups_.count(t.group)) {
      groups_[t.group].id = ++nextId_;
      inspect(tid);
    }
  }
  return t;
}

void Tracer::inspect(pid_t tid) {
  Group& g = groups_[tasks_[tid].group];
  std::ifstream f(proc(tid, "comm"));
  std::getline(f, g.program);
  std::string root = readLink(proc(tid, "root")), mounts = readLink(proc(tid, "ns/mnt"));
  g.foreign = (!root.empty() && root != "/") || (!mounts.empty() && mounts != ownMounts_);
  if (g.foreign) result_.gaps.insert(g.program + " ran in its own file tree (container or chroot) and was not checked");
}

void Tracer::onExec(pid_t tid) {
  // When a side thread calls exec it takes over the id of the main one.
  unsigned long former = 0;
  ptrace(PTRACE_GETEVENTMSG, tid, 0, &former);
  if (former && (pid_t)former != tid) {
    auto it = tasks_.find((pid_t)former);
    if (it != tasks_.end()) {
      auto pending = std::move(it->second.pending);
      tasks_.erase(it);
      task(tid).pending = std::move(pending);
    }
  }
  task(tid);
  inspect(tid);
  user_regs_struct r;
  if (!ptrace(PTRACE_GETREGS, tid, 0, &r) && r.cs != 0x33)
    result_.gaps.insert(group(tid).program + " is a 32-bit program and was not checked");
}

void Tracer::onCall(pid_t tid) {
  Task& t = task(tid);
  if (t.pending && t.pending->repeat) return;   // our own second try

  user_regs_struct r;
  if (ptrace(PTRACE_GETREGS, tid, 0, &r)) return;
  const unsigned long args[] = {r.rdi, r.rsi, r.rdx, r.r10};
  const Call* c = findCall((long)r.orig_rax);
  Group& g = group(tid);
  if (!c || g.foreign) return;

  Pending p;
  p.call = c;
  p.at = args[c->pathArg];
  auto raw = readString(tid, p.at);
  if (raw && raw->empty()) return;    // works on the descriptor itself
  if (raw) {
    p.raw = *raw;
    p.path = p.raw;
    if (p.raw[0] != '/') {
      int fd = c->dirArg < 0 ? AT_FDCWD : (int)args[c->dirArg];
      std::string base = readLink(fd == AT_FDCWD ? proc(tid, "cwd") : proc(tid, "fd/") + std::to_string(fd));
      p.path = base.empty() || base[0] != '/' ? "" : base + "/" + p.raw;
    }
  }
  // Outside the root the result matters only while a mismatch waits for an explanation.
  if (!p.path.empty() && !disk_.covers(p.path) && !recorder_.waiting(g.id)) {
    recorder_.pass(g.id);
    return;
  }
  if (c->nr == SYS_creat) p.creates = true;
  if (c->flagsArg >= 0) {
    std::uint64_t flags = args[c->flagsArg];
    if (c->nr == SYS_openat2 && !readMemory(tid, args[2], &flags, sizeof flags)) flags = 0;
    p.creates = flags & O_CREAT;
  }
  t.pending = std::move(p);
}

void Tracer::onReturn(pid_t tid) {
  Task& t = task(tid);
  if (!t.pending) return;
  Pending p = std::move(*t.pending);
  t.pending.reset();
  if (p.repeat) { writeMemory(tid, p.at, p.raw); return; }

  user_regs_struct r;
  if (ptrace(PTRACE_GETREGS, tid, 0, &r)) return;
  long rv = (long)r.rax;
  Group& g = group(tid);
  if (p.path.empty()) {
    // A bad pointer or descriptor, or a name no disk accepts, is the program's own mistake.
    if (rv != -EFAULT && rv != -EBADF && rv != -ENAMETOOLONG) result_.gaps.insert("some paths of " + g.program + " could not be read");
    return;
  }
  if (rv < 0 && rv != -ENOENT) {
    // The name was fine, something else was wrong.
    if (rv != -EEXIST && rv != -EACCES && rv != -EISDIR && rv != -EINVAL && rv != -EPERM) return;
  }

  Request q;
  q.process = g.id;
  q.program = g.program;
  q.path = p.path;
  q.call = p.call->name;
  q.checkOnly = p.call->checkOnly;
  q.creates = p.creates;
  q.found = rv != -ENOENT;
  std::string real = recorder_.add(q);

  if (real.empty() || !options_.keepGoing || p.call->nr == SYS_execve || p.call->nr == SYS_execveat) return;
  std::string fixed = respell(p.raw, real);
  if (fixed.empty() || !writeMemory(tid, p.at, fixed)) return;
  // Step back onto the syscall instruction and run it again.
  r.rax = (unsigned long long)p.call->nr;
  r.rip -= 2;
  if (ptrace(PTRACE_SETREGS, tid, 0, &r)) { writeMemory(tid, p.at, p.raw); return; }
  if (!q.checkOnly) recorder_.served(q.process);
  p.repeat = true;
  t.pending = std::move(p);
}

void Tracer::onExit(pid_t tid) {
  auto it = tasks_.find(tid);
  if (it == tasks_.end()) return;
  pid_t g = it->second.group;
  tasks_.erase(it);
  if (g == tid) groups_.erase(g);
}

void Tracer::signalAll(int sig) {
  std::set<pid_t> all{main_};
  for (auto& [tid, t] : tasks_) all.insert(t.group ? t.group : tid);
  for (pid_t p : all)
    if (p > 0) kill(p, sig);
}

bool Tracer::start(int& errorPipe) {
  int go[2], err[2];
  if (pipe2(go, O_CLOEXEC) || pipe2(err, O_CLOEXEC)) {
    result_.error = std::string("pipe: ") + std::strerror(errno);
    return false;
  }
  std::vector<char*> argv;
  for (auto& a : options_.command) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);

  main_ = fork();
  if (main_ < 0) { result_.error = std::string("fork: ") + std::strerror(errno); return false; }
  if (main_ == 0) {
    char c;
    close(go[1]);
    if (read(go[0], &c, 1) != 1) _exit(126);
    int why[2] = {0, 0};
    if (!installFilter()) why[0] = 1;
    else execvp(argv[0], argv.data());
    why[1] = errno;
    if (write(err[1], why, sizeof why) < 0) _exit(126);
    _exit(127);
  }
  close(go[0]);
  close(err[1]);
  errorPipe = err[0];
  long opt = PTRACE_O_TRACESECCOMP | PTRACE_O_TRACEFORK | PTRACE_O_TRACEVFORK | PTRACE_O_TRACECLONE |
             PTRACE_O_TRACEEXEC | PTRACE_O_TRACESYSGOOD | PTRACE_O_EXITKILL;
  if (ptrace(PTRACE_SEIZE, main_, 0, opt)) {
    result_.error = std::string("this system does not allow watching a program (ptrace: ") + std::strerror(errno) + ")";
    close(go[1]);
    waitpid(main_, nullptr, 0);
    return false;
  }
  bool sent = write(go[1], "x", 1) == 1;
  close(go[1]);
  return sent;
}

WatchResult Tracer::run() {
  int errorPipe = -1;
  if (!start(errorPipe)) return result_;

  // Ctrl+C goes to the program. We stay to write the report.
  struct sigaction ignore{}, tick{}, term{};
  ignore.sa_handler = SIG_IGN;
  tick.sa_handler = onTick;
  term.sa_handler = onTerm;
  sigaction(SIGINT, &ignore, nullptr);
  sigaction(SIGQUIT, &ignore, nullptr);
  sigaction(SIGALRM, &tick, nullptr);
  sigaction(SIGTERM, &term, nullptr);
  itimerval every{{0, 200000}, {0, 200000}};
  setitimer(ITIMER_REAL, &every, nullptr);

  using Clock = std::chrono::steady_clock;
  auto begin = Clock::now();
  std::optional<Clock::time_point> asked, mainGone;
  bool killed = false;

  for (;;) {
    auto now = Clock::now();
    if (!asked && !mainGone &&
        (gStop || (options_.timeLimit && now - begin >= std::chrono::seconds(options_.timeLimit)))) {
      result_.timedOut = !gStop;
      asked = now;
      signalAll(SIGTERM);
    }
    if (!killed && ((asked && now - *asked > std::chrono::seconds(2)) ||
                    (mainGone && now - *mainGone > std::chrono::seconds(2)))) {
      if (mainGone && !asked)
        result_.gaps.insert("processes left in the background were stopped");
      killed = true;
      signalAll(SIGKILL);
    }

    int st;
    pid_t tid = waitpid(-1, &st, __WALL);
    if (tid < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (WIFEXITED(st) || WIFSIGNALED(st)) {
      if (tid == main_) {
        if (WIFEXITED(st)) result_.exitCode = WEXITSTATUS(st);
        else result_.signal = WTERMSIG(st);
        mainGone = Clock::now();
      }
      onExit(tid);
      continue;
    }

    int sig = WSTOPSIG(st), event = st >> 16;
    if (event == PTRACE_EVENT_SECCOMP) {
      onCall(tid);
      ptrace(task(tid).pending ? PTRACE_SYSCALL : PTRACE_CONT, tid, 0, 0);
    } else if (sig == (SIGTRAP | 0x80)) {
      onReturn(tid);
      ptrace(PTRACE_CONT, tid, 0, 0);
    } else if (event == PTRACE_EVENT_STOP) {
      bool job = sig == SIGSTOP || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU;
      task(tid);
      ptrace(job ? PTRACE_LISTEN : PTRACE_CONT, tid, 0, 0);
    } else if (event) {
      if (event == PTRACE_EVENT_EXEC) onExec(tid);
      // The exit stop of the call still has to be seen.
      ptrace(task(tid).pending ? PTRACE_SYSCALL : PTRACE_CONT, tid, 0, 0);
    } else {
      ptrace(task(tid).pending ? PTRACE_SYSCALL : PTRACE_CONT, tid, 0, sig);
    }
  }
  itimerval off{};
  setitimer(ITIMER_REAL, &off, nullptr);

  int why[2];
  if (read(errorPipe, why, sizeof why) == (ssize_t)sizeof why)
    result_.error = why[0] ? std::string("this system does not allow watching a program (seccomp: ") + std::strerror(why[1]) + ")"
                           : "cannot start " + options_.command[0] + ": " + std::strerror(why[1]);
  close(errorPipe);
  return result_;
}

}  // namespace

WatchResult watch(const WatchOptions& options, const Disk& disk, Recorder& recorder) {
  return Tracer(options, disk, recorder).run();
}
