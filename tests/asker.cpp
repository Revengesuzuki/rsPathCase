// Asks the system for the paths given on the command line, in order.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/vfs.h>
#include <sys/xattr.h>
#include <sched.h>
#include <sys/prctl.h>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static bool can(const std::string& p, const char* mode) {
  FILE* f = std::fopen(p.c_str(), mode);
  if (f) std::fclose(f);
  return f;
}

static void hangUp(int s) {
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
}

#ifdef _WIN32
static std::atomic<bool> gRaised{false};
static LONG CALLBACK onException(EXCEPTION_POINTERS* e) {
  if (e->ExceptionRecord->ExceptionCode != EXCEPTION_INVALID_HANDLE) return EXCEPTION_CONTINUE_SEARCH;
  gRaised = true;
  return EXCEPTION_CONTINUE_EXECUTION;
}

// Closing a handle that is no longer one only fails. Windows makes an exception of it when the program is debugged.
static bool closeBadHandle() {
  AddVectoredExceptionHandler(1, onException);
  SetLastError(0);
  return !CloseHandle((HANDLE)0x7654320) && GetLastError() == ERROR_INVALID_HANDLE && !gRaised;
}

// A program may raise the same exception itself, and then it has to get it.
static bool ownException() {
  AddVectoredExceptionHandler(1, onException);
  RaiseException(EXCEPTION_INVALID_HANDLE, 0, 0, nullptr);
  return gRaised;
}

struct NtName { USHORT length, maximum; ULONG pad; const wchar_t* text; };
struct NtFile { ULONG length, pad; HANDLE folder; const NtName* name; ULONG attributes, pad2; void* sd; void* qos; };

// Windows gives a relative path to NtCreateFile and NtOpenFile as an open folder and the rest of the way. Wine makes a whole
// path of it first, so the tests call the function themselves.
static bool openBelow(HANDLE folder, std::wstring name) {
  static const auto openFile = (LONG(WINAPI*)(HANDLE*, ULONG, const NtFile*, void*, ULONG, ULONG))(void*)GetProcAddress(
      GetModuleHandleW(L"ntdll.dll"), "NtOpenFile");
  for (wchar_t& c : name) if (c == L'/') c = L'\\';
  USHORT bytes = (USHORT)(name.size() * sizeof(wchar_t));
  NtName n{bytes, bytes, 0, name.c_str()};
  NtFile file{sizeof file, 0, folder, &n, 0x40, 0, nullptr, nullptr};   // OBJ_CASE_INSENSITIVE
  void* status[2];
  HANDLE h = nullptr;
  constexpr ULONG kSynchronous = 0x20;
  if (openFile(&h, FILE_GENERIC_READ, &file, status, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, kSynchronous) < 0) return false;
  CloseHandle(h);
  return true;
}

// Opens a folder with the handle on a page of its own, and guards that page before the next search. A stack grows by touching
// such a page, so nobody else may touch it.
static bool guardStays() {
  auto ntdll = GetModuleHandleW(L"ntdll.dll");
  auto openFile = (LONG(WINAPI*)(HANDLE*, ULONG, const NtFile*, void*, ULONG, ULONG))(void*)GetProcAddress(ntdll, "NtOpenFile");
  auto search = (LONG(WINAPI*)(HANDLE, HANDLE, void*, void*, void*, void*, ULONG, ULONG, BOOL, const NtName*, BOOL))(void*)GetProcAddress(
      ntdll, "NtQueryDirectoryFile");
  std::wstring folder = L"\\??\\" + (std::filesystem::current_path() / "Assets").wstring(), file = L"hero.png";
  auto bytes = [](const std::wstring& w) { return (USHORT)(w.size() * sizeof(wchar_t)); };
  NtName folderName{bytes(folder), bytes(folder), 0, folder.c_str()}, fileName{bytes(file), bytes(file), 0, file.c_str()};
  NtFile what{sizeof what, 0, nullptr, &folderName, 0x40, 0, nullptr, nullptr};
  void* status[2];
  alignas(8) char found[1024];
  auto page = (HANDLE*)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  constexpr ULONG kFolderSynchronous = 0x21, kDirectoryInformation = 1, kEverybody = 7;
  if (openFile(page, FILE_LIST_DIRECTORY | SYNCHRONIZE, &what, status, kEverybody, kFolderSynchronous) < 0) return false;
  HANDLE h = *page;
  DWORD old = 0;
  VirtualProtect(page, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
  bool ok = search(h, nullptr, nullptr, nullptr, status, found, sizeof found, kDirectoryInformation, TRUE, &fileName, TRUE) >= 0;
  MEMORY_BASIC_INFORMATION now{};
  VirtualQuery(page, &now, sizeof now);
  CloseHandle(h);
  return ok && (now.Protect & PAGE_GUARD);
}

static HANDLE currentFolder() {
  auto parameters = *(const char* const*)((const char*)NtCurrentTeb()->ProcessEnvironmentBlock + 0x20);
  return *(const HANDLE*)(parameters + 0x48);
}

// Compares many opens by a whole path and by a relative one. When only the second kind stops the program, it takes far longer.
static bool sameSpeed(const std::string& arg) {
  bool ok = true;
  auto time = [&ok](HANDLE folder, const std::wstring& name) {
    auto best = std::chrono::steady_clock::duration::max();
    for (int round = 0; round < 5; ++round) {
      auto begin = std::chrono::steady_clock::now();
      for (int i = 0; i < 400; ++i) ok = openBelow(folder, name) && ok;
      best = std::min(best, std::chrono::steady_clock::now() - begin);
    }
    return best;
  };
  auto whole = time(nullptr, L"\\??\\" + std::filesystem::absolute(arg).wstring());
  auto relative = time(currentFolder(), std::filesystem::path(arg).wstring());
  return ok && relative < whole * 4;
}

static const char kPipe[] = "\\\\.\\pipe\\";

// The same daemon behind a named pipe.
static bool servePipe(const std::string& note, const std::string& project) {
  namespace fs = std::filesystem;
  fs::path at = fs::absolute(note), work = fs::absolute(project), home = fs::current_path();
  std::string name = kPipe + ("rspathcase-test-" + std::to_string(GetCurrentProcessId()));
  std::ofstream(at.string() + ".new") << name;
  fs::rename(at.string() + ".new", at);
  for (char c = 0; c != 'q';) {
    HANDLE p = CreateNamedPipeA(name.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 5, 64, 64, 0, nullptr);
    DWORD n = 0;
    if (p == INVALID_HANDLE_VALUE || (!ConnectNamedPipe(p, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED)) return false;
    if (!ReadFile(p, &c, 1, &n, nullptr) || n != 1) c = 0;
    if (c == 'w') {
      fs::current_path(work);
      can("Assets/Hero.png", "rb");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      fs::current_path(home);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    WriteFile(p, &c, 1, &n, nullptr);
    FlushFileBuffers(p);
    CloseHandle(p);
  }
  return true;
}

static bool tellPipe(char what, const std::string& name) {
  HANDLE p = INVALID_HANDLE_VALUE;
  for (int i = 0; i < 300 && p == INVALID_HANDLE_VALUE; ++i) {
    p = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (p == INVALID_HANDLE_VALUE) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  char back = 0;
  DWORD n = 0;
  // Waits in ReadFile, where a careless look at this handle from outside would hang.
  bool ok = p != INVALID_HANDLE_VALUE && WriteFile(p, &what, 1, &n, nullptr) && ReadFile(p, &back, 1, &n, nullptr) && back == what;
  CloseHandle(p);
  return ok;
}

// Ends the daemon behind a named pipe and starts processes until one of them gets its number.
static bool inherit(const std::string& note) {
  std::string name;
  std::getline(std::ifstream(note), name);
  HANDLE p = INVALID_HANDLE_VALUE;
  for (int i = 0; i < 300 && p == INVALID_HANDLE_VALUE; ++i, Sleep(10))
    p = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  ULONG pid = 0;
  DWORD n = 0;
  char c = 'q';
  if (!GetNamedPipeServerProcessId(p, &pid) || !WriteFile(p, &c, 1, &n, nullptr) || !ReadFile(p, &c, 1, &n, nullptr)) return false;
  CloseHandle(p);
  Sleep(300);
  wchar_t self[MAX_PATH];
  std::wstring line = L"asker be " + std::to_wstring(pid);
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  bool got = false;
  // Windows gives a free number out again only after many others, so we go through them fast. Under Wine the whole test can stop
  // for good when a new process is ended from outside.
  const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
  const ULONGLONG end = GetTickCount64() + (wine ? 8000 : 60000);
  for (int i = 0; i < 300 && !got && GetTickCount64() < end; ++i) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(self, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    got = pi.dwProcessId == pid;
    if (got || wine) WaitForSingleObject(pi.hProcess, INFINITE);
    else TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  return got;
}
#endif

// This machine's own address in its network, or 127.0.0.1 when it has none. Nothing is sent to find out.
static in_addr ownAddress() {
  int s = (int)socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(9);
  a.sin_addr.s_addr = htonl(0xc0000201);   // 192.0.2.1, for examples only
#ifdef _WIN32
  int n = sizeof a;
#else
  socklen_t n = sizeof a;
#endif
  if (connect(s, (sockaddr*)&a, sizeof a) || getsockname(s, (sockaddr*)&a, &n)) a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  hangUp(s);
  return a.sin_addr;
}

#ifndef _WIN32
// The same daemon behind two pipes made with mkfifo, one for each direction. Most of the time it hangs in open.
static bool serveFifo(const std::string& note, const std::string& project, bool keeps) {
  namespace fs = std::filesystem;
  fs::path at = fs::absolute(note), work = fs::absolute(project), home = fs::current_path();
  std::string in = at.string() + ".in", out = at.string() + ".out";
  if (mkfifo(in.c_str(), 0600) || mkfifo(out.c_str(), 0600)) return false;
  int kept = keeps ? open(in.c_str(), O_RDWR) : -1;
  std::ofstream(at.string() + ".new") << at.string();
  fs::rename(at.string() + ".new", at);
  for (char c = 0; c != 'q';) {
    int f = keeps ? kept : open(in.c_str(), O_RDONLY);
    bool got = read(f, &c, 1) == 1;
    if (!keeps) close(f);
    if (!got) continue;
    if (c == 'w') {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));   // a real one has to think first
      fs::current_path(work);
      can("Assets/Hero.png", "rb");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      fs::current_path(home);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    f = open(out.c_str(), O_WRONLY);
    if (write(f, &c, 1) != 1) return false;
    close(f);
  }
  return true;
}

static bool tellFifo(char what, const std::string& name) {
  int f = open((name + ".in").c_str(), O_WRONLY);
  bool ok = write(f, &what, 1) == 1;
  close(f);
  f = open((name + ".out").c_str(), O_RDONLY);
  char back = 0;
  ok = ok && read(f, &back, 1) == 1 && back == what;
  close(f);
  return ok;
}

static bool sendTo(const std::string& name, char what) {
  int s = socket(AF_UNIX, SOCK_DGRAM, 0);
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::snprintf(a.sun_path, sizeof a.sun_path, "%s", name.c_str());
  bool ok = sendto(s, &what, 1, 0, (sockaddr*)&a, sizeof a) == 1;
  close(s);
  return ok;
}

// A daemon that takes single messages and answers none. It works in the project for each.
static bool serveMail(const std::string& name, const std::string& project) {
  namespace fs = std::filesystem;
  fs::path work = fs::absolute(project), home = fs::current_path();
  int s = socket(AF_UNIX, SOCK_DGRAM, 0);
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::snprintf(a.sun_path, sizeof a.sun_path, "%s", name.c_str());
  if (bind(s, (sockaddr*)&a, sizeof a)) return false;
  for (char c = 0; c != 'q' && recv(s, &c, 1, 0) == 1;) {
    fs::current_path(work);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    fs::current_path(home);
  }
  return true;
}

// Ends the daemon behind a socket and gives its number to a child of ours. Only root can choose a number.
static bool inherit(const std::string& name) {
  int s = socket(AF_UNIX, SOCK_STREAM, 0);
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::snprintf(a.sun_path, sizeof a.sun_path, "%s", name.c_str());
  struct { pid_t pid; uid_t uid; gid_t gid; } peer{};
  socklen_t n = sizeof peer;
  if (connect(s, (sockaddr*)&a, sizeof a) || getsockopt(s, SOL_SOCKET, SO_PEERCRED, &peer, &n) || send(s, "q", 1, 0) != 1) return false;
  for (int i = 0; i < 100 && !kill(peer.pid, 0); ++i) usleep(10000);
  for (int i = 0; i < 100; ++i) {
    std::ofstream("/proc/sys/kernel/ns_last_pid") << peer.pid - 1;
    pid_t child = fork();
    if (!child) {
      if (getpid() == peer.pid) usleep(300000);
      _exit(0);
    }
    waitpid(child, nullptr, 0);
    if (child == peer.pid) return true;
  }
  return false;
}

static int unixSocket(const std::string& name, bool listens) {
  int s = socket(AF_UNIX, SOCK_STREAM, 0);
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::snprintf(a.sun_path, sizeof a.sun_path, "%s", name.c_str());
  socklen_t n = sizeof a;
  if (name[0] == '@') {
    a.sun_path[0] = 0;
    n = (socklen_t)(offsetof(sockaddr_un, sun_path) + name.size());
  }
  bool ok = listens ? !bind(s, (sockaddr*)&a, n) && !listen(s, 5) : !connect(s, (sockaddr*)&a, n);
  if (ok) return s;
  close(s);
  return -1;
}
#endif

enum class Behind { Loopback, OwnAddress, Six, Name, Fifo };

// Stands in for a build daemon. It writes its port, or the name of its socket, into a file. A client sends one letter:
// w for work in the project, i for a watch on it, o for a watch elsewhere, f to keep a file of it open, c for a child that works there,
// d to open its folder and no more, n for nothing, q to quit.
static bool serve(const std::string& note, const std::string& project, Behind kind) {
  bool named = kind == Behind::Name;
#ifdef _WIN32
  if (named) return servePipe(note, project);
#else
  if (kind == Behind::Fifo) return serveFifo(note, project, false);
#endif
  namespace fs = std::filesystem;
  fs::path at = fs::absolute(note), work = fs::absolute(project), home = fs::current_path();
  std::string address;
  int s = -1;
  if (kind == Behind::Six) {
    s = (int)socket(AF_INET6, SOCK_STREAM, 0);
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_addr.s6_addr[15] = 1;
#ifdef _WIN32
    int n = sizeof a;
#else
    socklen_t n = sizeof a;
#endif
    if (bind(s, (sockaddr*)&a, sizeof a) || getsockname(s, (sockaddr*)&a, &n)) return false;
    address = std::to_string(ntohs(a.sin6_port)) + " six";
  } else if (!named) {
    s = (int)socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (kind == Behind::OwnAddress) a.sin_addr = ownAddress();
#ifdef _WIN32
    int n = sizeof a;
#else
    socklen_t n = sizeof a;
#endif
    if (bind(s, (sockaddr*)&a, sizeof a) || getsockname(s, (sockaddr*)&a, &n)) return false;
    address = std::to_string(ntohs(a.sin_port));
    if (kind == Behind::OwnAddress) address += " own";
  }
#ifndef _WIN32
  if (named) {
    address = note[0] == '@' ? "@rspathcase-" + std::to_string(getpid()) : at.string() + ".s";   // "@" is for one without a file
    s = unixSocket(address, true);
  }
#endif
  bool ok = !listen(s, 5);
  if (!ok) return false;
  std::ofstream(at.string() + ".new") << address;
  fs::rename(at.string() + ".new", at);
  for (char c = 0; c != 'q';) {
    int peer = (int)accept(s, nullptr, nullptr);
    if (peer < 0 || recv(peer, &c, 1, 0) != 1) return false;
    if (c == 'w') {
      fs::current_path(work);
      can("Assets/Hero.png", "rb");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      fs::current_path(home);
    }
#ifndef _WIN32
    if (c == 'd') ok = open(work.c_str(), O_RDONLY | O_DIRECTORY) >= 0;
    if (c == 'i') inotify_add_watch(inotify_init1(0), work.c_str(), IN_CREATE);
    if (c == 'o') inotify_add_watch(inotify_init1(0), "/", IN_CREATE);
    if (c == 'f') ok = open((work / "Assets/hero.png").c_str(), O_RDONLY) >= 0;
    if (c == 'c' && !fork()) {
      fs::current_path(work);
      usleep(400000);
      _exit(0);
    }
#endif
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    send(peer, &c, 1, 0);
    hangUp(peer);
  }
  hangUp(s);
  return ok;
}

static bool tell(char what, const std::string& note) {
  std::string address;
  for (int i = 0; i < 1000 && address.empty(); ++i) {
    { std::ifstream f(note); std::getline(f, address); }   // a folder may have a space in its name
    if (address.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
#ifdef _WIN32
  if (address.rfind(kPipe, 0) == 0) return tellPipe(what, address);
#endif
  int s = -1, bad = 1;
  if (address.empty()) return false;
  if (address.ends_with(" six")) {
    s = (int)socket(AF_INET6, SOCK_STREAM, 0);
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_addr.s6_addr[15] = 1;
    a.sin6_port = htons((unsigned short)std::atoi(address.c_str()));
    bad = connect(s, (sockaddr*)&a, sizeof a);
  } else if (std::isdigit((unsigned char)address[0])) {
    s = (int)socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (address.ends_with(" own")) a.sin_addr = ownAddress();
    a.sin_port = htons((unsigned short)std::atoi(address.c_str()));
    bad = connect(s, (sockaddr*)&a, sizeof a);
  }
#ifndef _WIN32
  else {
    if (std::filesystem::exists(address + ".in")) return tellFifo(what, address);
    s = unixSocket(address, false);
    bad = s < 0;
  }
#endif
  char back = 0;
  bool ok = !bad && send(s, &what, 1, 0) == 1 && recv(s, &back, 1, 0) == 1 && back == what;
  hangUp(s);
  return ok;
}

#ifndef _WIN32
// Waits, and then one process after the other until the end: each starts the next one and ends. Whoever kills them one by one
// comes too late. Both times in milliseconds.
static void hop(int wait, int end) {
  signal(SIGTERM, SIG_IGN);
  usleep(wait * 1000);
  for (auto begin = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - begin < std::chrono::milliseconds(end - wait);)
    if (fork()) _exit(0);
}
#endif

static void act(const std::string& verb, const std::string& arg) {
  bool ok = true;
  if (verb == "open") ok = can(arg, "rb");
  else if (verb == "make") ok = can(arg, "wb");
  else if (verb == "mkdir") { std::error_code ec; ok = std::filesystem::create_directory(arg, ec); }
  else if (verb == "remove") { std::error_code ec; ok = std::filesystem::remove(arg, ec); }
  else if (verb == "rename") {   // old:new
    size_t c = arg.find(':');
    std::filesystem::path from = arg.substr(0, c), to = arg.substr(c + 1);
#ifdef _WIN32
    ok = MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
    ok = !std::rename(from.c_str(), to.c_str());
#endif
  } else if (verb == "stat") { std::error_code ec; ok = std::filesystem::exists(arg, ec); }
  else if (verb == "cd") { std::error_code ec; std::filesystem::current_path(arg, ec); ok = !ec; }
  else if (verb == "thread") std::thread([&] { act("open", arg); }).join();
  else if (verb == "threadstat") std::thread([&] { act("stat", arg); }).join();
  else if (verb == "env") { const char* v = std::getenv(arg.c_str()); std::printf("%s=%s\n", arg.c_str(), v ? v : ""); }
  else if (verb == "serve") ok = serve(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1), Behind::Loopback);
  else if (verb == "named") ok = serve(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1), Behind::Name);
  else if (verb == "public") ok = serve(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1), Behind::OwnAddress);
  else if (verb == "six") ok = serve(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1), Behind::Six);
  else if (verb == "tell") ok = tell(arg[0], arg.substr(2));   // letter:file
  else if (verb == "own") {   // a server inside the watched program
    std::thread t([&] { serve(arg, ".", Behind::Loopback); });
    ok = tell('w', arg) && tell('q', arg);
    t.join();
  }
  else if (verb == "half") { std::printf("%s", arg.c_str()); std::fflush(stdout); std::fprintf(stderr, "%s", arg.c_str()); return; }   // no end of line
  else if (verb == "exit") { std::fflush(stdout); std::exit(std::atoi(arg.c_str())); }
  else if (verb == "fill") {   // folder:count
    size_t c = arg.find(':');
    for (int i = std::atoi(arg.c_str() + c + 1); i > 0; --i) ok = can(arg.substr(0, c) + "/f" + std::to_string(i), "wb");
  } else if (verb == "await") {   // asked:made, asks for the one until a thread has made the other
    size_t c = arg.find(':');
    std::atomic<bool> there = false;
    std::thread maker([&] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); can(arg.substr(c + 1), "wb"); there = true; });
    std::error_code ec;
    while (!there) ok |= std::filesystem::exists(arg.substr(0, c), ec);
    maker.join();
    ok = std::filesystem::exists(arg.substr(0, c), ec);
  } else if (verb == "sleep") std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(arg.c_str())));
#ifdef _WIN32
  else if (verb == "inherit") ok = inherit(arg);
  else if (verb == "load") ok = LoadLibraryW(std::filesystem::absolute(arg).make_preferred().c_str());
  else if (verb == "be") {   // stays a moment when it got this number
    if (std::to_string(GetCurrentProcessId()) == arg) Sleep(300);
  }
  else if (verb == "start") {   // a program by its whole path, which Windows does not look for first
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    // "start x.exe,open,a.png" gives it something to do.
    std::string rest = "started" + arg.substr(std::min(arg.find(','), arg.size()));
    std::replace(rest.begin(), rest.end(), ',', ' ');
    std::wstring line = std::filesystem::path(rest).wstring();
    ok = CreateProcessW(std::filesystem::absolute(arg.substr(0, arg.find(','))).make_preferred().c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    if (ok) WaitForSingleObject(pi.hProcess, INFINITE);
  }
  else if (verb == "below") ok = openBelow(currentFolder(), std::filesystem::path(arg).wstring());
  else if (verb == "guard") ok = guardStays();
  else if (verb == "speed") ok = sameSpeed(arg);
  else if (verb == "at") {   // folder:file, relative to a folder handle
    size_t c = arg.find(':');
    HANDLE d = CreateFileA(arg.substr(0, c).c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    ok = openBelow(d, std::filesystem::path(arg.substr(c + 1)).wstring());
    CloseHandle(d);
  }
  else if (verb == "close") ok = arg == "own" ? ownException() : closeBadHandle();
  else if (verb == "folded") {   // folder:rest, the folder from the root on in small letters
    size_t c = arg.find(':');
    std::string folder = std::filesystem::absolute(arg.substr(0, c)).string();
    for (char& x : folder) x = (char)std::tolower((unsigned char)x);
    ok = can(folder + "\\" + arg.substr(c + 1), "rb");
  } else if (verb == "foldedfind") {   // the whole path in small letters
    std::string path = std::filesystem::absolute(arg).string();
    for (char& x : path) x = (char)std::tolower((unsigned char)x);
    act("find", path);
    return;
  } else if (verb == "find" && arg == "deep") {
    std::wstring path = L"\\\\?\\" + std::filesystem::current_path().wstring();
    for (int i = 0; i < 12; ++i) path += L"\\" + std::wstring(200, L'd');
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((path + L"\\Hero.png").c_str(), &d);
    ok = h != INVALID_HANDLE_VALUE;
    if (ok) FindClose(h);
  } else if (verb == "find") {
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(arg.c_str(), &d);
    ok = h != INVALID_HANDLE_VALUE;
    if (ok) FindClose(h);
  } else if (verb == "null") {   // every pointer on the way to the name leads nowhere once
    struct { USHORT length, maximum; ULONG pad; ULONG64 buffer; } name{40, 40, 0, 0x10};
    struct { ULONG length, pad; ULONG64 root, name; ULONG attributes, pad2; ULONG64 sd, qos; } bad{48, 0, 0, 0x10, 0x40, 0, 0, 0}, worse = bad;
    worse.name = (ULONG64)&name;
    auto query = (LONG(WINAPI*)(const void*, void*))(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryAttributesFile");
    auto openFile = (LONG(WINAPI*)(HANDLE*, ULONG, const void*, void*, ULONG, ULONG))(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtOpenFile");
    char info[64];
    HANDLE h = nullptr;
    ok = query((void*)0x10, info) < 0 && query(&bad, info) < 0 && query(&worse, info) < 0 && openFile(&h, 0x80, &worse, info, 7, 0) < 0;
    worse.root = (ULONG64)currentFolder();
    ok = ok && query(&worse, info) < 0 && openFile(&h, 0x80, &worse, info, 7, 0) < 0;
  } else if (verb == "byname") {   // the quick check newer Python and Node versions use
    auto ask = (BOOL(WINAPI*)(PCWSTR, int, PVOID, ULONG))(void*)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "GetFileInformationByName");
    char info[256];
    if (!ask) { std::puts("byname unknown"); return; }
    ok = ask(std::filesystem::path(arg).c_str(), 3, info, sizeof info);
  }
#else
  else if (verb == "fifo") ok = serve(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1), Behind::Fifo);
  else if (verb == "keptfifo") ok = serveFifo(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1), true);
  else if (verb == "drop") {   // letter:pipe, and no wait for an answer
    int f = open(arg.c_str() + 2, O_WRONLY);
    ok = write(f, arg.c_str(), 1) == 1;
    close(f);
  } else if (verb == "faraway") {   // asks another machine for the port of a server that runs here
    std::string port;
    std::getline(std::ifstream(arg), port);
    int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(0xc0000201);   // 192.0.2.1, for examples only
    a.sin_port = htons((unsigned short)std::atoi(port.c_str()));
    ok = connect(s, (sockaddr*)&a, sizeof a);
    close(s);
  }
  else if (verb == "bind") ok = unixSocket(arg, true) >= 0;   // stays open
  else if (verb == "connect") ok = unixSocket(arg, false) >= 0;
  else if (verb == "send") ok = sendTo(arg, 'w');
  else if (verb == "stop") ok = sendTo(arg, 'q');
  else if (verb == "crowd") {   // 250 processes with 200 open files each, until somebody deletes the file they have made
    for (int i = 0; i < 200; ++i) ok = dup(1) >= 0;
    can(arg, "wb");
    for (int i = 0; i < 250; ++i)
      if (!fork()) {
        while (!access(arg.c_str(), F_OK)) usleep(100000);
        _exit(0);
      }
    can(arg + ".up", "wb");
    while (wait(nullptr) > 0) {}
  }
  else if (verb == "mail") ok = serveMail(arg.substr(0, arg.find('=')), arg.substr(arg.find('=') + 1));
  else if (verb == "inherit") ok = inherit(arg);
  else if (verb == "mapped") {   // the name lies in a file that is mapped into memory
    int fd = open(arg.c_str(), O_RDWR);
    void* at = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ok = at != MAP_FAILED && open((const char*)at, O_RDONLY) >= 0;
  }
  else if (verb == "mortal") {   // children that are killed while they ask
    for (int i = 0; i < 300; ++i) {
      int asked[2];   // each one has asked at least once, however slow the machine is
      if (pipe(asked)) _exit(98);
      pid_t p = fork();
      if (!p) {
        close(open(arg.c_str(), O_RDONLY));
        if (write(asked[1], "x", 1) != 1) _exit(1);
        for (;;) close(open(arg.c_str(), O_RDONLY));
      }
      char x;
      close(asked[1]);
      if (read(asked[0], &x, 1) != 1) _exit(98);
      close(asked[0]);
      usleep(500 + i % 7 * 100);
      kill(p, SIGKILL);
      waitpid(p, nullptr, 0);
    }
  } else if (verb == "descriptor") {   // folder:file, by the names that the system has for a folder handle
    size_t c = arg.find(':');
    int d = open(arg.substr(0, c).c_str(), O_RDONLY | O_DIRECTORY);
    for (const char* at : {"/proc/self/fd/", "/proc/thread-self/fd/", "/dev/fd/"}) ok = can(at + std::to_string(d) + "/" + arg.substr(c + 1), "rb") && ok;
    ok = can("/proc/" + std::to_string(getpid()) + "/fd/" + std::to_string(d) + "/" + arg.substr(c + 1), "rb") && ok;
  } else if (verb == "inside") {   // folder:/file, where the folder stands in for "/"
    size_t c = arg.find(':');
    int d = open(arg.substr(0, c).c_str(), O_RDONLY | O_DIRECTORY);
    unsigned long how[3] = {0, 0, 0x10};
    ok = syscall(SYS_openat2, d, arg.c_str() + c + 1, how, sizeof how) >= 0;
  } else if (verb == "second") {   // link:name, a second name for what the link leads to
    size_t c = arg.find(':');
    ok = !linkat(AT_FDCWD, arg.substr(0, c).c_str(), AT_FDCWD, arg.c_str() + c + 1, AT_SYMLINK_FOLLOW);
  }
  else if (verb == "notified") {   // whether whoever started us gets seccomp notifications
    namespace fs = std::filesystem;
    std::error_code ec;
    ok = false;
    for (auto& fd : fs::directory_iterator("/proc/" + std::to_string(getppid()) + "/fd", ec))
      ok |= fs::read_symlink(fd, ec).string().find("seccomp notify") != std::string::npos;
  }
  else if (verb == "elsewhere") {   // asks in a file tree of its own, as in a container
    ok = !unshare(CLONE_NEWNS) || !unshare(CLONE_NEWUSER | CLONE_NEWNS);
    std::fflush(stdout);
    if (pid_t p = ok ? fork() : -1; !p) { can(arg, "rb"); _exit(0); }
    else if (p > 0) waitpid(p, nullptr, 0);
  }
  else if (verb == "threadexec") {   // a side thread becomes another program, and takes the number of the first one
    std::fflush(stdout);
    std::thread([&] { execl("/proc/self/exe", "asker", "open", arg.c_str(), nullptr); }).join();
  }
  else if (verb == "secret") ok = !prctl(PR_SET_DUMPABLE, 0);   // from now on only root may look into this process
  else if (verb == "nofolder") ok = openat(999, arg.c_str(), O_RDONLY) >= 0;
  else if (verb == "nofollow") ok = open(arg.c_str(), O_RDONLY | O_NOFOLLOW) >= 0;
  else if (verb == "parent") { ok = !kill(getppid(), std::atoi(arg.c_str())); usleep(100000); }   // a signal to whoever started us
  else if (verb == "pause") {   // a child stops, as with Ctrl+Z, and goes on
    std::fflush(stdout);
    pid_t p = fork();
    if (!p) { raise(SIGSTOP); _exit(7); }
    int st = 0;
    ok = waitpid(p, &st, WUNTRACED) == p && WIFSTOPPED(st) && !kill(p, SIGCONT) && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 7;
  }
  else if (verb == "hop") hop(std::atoi(arg.c_str()), std::atoi(arg.c_str() + arg.find(':') + 1));
  else if (verb == "notify") { int fd = inotify_init1(IN_CLOEXEC); ok = inotify_add_watch(fd, arg.c_str(), IN_CREATE) >= 0; close(fd); }
  else if (verb == "statfs") { struct statfs f; ok = !statfs(arg.c_str(), &f); }
  else if (verb == "xattr") ok = listxattr(arg.c_str(), nullptr, 0) >= 0 || errno != ENOENT;
  else if (verb == "label") ok = !setxattr(arg.c_str(), "user.x", "1", 1, 0) || errno != ENOENT;
  // Only numbers, because older headers do not know the last two. Where the kernel does not know them either, the name still counts.
  else if (verb == "handle") {
    alignas(8) unsigned room[34] = {128};
    int mount;
    ok = !syscall(SYS_name_to_handle_at, AT_FDCWD, arg.c_str(), room, &mount, 0) || errno != ENOENT;
  }
  else if (verb == "tree") ok = syscall(428, AT_FDCWD, arg.c_str(), 0) >= 0 || errno != ENOENT;
  else if (verb == "attr") { long room[8]; ok = !syscall(468, AT_FDCWD, arg.c_str(), room, 24, 0) || errno != ENOENT; }
  else if (verb == "literal") ok = can("Assets/Hero.png", "rb");   // the string is in read-only memory
  else if (verb == "fork") {
    std::fflush(stdout);
    pid_t p = fork();
    if (!p) { act("open", arg); std::fflush(stdout); _exit(0); }
    waitpid(p, nullptr, 0);
  } else if (verb == "childmakes") {   // as a worker of "git checkout" does
    std::fflush(stdout);
    pid_t p = fork();
    if (!p) { act("make", arg); std::fflush(stdout); _exit(0); }
    waitpid(p, nullptr, 0);
  } else if (verb == "daemon") {
    if (!fork()) {
      std::fclose(stdout);
      std::fclose(stderr);
      for (int i = 0; i < (arg == "brief" ? 5 : 600); ++i) { if (arg != "idle" && (arg != "early" || !i)) can("x", "rb"); usleep(100000); }
      _exit(0);
    }
  } else if (verb == "at") {   // folder:file, relative to a folder handle
    size_t c = arg.find(':');
    int d = open(arg.substr(0, c).c_str(), O_RDONLY | O_DIRECTORY);
    ok = openat(d, arg.substr(c + 1).c_str(), O_RDONLY) >= 0;
  } else if (verb == "owner") {
    ok = !fchownat(AT_FDCWD, arg.c_str(), (uid_t)-1, (gid_t)-1, 0);
  } else if (verb == "mode") {
    ok = !chmod(arg.c_str(), 0644);
  } else if (verb == "same") {   // the program's own string must look the same after the call
    std::string p = arg;
    ok = can(p, "rb") && p == arg;
  } else if (verb == "storm") {
    std::vector<std::thread> all;
    std::atomic<int> bad = 0;
    for (int t = 0; t < 8; ++t)
      all.emplace_back([&] {
        for (int i = 0; i < 200; ++i) {
          std::string p = arg;
          if (!can(p, "rb") || p != arg) ++bad;
        }
      });
    for (auto& t : all) t.join();
    ok = !bad;
  } else if (verb == "null") {
    ok = syscall(SYS_openat, AT_FDCWD, nullptr, O_RDONLY) >= 0;
  } else if (verb == "long") {
    ok = can(std::string(5000, 'a'), "rb");
  } else if (verb == "uring") {
    ok = syscall(SYS_io_uring_setup, 1, nullptr) >= 0;
  } else if (verb == "crash") raise(SIGSEGV);
#endif
  else { std::fprintf(stderr, "asker: what is %s?\n", verb.c_str()); std::exit(99); }
  std::printf("%s %s %s\n", verb.c_str(), arg.c_str(), ok ? "yes" : "no");
}

int main(int argc, char** argv) {
#ifdef _WIN32
  WSADATA d;
  if (WSAStartup(MAKEWORD(2, 2), &d)) return 98;
#endif
  for (int i = 1; i + 1 < argc; i += 2) act(argv[i], argv[i + 1]);
}
