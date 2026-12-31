#include "outside_linux.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

static std::string proc(int pid, const char* what) { return "/proc/" + std::to_string(pid) + "/" + what; }

static std::string linkOf(const fs::path& p) {
  std::error_code ec;
  return fs::read_symlink(p, ec).string();
}

static int number(int pid, const std::string& what) {
  std::ifstream f(proc(pid, "status"));
  for (std::string line; std::getline(f, line);)
    if (line.rfind(what, 0) == 0) return std::atoi(line.c_str() + what.size());
  return 0;
}

bool watched(int pid) { return number(pid, "TracerPid:") == getpid(); }

bool startedUs(int pid) {
  for (int p = getpid(); p > 0; p = number(p, "PPid:"))
    if (p == pid) return true;
  return false;
}

static bool watches(const std::string& inotify, const std::string& folder) {
  struct stat st;
  if (stat(folder.c_str(), &st)) return false;
  char what[64];
  std::snprintf(what, sizeof what, " ino:%lx sdev:%x ", (unsigned long)st.st_ino, major(st.st_dev) << 20 | minor(st.st_dev));
  std::ifstream f(inotify);
  for (std::string line; std::getline(f, line);)
    if (line.find(what) != std::string::npos) return true;
  return false;
}

static void collect(int pid, const Disk& disk, bool quick, bool family, const std::string& who, std::set<std::string>& out) {
  auto keep = [&](const std::string& path) {
    if (!path.empty() && path[0] == '/' && disk.covers(path)) out.insert(who + path);
  };
  keep(linkOf(proc(pid, "cwd")));
  if (quick) return;
  std::error_code ec;
  for (fs::directory_iterator it(proc(pid, "fd"), ec), end; !ec && it != end; it.increment(ec)) {
    std::string link = linkOf(it->path());
    // An open folder is no sign of work. A tmux client hands its own to the server, even for "tmux ls".
    std::error_code gone;
    if (!link.empty() && link[0] == '/' && !it->is_directory(gone)) keep(link);
    // A Gradle daemon goes on watching a project after its work there.
    if (link == "anon_inode:inotify" && watches(proc(pid, "fdinfo/") + it->path().filename().string(), disk.root()))
      out.insert(who + "watch");
  }
  if (!family) return;
  ec.clear();
  for (fs::directory_iterator it(proc(pid, "task"), ec), end; !ec && it != end; it.increment(ec)) {
    std::ifstream f(it->path() / "children");
    for (int child; f >> child;) collect(child, disk, false, true, std::to_string(child) + " ", out);
  }
}

std::set<std::string> tiesOf(int pid, const Disk& disk, bool quick) {
  std::set<std::string> out;
  // The children of a terminal server that we run in are other people's shells, and we are one of them.
  collect(pid, disk, quick, !quick && !startedUs(pid), "", out);
  return out;
}

std::uint64_t bornAt(int pid) {
  std::ifstream f(proc(pid, "stat"));
  std::string line, word;
  std::getline(f, line);
  std::istringstream s(line.substr(std::min(line.rfind(')'), line.size())));   // the name before it may have spaces
  for (int i = 0; i < 21 && s >> word; ++i) {}
  return s ? std::strtoull(word.c_str(), nullptr, 10) : 0;
}

std::string nameOf(int pid) {
  std::ifstream f(proc(pid, "comm"));
  std::string name;
  std::getline(f, name);
  return name;
}

bool startedWith(int pid, const std::string& folder) {
  std::ifstream f(proc(pid, "cmdline"), std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return names(s.str(), folder);
}

// The system lets us bind only to an address of this machine.
static bool isHere(sockaddr_storage to, size_t length) {
  (to.ss_family == AF_INET ? ((sockaddr_in&)to).sin_port : ((sockaddr_in6&)to).sin6_port) = 0;   // any free one
  int s = socket(to.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  bool ok = s >= 0 && !bind(s, (const sockaddr*)&to, (socklen_t)length);
  if (s >= 0) close(s);
  return ok;
}

// The sockets a connect call would reach on this machine, as inode numbers.
std::vector<std::string> listeners(int pid, const sockaddr_storage& to, size_t length) {
  std::vector<std::string> out;
  std::string line, word;
  auto field = [&](int n) {
    std::istringstream s(line);
    for (word.clear(); n >= 0 && s >> word; --n) {}
    return n < 0 ? word : std::string();
  };
  if (to.ss_family == AF_UNIX) {
    auto& u = (const sockaddr_un&)to;
    size_t n = length - offsetof(sockaddr_un, sun_path);
    if (length <= offsetof(sockaddr_un, sun_path) || n > sizeof u.sun_path) return out;
    std::string name(u.sun_path, u.sun_path[0] ? strnlen(u.sun_path, n) : n);
    for (char& c : name) if (!c) c = '@';
    if (name.find("/tmp/.X11-unix/") < 2) return out;   // a display opens no project files, and xvfb-run starts one right here
    std::string last = name.substr(name.rfind('/') + 1);
    // Two ways can lead to one socket: a link, or a relative name, which is often used because only 107 letters fit.
    auto at = [](const std::string& path) {
      struct stat st;
      return stat(path.c_str(), &st) ? std::pair<dev_t, ino_t>() : std::pair(st.st_dev, st.st_ino);
    };
    auto file = at(name[0] == '/' ? name : proc(pid, "cwd/") + name);
    std::ifstream f(proc(pid, "net/unix"));
    while (std::getline(f, line)) {
      if (field(3) != "00010000" && field(4) != "0002") continue;   // neither listening nor one for single messages
      std::string inode = field(6);
      size_t start = line.find(' ' + inode + ' ');
      std::string bound = start == std::string::npos ? "" : line.substr(start + inode.size() + 2);   // may have spaces
      if (bound.empty()) continue;
      bool same = bound == name;
      if (!same && bound[0] == '/') same = file.second && at(bound) == file;
      else if (!same && bound[0] != '@') same = bound.substr(bound.rfind('/') + 1) == last;   // relative to a folder we do not know
      if (same) out.push_back(inode);
    }
    return out;
  }
  unsigned port = 0;
  if (to.ss_family == AF_INET && length >= sizeof(sockaddr_in)) {
    port = ntohs(((const sockaddr_in&)to).sin_port);
  } else if (to.ss_family == AF_INET6 && length >= sizeof(sockaddr_in6)) {
    port = ntohs(((const sockaddr_in6&)to).sin6_port);
  }
  if (!port || !isHere(to, length)) return out;
  char tail[8];
  std::snprintf(tail, sizeof tail, ":%04X", port);
  for (const char* table : {"net/tcp", "net/tcp6"}) {
    std::ifstream f(proc(pid, table));
    std::getline(f, line);
    // Listening sockets come first in this file.
    while (std::getline(f, line) && field(3) == "0A")
      if (field(1).ends_with(tail)) out.push_back(field(9));
  }
  return out;
}

bool holds(int pid, const std::string& inode) {
  std::error_code ec;
  for (fs::directory_iterator it(proc(pid, "fd"), ec), end; !ec && it != end; it.increment(ec))
    if (linkOf(it->path()) == "socket:[" + inode + "]") return true;
  return false;
}

bool holdsFile(int pid, const struct stat& file) {
  std::error_code ec;
  struct stat st;
  for (fs::directory_iterator it(proc(pid, "fd"), ec), end; !ec && it != end; it.increment(ec))
    if (!stat(it->path().c_str(), &st) && st.st_dev == file.st_dev && st.st_ino == file.st_ino) return true;
  return false;
}

int sleeps(int tid) { return number(tid, "voluntary_ctxt_switches:"); }

std::map<int, int> hanging(int pid) {
  std::map<int, int> out;
  std::error_code ec;
  for (fs::directory_iterator it(proc(pid, "task"), ec), end; !ec && it != end; it.increment(ec)) {
    std::ifstream f(it->path() / "wchan");
    std::string where;
    int tid = std::atoi(it->path().filename().c_str());
    if (f >> where && where == "wait_for_partner") out[tid] = sleeps(tid);
  }
  return out;
}

std::vector<int> allProcesses() {
  std::vector<int> out;
  std::error_code ec;
  for (fs::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec))
    if (int pid = std::atoi(it->path().filename().c_str())) out.push_back(pid);
  return out;
}

bool anyWatched() {
  auto all = allProcesses();
  return std::any_of(all.begin(), all.end(), watched);
}
