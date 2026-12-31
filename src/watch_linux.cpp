// Linux: a seccomp filter holds the program at each path call until we have looked at it.
// The kernel hands us those calls as notifications. Where it cannot, they arrive as ptrace
// stops, which are slower. ptrace also follows child processes.
#include "outside_linux.hpp"
#include "watch.hpp"

#include <elf.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <thread>

#ifndef SECCOMP_IOCTL_NOTIF_SET_FLAGS   // Linux 6.6
#define SECCOMP_IOCTL_NOTIF_SET_FLAGS SECCOMP_IOW(4, __u64)
#define SECCOMP_USER_NOTIF_FD_SYNC_WAKE_UP (1UL << 0)
#endif
#ifndef SECCOMP_FILTER_FLAG_WAIT_KILLABLE_RECV   // Linux 5.19
#define SECCOMP_FILTER_FLAG_WAIT_KILLABLE_RECV (1UL << 5)
#endif

namespace {

enum Does { Open, Check, Make, Rename, Remove };   // Make and Rename put a new name on the disk
constexpr int kAlways = -1, kNever = -2;

struct Call {
  const char* name;
  long nr;
  int dirArg;     // -1 when relative paths start at the current folder
  int pathArg;
  Does does;
  int flagsArg = -1;   // open flags, -1 when there are none
  int follows = kAlways;   // a link at the end of the path, or where the flag is that says no
  int followsIf = -1;      // or where the flag is that says yes
};

// A call with two paths has two lines, the old name first.
constexpr Call kCalls[] = {
#ifdef __x86_64__   // ARM never had these
    {"open", SYS_open, -1, 0, Open, 1},
    {"creat", SYS_creat, -1, 0, Make},
    {"stat", SYS_stat, -1, 0, Check},
    {"lstat", SYS_lstat, -1, 0, Check, -1, kNever},
    {"access", SYS_access, -1, 0, Check},
    {"readlink", SYS_readlink, -1, 0, Check, -1, kNever},
    {"mkdir", SYS_mkdir, -1, 0, Make, -1, kNever},
    {"rename", SYS_rename, -1, 0, Open, -1, kNever},
    {"rename", SYS_rename, -1, 1, Rename, -1, kNever},
    {"link", SYS_link, -1, 0, Open, -1, kNever},
    {"link", SYS_link, -1, 1, Make, -1, kNever},
    {"symlink", SYS_symlink, -1, 1, Make, -1, kNever},
    {"mknod", SYS_mknod, -1, 0, Make, -1, kNever},
    {"unlink", SYS_unlink, -1, 0, Remove, -1, kNever},
    {"rmdir", SYS_rmdir, -1, 0, Remove, -1, kNever},
    {"chmod", SYS_chmod, -1, 0, Open},
    {"chown", SYS_chown, -1, 0, Open},
    {"lchown", SYS_lchown, -1, 0, Open, -1, kNever},
    {"utime", SYS_utime, -1, 0, Open},
    {"utimes", SYS_utimes, -1, 0, Open},
    {"futimesat", SYS_futimesat, 0, 1, Open},
#endif
    {"openat", SYS_openat, 0, 1, Open, 2},
    {"openat2", SYS_openat2, 0, 1, Open, 2},
    {"execve", SYS_execve, -1, 0, Open},
    {"execveat", SYS_execveat, 0, 1, Open},
    {"chdir", SYS_chdir, -1, 0, Open},
    {"inotify_add_watch", SYS_inotify_add_watch, -1, 1, Open},
    {"truncate", SYS_truncate, -1, 0, Open},
    {"name_to_handle_at", SYS_name_to_handle_at, 0, 1, Open, -1, kNever, 4},
    {"open_tree", 428, 0, 1, Open, -1, 2},
    {"newfstatat", SYS_newfstatat, 0, 1, Check, -1, 3},
    {"statx", SYS_statx, 0, 1, Check, -1, 2},
    {"faccessat", SYS_faccessat, 0, 1, Check},
    {"faccessat2", SYS_faccessat2, 0, 1, Check, -1, 3},
    {"readlinkat", SYS_readlinkat, 0, 1, Check, -1, kNever},
    {"statfs", SYS_statfs, -1, 0, Check},
    {"getxattr", SYS_getxattr, -1, 0, Check},
    {"lgetxattr", SYS_lgetxattr, -1, 0, Check, -1, kNever},
    {"getxattrat", 464, 0, 1, Check, -1, 2},
    {"listxattr", SYS_listxattr, -1, 0, Check},
    {"llistxattr", SYS_llistxattr, -1, 0, Check, -1, kNever},
    {"listxattrat", 465, 0, 1, Check, -1, 2},
    {"file_getattr", 468, 0, 1, Check, -1, 4},
    {"mkdirat", SYS_mkdirat, 0, 1, Make, -1, kNever},
    {"renameat", SYS_renameat, 0, 1, Open, -1, kNever},
    {"renameat", SYS_renameat, 2, 3, Rename, -1, kNever},
    {"renameat2", SYS_renameat2, 0, 1, Open, -1, kNever},
    {"renameat2", SYS_renameat2, 2, 3, Rename, -1, kNever},
    {"linkat", SYS_linkat, 0, 1, Open, -1, kNever, 4},
    {"linkat", SYS_linkat, 2, 3, Make, -1, kNever},
    {"symlinkat", SYS_symlinkat, 1, 2, Make, -1, kNever},
    {"mknodat", SYS_mknodat, 0, 1, Make, -1, kNever},
    {"unlinkat", SYS_unlinkat, 0, 1, Remove, -1, kNever},
    {"fchmodat", SYS_fchmodat, 0, 1, Open},
    {"fchmodat2", 452, 0, 1, Open, -1, 3},
    {"fchownat", SYS_fchownat, 0, 1, Open, -1, 4},
    {"setxattr", SYS_setxattr, -1, 0, Open},
    {"lsetxattr", SYS_lsetxattr, -1, 0, Open, -1, kNever},
    {"setxattrat", 463, 0, 1, Open, -1, 2},
    {"removexattr", SYS_removexattr, -1, 0, Open},
    {"lremovexattr", SYS_lremovexattr, -1, 0, Open, -1, kNever},
    {"removexattrat", 466, 0, 1, Open, -1, 2},
    {"file_setattr", 469, 0, 1, Open, -1, 4},
    {"utimensat", SYS_utimensat, 0, 1, Open, -1, 3},
};

#ifdef __x86_64__
constexpr unsigned kMachine = AUDIT_ARCH_X86_64;
long callIn(const user_regs_struct& r) { return (long)r.orig_rax; }
std::array<unsigned long, 6> argumentsIn(const user_regs_struct& r) { return {r.rdi, r.rsi, r.rdx, r.r10, r.r8, r.r9}; }
unsigned long address(unsigned long pointer) { return pointer; }
#else
constexpr unsigned kMachine = AUDIT_ARCH_AARCH64;
long callIn(const user_regs_struct& r) { return (long)r.regs[8]; }
std::array<unsigned long, 6> argumentsIn(const user_regs_struct& r) {
  std::array<unsigned long, 6> a;
  std::copy_n(r.regs, a.size(), a.begin());
  return a;
}
// A program may keep a mark of its own in the top byte.
unsigned long address(unsigned long pointer) { return pointer & ~(0xfful << 56); }
#endif

// False when the program is gone. A 32-bit program has fewer registers, and small says so.
bool readRegisters(pid_t tid, user_regs_struct& r, bool& small) {
  iovec v{&r, sizeof r};
  if (ptrace(PTRACE_GETREGSET, tid, NT_PRSTATUS, &v)) return false;
  small = v.iov_len < sizeof r;
  return true;
}

// Returns the descriptor for notifications, -1 for ptrace stops, -2 on failure.
int installFilter(bool notify) {
  std::vector<sock_filter> f;
  f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)));
  f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kMachine, 1, 0));
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
  f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)));
  // Opens made through io_uring are invisible to us. Without it, programs use the normal calls.
  f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_io_uring_setup, 0, 1));
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS));
  auto hold = [&](long nr) {
    f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)nr, 0, 1));
    f.push_back(BPF_STMT(BPF_RET | BPF_K, notify ? SECCOMP_RET_USER_NOTIF : SECCOMP_RET_TRACE));
  };
  hold(SYS_connect);
  hold(SYS_bind);
  // Every send() is a sendto without an address. Those go by. The low half of a pointer is never zero alone.
  f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_sendto, 0, 4));
  f.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[4])));
  f.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 0, 1));
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
  f.push_back(BPF_STMT(BPF_RET | BPF_K, notify ? SECCOMP_RET_USER_NOTIF : SECCOMP_RET_TRACE));
  long last = -1;
  for (auto& c : kCalls) {
    if (c.nr != last) hold(c.nr);
    last = c.nr;
  }
  f.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
  sock_fprog p{(unsigned short)f.size(), f.data()};
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return -2;
  if (notify) {
    // Without the second flag a signal would make a program ask twice.
    int fd = (int)syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER,
                          SECCOMP_FILTER_FLAG_NEW_LISTENER | SECCOMP_FILTER_FLAG_WAIT_KILLABLE_RECV, &p);
    return fd >= 0 ? fd : installFilter(false);
  }
  return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p) ? -2 : -1;
}

bool sendDescriptor(int socket, int fd) {
  char byte = 'x', space[CMSG_SPACE(sizeof(int))] = {};
  iovec v{&byte, 1};
  msghdr m{};
  m.msg_iov = &v;
  m.msg_iovlen = 1;
  if (fd >= 0) {
    m.msg_control = space;
    m.msg_controllen = sizeof space;
    cmsghdr* c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(c), &fd, sizeof fd);
  }
  return sendmsg(socket, &m, 0) == 1;
}

int receiveDescriptor(int socket) {
  char byte, space[CMSG_SPACE(sizeof(int))] = {};
  iovec v{&byte, 1};
  msghdr m{};
  m.msg_iov = &v;
  m.msg_iovlen = 1;
  m.msg_control = space;
  m.msg_controllen = sizeof space;
  if (recvmsg(socket, &m, MSG_CMSG_CLOEXEC) != 1) return -1;
  cmsghdr* c = CMSG_FIRSTHDR(&m);
  int fd = -1;
  if (c && c->cmsg_type == SCM_RIGHTS) std::memcpy(&fd, CMSG_DATA(c), sizeof fd);
  return fd;
}

bool readMemory(pid_t pid, unsigned long at, void* to, size_t n) {
  iovec l{to, n}, r{(void*)at, n};
  return process_vm_readv(pid, &l, 1, &r, 1, 0) == (ssize_t)n;
}

// On failure errno says why.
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
  errno = ENAMETOOLONG;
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

// Memory that a file or another process shares. A name corrected there would be in that file until the call is over, and for good if
// we are killed before that.
bool isShared(pid_t pid, unsigned long at) {
  std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
  unsigned long from = 0, to = 0;
  char dash = 0;
  std::string rights;
  for (std::string rest; maps >> std::hex >> from >> dash >> to >> rights && std::getline(maps, rest);)
    if (at >= from && at < to) return rights.size() < 4 || rights[3] == 's';
  return true;
}

std::string readLink(const std::string& p) {
  char buf[4096];
  ssize_t n = readlink(p.c_str(), buf, sizeof buf);
  return n > 0 ? std::string(buf, n) : "";
}

bool exists(const std::string& path, bool follow) {
  struct stat st;
  return !stat(path.c_str(), &st) || errno != ENOENT || (!follow && !lstat(path.c_str(), &st));
}

// Links that lead nowhere are replaced by what they name, because that is where the letters may be wrong. For a path that was
// not found.
std::string behindLinks(std::string path) {
  struct stat st;
  for (int links = 0; links < 40;) {
    size_t end = path.size();
    while (end && lstat(path.substr(0, end).c_str(), &st)) end = path.rfind('/', end - 1);
    if (!end || end == std::string::npos || !S_ISLNK(st.st_mode) || !stat(path.substr(0, end).c_str(), &st)) return path;
    std::string to = readLink(path.substr(0, end));
    if (to.empty()) return path;
    if (to[0] != '/') to = path.substr(0, path.rfind('/', end - 1) + 1) + to;
    path = to + path.substr(end);
    ++links;
  }
  return path;
}

std::string proc(pid_t pid, const char* what) { return "/proc/" + std::to_string(pid) + "/" + what; }

// "/proc/self/cwd/Assets/Hero.png", or "/proc/self/fd/3/Hero.png". For us "self" would be somebody else. Puts the folder into base
// and returns where the name below it starts, or 0 for any other path.
size_t belowProc(pid_t tid, const std::string& raw, std::string& base) {
  constexpr std::string_view kSelf = "/proc/self/", kThread = "/proc/thread-self/", kDescriptor = "/dev/fd/", kProc = "/proc/";
  size_t start = 0;
  std::string who = std::to_string(tid);
  if (raw.starts_with(kSelf)) start = kSelf.size();
  else if (raw.starts_with(kThread)) start = kThread.size();
  else if (raw.starts_with(kDescriptor)) start = kDescriptor.size() - 3;   // on "fd/"
  else if (raw.starts_with(kProc) && (start = raw.find('/', kProc.size()) + 1)) who = raw.substr(kProc.size(), start - 1 - kProc.size());
  if (!start) return 0;
  size_t end = std::string::npos;
  if (raw.compare(start, 4, "cwd/") == 0) end = start + 3;
  else if (raw.compare(start, 5, "root/") == 0) end = start + 4;
  else if (raw.compare(start, 3, "fd/") == 0) end = raw.find('/', start + 3);
  if (end == std::string::npos) return 0;
  base = readLink("/proc/" + who + "/" + raw.substr(start, end - start));
  if (base.empty() || base[0] != '/') return 0;
  if (base == "/") base.clear();
  return end;
}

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
    if (!last(real, d, dl)) return "";
    if (raw.compare(r, rl, "..") == 0 && real.compare(d, dl, "..") != 0) break;   // the way before it is not in the real one
    if (rl != dl) return "";
    if (foldCase(raw.substr(r, rl)) != foldCase(real.substr(d, dl))) return "";
    out.replace(r, rl, real, d, dl);
  }
  return out == raw ? "" : out;
}

volatile sig_atomic_t gStop = 0;
void onTick(int) {}
void onTerm(int) { gStop = 1; }
void onWake(int) {}

class Tracer {
 public:
  Tracer(const WatchOptions& o, const Disk& d, Recorder& r) : options_(o), disk_(d), recorder_(r), outside_(d) {}
  WatchResult run();

 private:
  struct Patch {              // a name we corrected in the program's memory for one call
    unsigned long at;
    std::string raw;
  };
  struct Task {
    pid_t group = 0;
    std::vector<Patch> patches;
  };
  struct Group {
    int id = 0;
    int parent = 0;           // the id of the process that started it, when we watch that
    std::string program;
    bool foreign = false;     // sees another file tree, or cannot be watched
  };

  Task& task(pid_t tid);
  Group& group(pid_t tid) { return groups_[task(tid).group]; }
  void inspect(pid_t tid);
  std::string pathOf(pid_t tid, const Group& g, int dir, const std::string& raw);
  void look(pid_t tid, long nr, const unsigned long* args);
  void ask(pid_t tid, const Group& g, Request& q, int dir, const std::string& raw, bool follow, unsigned long at);
  void askInterpreter(pid_t tid, const Group& g, std::string script);
  void onSocket(pid_t tid, const Group& g, long nr, unsigned long at, unsigned long length);
  void unread(pid_t tid, const Group& g);
  void onPipe(const struct stat& pipe);
  void glance();
  void lookAtPipes();
  void onCall(pid_t tid);
  void onReturn(pid_t tid);
  void answerCalls();
  void onExec(pid_t tid);
  void onExit(pid_t tid);
  void signalAll(int sig);
  auto resume(pid_t tid) { return task(tid).patches.empty() ? PTRACE_CONT : PTRACE_SYSCALL; }   // an int with musl
  bool start(int& errorPipe);

  const WatchOptions& options_;
  const Disk& disk_;
  Recorder& recorder_;
  Outside outside_;
  std::unordered_set<std::string> sockets_;   // listeners and pipes we have looked up
  std::map<int, std::map<int, int>> hanging_;   // processes that waited at a pipe, and how often each thread had slept
  std::chrono::steady_clock::time_point hangingUntil_, glanced_;
  WatchResult result_;
  pid_t main_ = 0;
  int nextId_ = 0;
  std::string ownMounts_ = readLink("/proc/self/ns/mnt");
  std::unordered_map<pid_t, Task> tasks_;
  std::unordered_map<pid_t, Group> groups_;
  int calls_ = -1;            // notifications arrive here
  std::uint64_t current_ = 0;   // the one we look at
  std::mutex mutex_;          // guards everything above while answerCalls runs
  std::atomic<bool> over_ = false, answered_ = false;
  std::atomic<pid_t> stopAfterCall_ = 0;
  pthread_t mainThread_ = pthread_self();
};

Tracer::Task& Tracer::task(pid_t tid) {
  Task& t = tasks_[tid];
  if (!t.group) {
    std::ifstream f(proc(tid, "status"));
    pid_t parent = 0;
    for (std::string line; std::getline(f, line);) {
      if (line.rfind("Tgid:", 0) == 0) t.group = (pid_t)std::strtol(line.c_str() + 5, nullptr, 10);
      if (line.rfind("PPid:", 0) == 0) parent = (pid_t)std::strtol(line.c_str() + 5, nullptr, 10);
    }
    if (!t.group) t.group = tid;
    if (!groups_.count(t.group)) {
      auto by = groups_.find(parent);
      int id = by == groups_.end() ? 0 : by->second.id;
      groups_[t.group].id = ++nextId_;
      groups_[t.group].parent = id;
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
      auto patches = std::move(it->second.patches);
      tasks_.erase(it);
      task(tid).patches = std::move(patches);
    }
  }
  task(tid);
  inspect(tid);
  user_regs_struct r;
  bool small = false;
  if (readRegisters(tid, r, small) && small)
    result_.gaps.insert(group(tid).program + " is a 32-bit program and was not checked");
}

// A path that we cannot read is a gap, unless the program was killed while we looked.
void Tracer::unread(pid_t tid, const Group& g) {
  user_regs_struct r;
  bool small;
  bool waits = calls_ >= 0 ? !ioctl(calls_, SECCOMP_IOCTL_NOTIF_ID_VALID, &current_) : readRegisters(tid, r, small);
  if (waits) result_.gaps.insert("some paths of " + g.program + " could not be read");
}

// Empty when the path cannot matter or cannot be known.
std::string Tracer::pathOf(pid_t tid, const Group& g, int dir, const std::string& raw) {
  std::string folder;
  if (size_t end = belowProc(tid, raw, folder)) return disk_.throughRoot(folder + raw.substr(end));
  if (raw[0] == '/') return disk_.throughRoot(raw);
  std::string base = readLink(dir == AT_FDCWD ? proc(tid, "cwd") : proc(tid, "fd/") + std::to_string(dir));
  if (base.empty() && !(dir != AT_FDCWD && errno == ENOENT)) unread(tid, g);   // a closed descriptor is the program's own mistake
  return base.empty() || base[0] != '/' ? "" : base + (base == "/" ? "" : "/") + raw;
}

// Runs before the call does, while the program waits.
void Tracer::look(pid_t tid, long nr, const unsigned long* args) {
  Group& g = group(tid);
  if (g.foreign) return;
  if (nr == SYS_connect || nr == SYS_bind) return onSocket(tid, g, nr, address(args[1]), args[2]);
  if (nr == SYS_sendto) return onSocket(tid, g, nr, address(args[4]), args[5]);
  bool executes = nr == SYS_execve || nr == SYS_execveat;
  std::string from;
  for (auto& c : kCalls) {
    if (c.nr != nr) continue;
    unsigned long at = address(args[c.pathArg]);
    auto raw = readString(tid, at);
    if (!raw) {
      // A bad pointer, or a name no disk accepts, is the program's own mistake.
      if (errno != EFAULT && errno != ENAMETOOLONG) unread(tid, g);
      continue;
    }
    if (raw->empty()) continue;    // works on the descriptor itself
    Request q;
    q.creates = c.does == Make || c.does == Rename;
    bool follow = c.follows == kAlways || (c.follows >= 0 && !(args[c.follows] & AT_SYMLINK_NOFOLLOW)) ||
                  (c.followsIf >= 0 && args[c.followsIf] & AT_SYMLINK_FOLLOW);
    if (c.flagsArg >= 0) {
      std::uint64_t flags = args[c.flagsArg];
      if (nr == SYS_openat2) {
        std::uint64_t how[3] = {};   // flags, rights, and how to walk the path
        readMemory(tid, address(args[c.flagsArg]), how, sizeof how);
        flags = how[0];
        constexpr std::uint64_t kInRoot = 0x10;   // the folder counts as "/"
        size_t slashes = how[2] & kInRoot ? std::min(raw->find_first_not_of('/'), raw->size()) : 0;
        raw->erase(0, slashes);
        at += slashes;
        if (raw->empty()) continue;
      }
      q.creates = flags & O_CREAT;
      follow = !(flags & O_NOFOLLOW) && (flags & (O_CREAT | O_EXCL)) != (O_CREAT | O_EXCL);
    }
    if (c.does == Rename) q.from = from;
    q.call = c.name;
    q.checkOnly = c.does == Check;
    q.removes = c.does == Remove;
    // After an exec there is no memory left to put the name back into, and deleting is not ours to help with.
    ask(tid, g, q, c.dirArg < 0 ? AT_FDCWD : (int)args[c.dirArg], *raw, follow, executes || c.does == Remove ? 0 : at);
    from = q.path;
    if (q.path.empty()) continue;
    if (executes) askInterpreter(tid, g, q.path);
    struct stat st;   // a path in /proc or /dev may mean something else to the program than to us
    if (c.flagsArg >= 0 && !stat(q.path.c_str(), &st) && S_ISFIFO(st.st_mode) && !q.path.starts_with("/proc/") &&
        !q.path.starts_with("/dev/"))
      onPipe(st);
  }
}

// One path of a call. With an address, --keep-going may correct it there.
void Tracer::ask(pid_t tid, const Group& g, Request& q, int dir, const std::string& raw, bool follow, unsigned long at) {
  q.path = pathOf(tid, g, dir, raw);
  if (q.path.empty()) return;
  // Outside the root the result matters only while a mismatch waits for an explanation.
  if (!disk_.covers(q.path) && !recorder_.waiting(g.id)) return recorder_.pass(g.id);
  q.process = g.id;
  q.parent = g.parent;
  q.program = g.program;
  q.found = exists(q.path, follow);
  q.mainThread = tid == task(tid).group;
  q.standsIn = [&] { return disk_.throughRoot(readLink(proc(tid, "cwd"))); };
  if (!q.found) {
    std::string to = disk_.throughRoot(behindLinks(q.path));
    if (to != q.path && disk_.covers(to)) {
      q.link = q.path;
      q.path = to;
    }
  }
  std::string real = recorder_.add(q);
  if (real.empty() || !options_.keepGoing || !at) return;
  std::string folder;
  size_t start = belowProc(tid, raw, folder);   // "/proc/self/cwd" is not in the real name
  if (!start && raw[0] == '/' && q.path != raw) real = disk_.theOtherWay(real);
  std::string old = raw.substr(start), fixed = respell(old, real);
  if (fixed.empty() || isShared(tid, at + start) || !writeMemory(tid, at + start, fixed)) return;
  if (!q.checkOnly) recorder_.served(q.process);
  task(tid).patches.push_back({at + start, old});
}

// The kernel itself opens the program that the first line of a script names. That may be a script again.
void Tracer::askInterpreter(pid_t tid, const Group& g, std::string script) {
  for (int depth = 0; depth < 4 && !access(script.c_str(), X_OK); ++depth) {
    char start[256];
    int fd = open(script.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    ssize_t n = fd < 0 ? 0 : read(fd, start, sizeof start);
    if (fd >= 0) close(fd);
    if (n < 3 || start[0] != '#' || start[1] != '!') return;
    std::string line(start + 2, n - 2);
    line.resize(std::min(line.find('\n'), line.size()));
    size_t from = line.find_first_not_of(" \t");
    if (from == std::string::npos) return;
    Request q;
    q.call = "execve";
    std::string name = line.substr(from, line.find_first_of(" \t", from) - from);
    q.path = pathOf(tid, g, AT_FDCWD, name);
    if (disk_.covers(q.path)) ask(tid, g, q, AT_FDCWD, name, true, 0);
    script = q.path;
  }
}

// A server that the watched program started itself is one of ours. Any other works where we cannot look.
void Tracer::onSocket(pid_t tid, const Group& g, long nr, unsigned long at, unsigned long length) {
  sockaddr_storage to{};
  if (length < sizeof to.ss_family || length > sizeof to || !readMemory(tid, at, &to, length)) return;
  constexpr size_t kName = offsetof(sockaddr_un, sun_path);
  auto& u = (const sockaddr_un&)to;
  bool named = to.ss_family == AF_UNIX && length > kName && length <= sizeof u;
  if (named && u.sun_path[0]) {
    Request q;
    q.call = nr == SYS_bind ? "bind" : nr == SYS_sendto ? "sendto" : "connect";
    q.creates = nr == SYS_bind;
    std::string raw(u.sun_path, strnlen(u.sun_path, length - kName));
    ask(tid, g, q, AT_FDCWD, raw, nr != SYS_bind, at + kName);
    if (!task(tid).patches.empty()) readMemory(tid, at, &to, length);   // it goes to the corrected name
  }
  if (nr == SYS_bind) return;
  // A program may send thousands of messages, so each name is looked up once.
  if (nr == SYS_sendto && (!named || !sockets_.insert("to " + std::string(u.sun_path, length - kName)).second)) return;
  for (auto& inode : listeners(tid, to, length)) {
    if (!sockets_.insert(inode).second) continue;
    if (std::any_of(groups_.begin(), groups_.end(), [&](auto& g) { return holds(g.first, inode); })) continue;
    for (int pid : allProcesses()) {
      glance();
      if (holds(pid, inode) && !watched(pid)) outside_.reached(pid);
    }
  }
  if (calls_ >= 0 && outside_.waiting()) pthread_kill(mainThread_, SIGALRM);   // start looking at once
}

// Whoever holds the other end of a pipe made with mkfifo may work for us. Many hold it only for a moment and hang in open the
// rest of the time. Those are awake after this call.
void Tracer::onPipe(const struct stat& pipe) {
  if (!sockets_.insert("pipe " + std::to_string(pipe.st_dev) + ":" + std::to_string(pipe.st_ino)).second) return;
  hangingUntil_ = std::chrono::steady_clock::now() + std::chrono::hours(1);   // until we are through
  for (int pid : allProcesses()) {
    glance();
    if (watched(pid) || startedUs(pid)) continue;   // make waits for us with such a pipe
    if (holdsFile(pid, pipe)) {
      outside_.reached(pid);
    } else if (auto threads = hanging(pid); !threads.empty()) {
      outside_.known(pid);
      hanging_[pid] = std::move(threads);
    }
  }
  hangingUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  if (calls_ >= 0) pthread_kill(mainThread_, SIGALRM);
}

// What the daemons are doing, every ten milliseconds. Going through all processes can take longer than that when they have
// thousands of open files, and a daemon that we know already may be at work just then.
void Tracer::glance() {
  auto now = std::chrono::steady_clock::now();
  if (now - glanced_ < std::chrono::milliseconds(10)) return;
  glanced_ = now;
  if (!hanging_.empty()) lookAtPipes();
  outside_.check();
}

void Tracer::lookAtPipes() {
  for (auto it = hanging_.begin(); it != hanging_.end();) {
    bool woke = std::any_of(it->second.begin(), it->second.end(), [](auto& t) { return sleeps(t.first) != t.second; });
    if (woke) outside_.reached(it->first);
    it = woke ? hanging_.erase(it) : std::next(it);
  }
  if (std::chrono::steady_clock::now() > hangingUntil_) hanging_.clear();
}

void Tracer::onCall(pid_t tid) {
  user_regs_struct r;
  bool small;
  if (readRegisters(tid, r, small) && !small) look(tid, callIn(r), argumentsIn(r).data());
}

void Tracer::onReturn(pid_t tid) {
  Task& t = task(tid);
  for (auto& p : t.patches) writeMemory(tid, p.at, p.raw);
  t.patches.clear();
}

// Runs in its own thread, because ptrace events and notifications cannot be waited for together.
void Tracer::answerCalls() {
  while (!over_) {
    seccomp_notif n{};
    if (ioctl(calls_, SECCOMP_IOCTL_NOTIF_RECV, &n)) {
      if (errno == EINTR) continue;
      if (errno != ENOENT) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));   // the asker died, or nobody is left
      continue;
    }
    std::unique_lock lock(mutex_);
    // Whoever was killed in the meantime is gone from our lists, and its number may belong to somebody else soon.
    if (n.pid && !ioctl(calls_, SECCOMP_IOCTL_NOTIF_ID_VALID, &n.id)) {
      unsigned long args[6];
      std::copy(std::begin(n.data.args), std::end(n.data.args), args);
      current_ = n.id;
      look((pid_t)n.pid, n.data.nr, args);
      bool patched = !task((pid_t)n.pid).patches.empty();
      lock.unlock();
      // The old name has to go back as soon as the call returns. Only the main thread may ask for that stop.
      if (patched) {
        stopAfterCall_ = (pid_t)n.pid;
        while (stopAfterCall_ && !over_) {
          pthread_kill(mainThread_, SIGALRM);
          std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
      }
    }
    seccomp_notif_resp a{};
    a.id = n.id;
    a.flags = SECCOMP_USER_NOTIF_FLAG_CONTINUE;
    ioctl(calls_, SECCOMP_IOCTL_NOTIF_SEND, &a);
  }
  answered_ = true;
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
  // Under "unshare -p" the numbers in /proc may still be those of other processes. We would read their folders, and with
  // --keep-going write into their memory.
  if (readLink("/proc/self") != std::to_string(getpid())) {
    result_.error = "/proc is missing or shows the processes of another namespace, so nothing can be watched here (unshare has --mount-proc for that)";
    return false;
  }
  int go[2], err[2], link[2];
  if (pipe2(go, O_CLOEXEC) || pipe2(err, O_CLOEXEC) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, link)) {
    result_.error = std::string("pipe: ") + std::strerror(errno);
    return false;
  }
  std::vector<char*> argv;
  for (auto& a : options_.command) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);

  // A signal between here and exec would stop the child while we wait for its descriptor.
  sigset_t all, before;
  sigfillset(&all);
  sigprocmask(SIG_BLOCK, &all, &before);
  main_ = fork();
  if (main_) sigprocmask(SIG_SETMASK, &before, nullptr);
  if (main_ < 0) { result_.error = std::string("fork: ") + std::strerror(errno); return false; }
  if (main_ == 0) {
    char c;
    close(go[1]);
    if (read(go[0], &c, 1) != 1) _exit(126);
    int why[2] = {0, 0};
    int fd = installFilter(true);
    if (fd == -2) why[0] = 1;
    else if (sendDescriptor(link[1], fd)) {
      sigprocmask(SIG_SETMASK, &before, nullptr);
      execvp(argv[0], argv.data());
    }
    why[1] = errno;
    if (write(err[1], why, sizeof why) < 0) _exit(126);
    _exit(127);
  }
  close(go[0]);
  close(err[1]);
  close(link[1]);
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
  if (sent) calls_ = receiveDescriptor(link[0]);
  close(link[0]);
  // Lets both sides share a processor, which makes each call about ten times cheaper.
  if (calls_ >= 0) ioctl(calls_, SECCOMP_IOCTL_NOTIF_SET_FLAGS, SECCOMP_USER_NOTIF_FD_SYNC_WAKE_UP);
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
  // Whoever started us may have blocked them. The program keeps what it got.
  sigset_t needed;
  sigemptyset(&needed);
  sigaddset(&needed, SIGALRM);
  sigaddset(&needed, SIGTERM);
  sigprocmask(SIG_UNBLOCK, &needed, nullptr);
  std::thread answers;
  if (calls_ >= 0) {
    struct sigaction wake{};
    wake.sa_handler = onWake;
    sigaction(SIGUSR1, &wake, nullptr);
    sigset_t most, before;   // the thread below only hears SIGUSR1
    sigfillset(&most);
    sigdelset(&most, SIGUSR1);
    pthread_sigmask(SIG_SETMASK, &most, &before);
    answers = std::thread([this] { answerCalls(); });
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
  }
  auto tickEvery = [](int microseconds) {
    itimerval every{{0, microseconds}, {0, microseconds}};
    setitimer(ITIMER_REAL, &every, nullptr);
  };
  tickEvery(200000);
  bool fast = false;

  using Clock = std::chrono::steady_clock;
  auto begin = Clock::now();
  std::optional<Clock::time_point> asked, mainGone;
  bool killed = false;

  for (;;) {
    auto now = Clock::now();
    std::unique_lock lock(mutex_);
    if (!asked && !mainGone &&
        (gStop || (options_.timeLimit && now - begin >= std::chrono::seconds(options_.timeLimit)))) {
      result_.timedOut = !gStop;
      asked = now;
      signalAll(SIGTERM);
    }
    if (!killed && ((asked && now - *asked > std::chrono::seconds(2)) ||
                    (mainGone && now - *mainGone > std::chrono::seconds(2)))) {
      std::set<std::string> busy;
      if (mainGone && !asked)
        for (auto& [pid, g] : groups_)
          if (recorder_.askedSinceMark(g.id)) busy.insert(g.program);
      if (!busy.empty()) result_.gaps.insert(leftBehind(busy));
      killed = true;
      signalAll(SIGKILL);
    }

    glance();
    if (fast != (outside_.waiting() || !hanging_.empty())) {
      fast = !fast;
      tickEvery(fast ? 10000 : 200000);
    }

    if (pid_t t = stopAfterCall_) {   // its call has not run yet, so the stop comes right behind it
      ptrace(PTRACE_INTERRUPT, t, 0, 0);
      stopAfterCall_ = 0;
    }

    int st;
    lock.unlock();
    pid_t tid = waitpid(-1, &st, __WALL);
    lock.lock();
    if (tid < 0) {
      if (errno != EINTR) break;
      // A shell that ran "server & exec rspathcase -- ..." left us a child that nobody watches. It must not keep us here.
      if (mainGone && tasks_.empty() && !anyWatched()) break;
      continue;
    }
    if (WIFEXITED(st) || WIFSIGNALED(st)) {
      if (tid == main_) {
        if (WIFEXITED(st)) result_.exitCode = WEXITSTATUS(st);
        else result_.signal = WTERMSIG(st);
        mainGone = Clock::now();
        recorder_.mark();
      }
      onExit(tid);
      continue;
    }
    if (killed) kill(tid, SIGKILL);   // it started while we stopped the others

    if (calls_ >= 0) onReturn(tid);
    int sig = WSTOPSIG(st), event = st >> 16;
    if (event == PTRACE_EVENT_SECCOMP) {
      onCall(tid);
      ptrace(resume(tid), tid, 0, 0);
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
      ptrace(resume(tid), tid, 0, 0);
    } else {
      ptrace(resume(tid), tid, 0, sig);
    }
  }
  tickEvery(0);
  over_ = true;
  while (answers.joinable()) {
    if (answered_) { answers.join(); break; }
    pthread_kill(answers.native_handle(), SIGUSR1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  result_.gaps.merge(outside_.gaps());
  result_.hints = outside_.hints();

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
