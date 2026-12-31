// Windows: the debugger interface, with breakpoints on the ntdll file calls.
// Opens succeed here whatever the case, so every path is checked when it is asked for.
#include "filter_windows.hpp"
#include "outside_windows.hpp"
#include "watch.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <deque>
#include <map>
#include <optional>
#include <set>

#ifndef FILE_DIRECTORY_FILE
#define FILE_DIRECTORY_FILE 1
#endif
#ifndef FILE_OPEN_REPARSE_POINT
#define FILE_OPEN_REPARSE_POINT 0x200000
#endif

namespace {

struct UnicodeString { USHORT length, maximum; ULONG pad; ULONG64 buffer; };
struct ObjectAttributes { ULONG length, pad; ULONG64 root; ULONG64 name; ULONG attributes, pad2; ULONG64 sd, qos; };

struct Call {
  const char* name;
  int attributesArg;     // 0 is rcx, 2 is r8, -1 for a search inside an open folder
  int accessArg;         // -1 when the call only reads attributes
  bool hasDisposition;
  bool everywhere;       // false when some Windows versions do not have it
};
constexpr Call kCalls[] = {
    {"NtCreateFile", 2, 1, true, true},
    {"NtOpenFile", 2, 1, false, true},
    {"NtQueryAttributesFile", 0, -1, false, true},
    {"NtQueryFullAttributesFile", 0, -1, false, true},
    {"NtQueryInformationByName", 0, -1, false, false},
    {"NtQueryDirectoryFile", -1, -1, false, true},      // FindFirstFile
    {"NtQueryDirectoryFileEx", -1, -1, false, false},
};

// Every call starts with "mov r10, rcx" and "mov eax, number". We put a jump to the code of filter_windows.s there, which does
// these two itself. It stops only where a request may matter.
constexpr unsigned char kFirst[4] = {0x4c, 0x8b, 0xd1, 0xb8};
constexpr size_t kMoved = 8;

// Shared with that code, so neither side has to ask the other.
struct FilterPage {
  volatile ULONG outside, inside;    // requests that went by without a stop
  ULONG rootBytes, listen;
  volatile ULONG64 current;          // the current folder's handle, when its text can be trusted
  volatile ULONG sockets;            // how many the program opened
  unsigned char unused[0x24];
  unsigned char pending[256];        // per thread slot, not zero when we want its next call
  ULONG64 opened[256], folded[256], exact[256];
  wchar_t root[(0x2000 - 0x1940) / sizeof(wchar_t)];
  ULONG64 known[1 << 15];            // names that need no look
};
static_assert(offsetof(FilterPage, rootBytes) == 8 && offsetof(FilterPage, listen) == 12 && offsetof(FilterPage, current) == 16 &&
              offsetof(FilterPage, sockets) == 0x18 &&
              offsetof(FilterPage, pending) == 0x40 &&
              offsetof(FilterPage, opened) == 0x140 && offsetof(FilterPage, folded) == 0x940 && offsetof(FilterPage, exact) == 0x1140 &&
              offsetof(FilterPage, root) == 0x1940 && offsetof(FilterPage, known) == 0x2000 && sizeof(FilterPage) == 0x42000);

// The two hashes of a name below the project folder, as filter_windows.s makes them.
struct NameHash {
  ULONG64 folded = 0x9e3779b97f4a7c15, exact = folded;
  explicit NameHash(const std::wstring& name) {
    for (wchar_t c : name) {
      add(exact, c);
      add(folded, c >= L'A' && c <= L'Z' ? c + 32 : c);
    }
  }
  static void add(ULONG64& h, ULONG64 c) { h = std::rotl(h ^ c, 23) * 0x5bd1e995; }
  size_t place() const { return folded >> 49; }
};

std::wstring wide(const std::string& s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}
std::string narrow(const std::wstring& w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

// Quotes one argument the way the C runtime takes it apart again. The signs of cmd.exe get quotes too, for "cmd /c".
void addArgument(std::wstring& line, const std::wstring& a) {
  if (!line.empty()) line += L' ';
  if (!a.empty() && a.find_first_of(L" \t\n\v\"&|<>^") == std::wstring::npos) { line += a; return; }
  line += L'"';
  size_t slashes = 0;
  for (wchar_t c : a) {
    if (c == L'\\') { ++slashes; continue; }
    line.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    slashes = 0;
    line += c;
  }
  line.append(slashes * 2, L'\\');
  line += L'"';
}

// The same for a script. cmd.exe reads that line first: "&" would start another command, and "%NAME%" become something else. In
// quotes only "%" still counts, and "%cd:~,%" is always empty, so the sign before it stays alone.
void addForScript(std::wstring& line, const std::wstring& a) {
  if (!line.empty()) line += L' ';
  bool plain = !a.empty() && std::all_of(a.begin(), a.end(), [](wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || wcschr(L"#$*+-./:?@\\_", c);
  });
  if (plain) { line += a; return; }
  line += L'"';
  size_t slashes = 0;
  for (wchar_t c : a) {
    if (c == L'"') line.append(slashes, L'\\') += L'"';   // two quotes for one, so that cmd.exe counts right as well
    if (c == L'%') line += L"%%cd:~,";
    slashes = c == L'\\' ? slashes + 1 : 0;
    line += c;
  }
  line.append(slashes, L'\\') += L'"';
}

bool isScript(std::wstring name) {
  while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.pop_back();
  std::string end = foldCase(narrow(name.substr(name.size() - std::min<size_t>(name.size(), 4))));
  return end == ".cmd" || end == ".bat";
}

std::string systemError(DWORD code) {
  wchar_t* text = nullptr;
  DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           nullptr, code, 0, (LPWSTR)&text, 0, nullptr);
  std::wstring w(text ? text : L"", n);
  LocalFree(text);
  while (!w.empty() && (w.back() == L'\n' || w.back() == L'\r' || w.back() == L'.')) w.pop_back();
  return narrow(w) + " (" + std::to_string(code) + ")";
}

std::string slashed(std::wstring w) {
  for (auto& c : w) if (c == L'\\') c = L'/';
  return narrow(w);
}

// "\??\C:\x" and "\\?\C:\x" to "C:/x". Empty for pipes, devices and the like.
std::string plainPath(std::wstring w) {
  if (w.rfind(L"\\??\\", 0) == 0 || w.rfind(L"\\\\?\\", 0) == 0) w.erase(0, 4);
  if (w.rfind(L"UNC\\", 0) == 0) w = L"\\\\" + w.substr(4);
  else if (w.size() < 3 || w[1] != L':' || w[2] != L'\\') return "";
  return slashed(w);
}

using Clock = std::chrono::steady_clock;

class Debugger {
 public:
  Debugger(const WatchOptions& o, const Disk& d, Recorder& r) : options_(o), disk_(d), recorder_(r), outside_(d) {}
  WatchResult run();

 private:
  struct Process {
    HANDLE handle = nullptr;
    int id = 0;
    DWORD mainThread = 0;
    std::string program;
    bool own = false;        // it lies in the project
    bool started = false;    // the loader's own breakpoint has passed
    bool armed = false;
    ULONG64 code = 0;        // where the filter is in the program
    FilterPage* page = nullptr;
    ULONG outside = 0, inside = 0;   // how much of the page's numbers the recorder knows
    ULONG sockets = 0;
    std::string start;       // command line, program and environment, read when first needed
  };

  bool readMemory(HANDLE p, ULONG64 at, void* to, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(p, (LPCVOID)at, to, n, &got) && got == n;
  }
  bool writeMemory(HANDLE p, ULONG64 at, const void* from, size_t n) {
    SIZE_T done = 0;
    return WriteProcessMemory(p, (LPVOID)at, from, n, &done) && done == n;
  }
  void arm(Process& p);
  bool addFilter(Process& p);
  void catchUp(Process& p);
  void know(const NameHash& hash, bool harmless);
  void remember(Process& p, const Request& q);
  void lookAround(Clock::time_point now);
  bool childComing();
  void expectNext(Process& p, DWORD tid, int by) { if (p.page) p.page->pending[(tid >> 2) & 255] += (unsigned char)by; }
  void onRename(Process& p, const CONTEXT& ctx);
  void report(Process& p, Request& q);
  void reportFolder(Process& p, DWORD tid, const std::wstring* searched);
  bool onBreakpoint(Process& p, DWORD tid, ULONG64 at);
  bool onFilterFault(Process& p, DWORD tid, ULONG64 at);
  bool setReturnStop(DWORD tid, ULONG64 at);
  bool onReturn(Process& p, DWORD tid, ULONG64 at);
  void onCall(Process& p, DWORD tid, const Call& c, const CONTEXT& ctx);
  bool readName(HANDLE p, ULONG64 at, std::wstring& name);
  std::string folderOf(HANDLE p, ULONG64 handle);
  bool parameters(HANDLE p, ULONG64& at, DWORD* parent = nullptr);
  void reportProgram(Process& p);
  void trustCurrent(Process& p, ULONG64 handle, const std::string& folder);
  bool given(Process& p, const std::string& folder);
  void stopAll() { for (auto& [pid, p] : processes_) TerminateProcess(p.handle, 1); }

  const WatchOptions& options_;
  const Disk& disk_;
  Recorder& recorder_;
  Outside outside_;
  WatchResult result_;
  std::unordered_map<DWORD, Process> processes_;
  std::unordered_map<DWORD, HANDLE> threads_;
  std::set<DWORD> seen_;   // the numbers of all processes of the run
  struct FolderOpen { DWORD process; Request q; };
  std::unordered_map<DWORD, FolderOpen> folderOpens_;   // per thread, not reported yet
  struct PipeOpen { ULONG64 result, back; };          // where the handle goes, and the address the call returns to
  std::unordered_map<DWORD, PipeOpen> pipeOpens_;     // per thread
  std::map<std::string, NameHash> missing_;           // in small letters, only those that the pages know
  std::deque<std::pair<Clock::time_point, std::string>> made_;   // files and folders of the last moments, in small letters
  Clock::time_point renamed_{}, socket_{}, nextLook_{};
  int nextId_ = 0;
};

// ntdll sits at the same address in every 64-bit process until the next restart.
void Debugger::arm(Process& p) {
  if (p.armed) return;
  p.armed = true;
  if (!addFilter(p)) { result_.gaps.insert("could not watch " + p.program); return; }
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  for (auto& f : kFilterEntries) {
    ULONG64 at = (ULONG64)GetProcAddress(ntdll, f.call);
    auto known = std::find_if(std::begin(kCalls), std::end(kCalls), [&](auto& c) { return !std::strcmp(c.name, f.call); });
    if (!at && known != std::end(kCalls) && !known->everywhere) continue;
    unsigned char first[kMoved], jump[5];
    auto aim = [&jump](ULONG64 from, ULONG64 target) {
      INT32 distance = (INT32)(target - (from + sizeof jump));
      jump[0] = 0xe9;
      std::memcpy(jump + 1, &distance, sizeof distance);
    };
    bool ok = at && readMemory(p.handle, at, first, sizeof first) && !std::memcmp(first, kFirst, sizeof kFirst) &&
              writeMemory(p.handle, p.code + f.go, first, sizeof first);
    aim(p.code + f.go + kMoved, at + kMoved);
    ok = ok && writeMemory(p.handle, p.code + f.go + kMoved, jump, sizeof jump);
    aim(at, p.code + f.start);
    // The process has not run yet, so nobody can be inside the bytes we change.
    if (!ok || !writeMemory(p.handle, at, jump, sizeof jump))
      result_.gaps.insert(std::string("could not watch ") + f.call + " in " + p.program);
  }
  DWORD old = 0;
  VirtualProtectEx(p.handle, (LPVOID)p.code, sizeof kFilterCode, PAGE_EXECUTE_READ, &old);
  FlushInstructionCache(p.handle, nullptr, 0);
}

bool Debugger::addFilter(Process& p) {
  static const auto map = (LONG(WINAPI*)(HANDLE, HANDLE, PVOID*, ULONG_PTR, SIZE_T, PLARGE_INTEGER, PSIZE_T, DWORD, ULONG,
                                         ULONG))(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtMapViewOfSection");
  constexpr DWORD kNotForChildren = 2;
  HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(FilterPage), nullptr);
  if (!section) return false;
  p.page = (FilterPage*)MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, sizeof(FilterPage));
  PVOID there = nullptr;
  SIZE_T size = 0;
  bool mapped = p.page && map && map(section, p.handle, &there, 0, 0, nullptr, &size, kNotForChildren, 0, PAGE_READWRITE) >= 0;
  CloseHandle(section);
  if (!mapped) return false;
  std::wstring root = wide(foldCase(disk_.root())).substr(0, std::size(p.page->root));
  std::replace(root.begin(), root.end(), L'/', L'\\');
  std::copy(root.begin(), root.end(), p.page->root);
  // With two ways to the project the filter cannot tell what lies outside. Zero makes it stop every time.
  for (auto& [name, hash] : missing_) p.page->known[hash.place()] = hash.exact;
  p.page->rootBytes = disk_.hasOtherWay() ? 0 : (ULONG)(root.size() * sizeof(wchar_t));

  // A jump reaches two gigabytes.
  ULONG64 middle = (ULONG64)GetModuleHandleW(L"ntdll.dll") & ~0xffffull, room = 0;
  for (ULONG64 step = 1; !room && step < 0x7000; ++step)
    for (ULONG64 where : {middle - step * 0x10000, middle + step * 0x10000})
      if (!room) room = (ULONG64)VirtualAllocEx(p.handle, (LPVOID)where, sizeof kFilterCode, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!room || !writeMemory(p.handle, room, kFilterCode, sizeof kFilterCode) || !writeMemory(p.handle, room, &there, sizeof there))
    return false;
  p.code = room;
  return true;
}

// The requests that did not stop still count, because the recorder measures distances in requests.
void Debugger::catchUp(Process& p) {
  if (!p.page) return;
  ULONG outside = p.page->outside, inside = p.page->inside;
  recorder_.pass(p.id, outside - p.outside, inside - p.inside);
  p.outside = outside;
  p.inside = inside;
  if (p.sockets != p.page->sockets) {
    p.sockets = p.page->sockets;
    socket_ = Clock::now();
    nextLook_ = std::min(nextLook_, socket_);
  }
}

// Asking Windows for all connections takes milliseconds. A program connects soon after it made the socket, so that is when we
// ask often.
void Debugger::lookAround(Clock::time_point now) {
  if (now < nextLook_) return;
  findPeers(outside_, [this](int pid) { return processes_.count((DWORD)pid) > 0; });
  auto after = Clock::now();
  Clock::duration pause = now - socket_ < std::chrono::seconds(2) ? std::chrono::milliseconds(20) : std::chrono::milliseconds(1000);
  nextLook_ = after + std::max(pause, (after - now) * 10);
}

// Windows tells us about a new process when that one begins to run. The one that started it may have ended by then, and nobody seems
// to be left. If we left too, Windows would end the new one.
bool Debugger::childComing() {
  HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (list == INVALID_HANDLE_VALUE) return false;
  bool found = false;
  PROCESSENTRY32W e{};
  e.dwSize = sizeof e;
  for (BOOL more = Process32FirstW(list, &e); more && !found; more = Process32NextW(list, &e)) {
    if (!seen_.count(e.th32ParentProcessID)) continue;
    HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, e.th32ProcessID);
    BOOL debugged = FALSE;
    DWORD code = 0;
    found = p && GetExitCodeProcess(p, &code) && code == STILL_ACTIVE && CheckRemoteDebuggerPresent(p, &debugged) && debugged;
    if (p) CloseHandle(p);
  }
  CloseHandle(list);
  return found;
}

void Debugger::know(const NameHash& hash, bool harmless) {
  for (auto& [pid, p] : processes_)
    if (p.page) p.page->known[hash.place()] = harmless ? hash.exact : 0;
}

// A name that was right needs no second look, and neither does one that is missing under every spelling. That ends when a file
// appears that differs from it in case, or a folder above it.
void Debugger::remember(Process& p, const Request& q) {
  if (p.page) p.page->listen = recorder_.waiting(p.id);
  auto now = Clock::now();
  constexpr auto kCallTakes = std::chrono::seconds(2);   // we see a call before it runs, and the file is there only after it
  bool right = recorder_.wasRight();
  if (right && q.creates) return;
  if (!q.from.empty()) {   // a folder may have a new name now, and everything in it
    for (auto& [pid, other] : processes_)
      if (other.page) std::memset(other.page->known, 0, sizeof other.page->known);
    missing_.clear();
    renamed_ = now;
    return;
  }
  std::wstring name = wide(q.path.substr(disk_.root().size()));
  std::replace(name.begin(), name.end(), L'/', L'\\');
  while (!name.empty() && name.back() == L'\\') name.pop_back();
  NameHash hash(name);
  if (q.creates) {
    know(hash, false);
    std::string folded = foldCase(q.path.substr(disk_.root().size()));
    while (!folded.empty() && folded.back() == '/') folded.pop_back();
    missing_.erase(folded);   // a program that starts later gets this list
    for (auto it = missing_.lower_bound(folded + '/'); it != missing_.end() && it->first.starts_with(folded + '/'); it = missing_.erase(it))
      know(it->second, false);
    made_.emplace_back(now, folded);
    while (now - made_.front().first > kCallTakes) made_.pop_front();
  } else if (right) {   // only this process: the recorder wants to know who used the real name
    if (p.page) p.page->known[hash.place()] = hash.exact;
  } else if (recorder_.wasMissing() && now - renamed_ > kCallTakes) {
    std::string folded = foldCase(q.path.substr(disk_.root().size()));
    while (!made_.empty() && now - made_.front().first > kCallTakes) made_.pop_front();
    for (auto& [when, made] : made_)
      if (folded.starts_with(made) && (folded.size() == made.size() || folded[made.size()] == '/')) return;
    know(hash, true);
    missing_.insert_or_assign(folded, hash);
  }
}

void Debugger::onRename(Process& p, const CONTEXT& ctx) {
  struct { ULONG flags, pad; ULONG64 root; ULONG length; } info;
  constexpr size_t nameAt = 20;
  if (!readMemory(p.handle, ctx.R8, &info, nameAt) || info.length < 2 || info.length > 65534) return;
  std::wstring w(info.length / 2, L'\0');
  if (!readMemory(p.handle, ctx.R8 + nameAt, w.data(), w.size() * 2)) return;

  Request q;
  q.from = folderOf(p.handle, ctx.Rcx);
  if (w[0] == L'\\') {
    q.path = disk_.throughRoot(plainPath(w));
  } else {   // next to the old name, or in an open folder
    std::string folder = info.root ? folderOf(p.handle, info.root) : q.from.substr(0, q.from.rfind('/'));
    if (!folder.empty()) q.path = folder + "/" + slashed(w);
  }
  if (q.path.empty()) return;
  q.call = "NtSetInformationFile";
  q.creates = true;
  report(p, q);
}

void Debugger::report(Process& p, Request& q) {
  if (!disk_.covers(q.path)) { recorder_.pass(p.id); return; }
  q.process = p.id;
  q.program = p.program;
  q.own = p.own;
  q.given = [this, &p](const std::string& folder) { return given(p, folder); };
  recorder_.add(q);
  remember(p, q);
}

// A search for one file opens its folder first. When there is no such file under any name, Linux would only say "missing",
// so the folder's name does not count either. Anything else that follows the open leaves it as it is.
void Debugger::reportFolder(Process& p, DWORD tid, const std::wstring* searched) {
  auto it = folderOpens_.find(tid);
  if (it == folderOpens_.end()) return;
  Request q = std::move(it->second.q);
  folderOpens_.erase(it);
  expectNext(p, tid, -1);
  std::error_code ec;
  if (searched && !std::filesystem::exists(forSystem(q.path + "/" + narrow(*searched)), ec) && !ec) {
    recorder_.pass(p.id);
    return;
  }
  report(p, q);
}

bool Debugger::readName(HANDLE p, ULONG64 at, std::wstring& name) {
  UnicodeString u;
  if (!at || !readMemory(p, at, &u, sizeof u) || u.length < 2) return false;
  name.resize(u.length / 2);
  return readMemory(p, u.buffer, name.data(), name.size() * 2);
}

// Where a folder handle of the program points, spelled as on disk.
std::string Debugger::folderOf(HANDLE p, ULONG64 handle) {
  HANDLE dir = nullptr;
  if (!DuplicateHandle(p, (HANDLE)handle, GetCurrentProcess(), &dir, 0, FALSE, DUPLICATE_SAME_ACCESS)) return "";
  static wchar_t buf[32768];
  DWORD n = GetFileType(dir) == FILE_TYPE_DISK ? GetFinalPathNameByHandleW(dir, buf, (DWORD)std::size(buf), 0) : 0;
  CloseHandle(dir);
  return n && n < std::size(buf) ? disk_.throughRoot(plainPath(std::wstring(buf, n))) : "";
}

bool Debugger::parameters(HANDLE p, ULONG64& at, DWORD* parent) {
  static const auto ask = (LONG(WINAPI*)(HANDLE, int, PVOID, ULONG, PULONG))(void*)GetProcAddress(
      GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
  struct { ULONG64 exitStatus, peb, rest[4]; } basic{};
  if (!ask || ask(p, 0, &basic, sizeof basic, nullptr)) return false;
  if (parent) *parent = (DWORD)basic.rest[3];
  return readMemory(p, basic.peb + 0x20, &at, sizeof at);
}

// The program file of a new process. Windows opens it itself, and nobody asks for it first when the program that starts it gives
// the whole path. The command that the user typed does not count.
void Debugger::reportProgram(Process& p) {
  ULONG64 params = 0;
  DWORD parent = 0;
  std::wstring w;
  if (!parameters(p.handle, params, &parent) || !readName(p.handle, params + 0x60, w)) return;
  auto by = processes_.find(parent);
  Request q;
  q.path = disk_.throughRoot(plainPath(w));
  if (by == processes_.end() || q.path.empty()) return;
  q.call = "NtCreateUserProcess";
  q.starts = true;
  report(by->second, q);
}

// Windows hands over a relative path as the handle of the current folder and a name. The filter can take the folder's text from
// the process parameters instead of asking us, but only when it leads to the same place. Behind a link it does not.
void Debugger::trustCurrent(Process& p, ULONG64 handle, const std::string& folder) {
  ULONG64 params = 0, current = 0;
  std::wstring text;
  if (!p.page || p.page->current == handle || !parameters(p.handle, params) ||
      !readMemory(p.handle, params + 0x48, &current, sizeof current) || current != handle || !readName(p.handle, params + 0x38, text))
    return;
  std::string typed = slashed(text);
  while (!typed.empty() && typed.back() == '/') typed.pop_back();
  std::string real = folder.back() == '/' ? folder.substr(0, folder.size() - 1) : folder;
  if (foldCase(typed) == foldCase(real)) p.page->current = handle;
}

// Looks for a folder, spelled just like this, in what the program was started with and in its current folder.
bool Debugger::given(Process& p, const std::string& folder) {
  ULONG64 params = 0;
  if (!parameters(p.handle, params)) return true;   // nothing known, so excuse nothing
  std::wstring w;
  if (readName(p.handle, params + 0x38, w) && slashed(w).find(folder) != std::string::npos) return true;
  if (p.start.empty()) {
    for (ULONG64 at : {0x60, 0x70})   // program, command line
      if (readName(p.handle, params + at, w)) p.start += slashed(w) + '\n';
    ULONG64 environment = 0, size = 0;
    if (readMemory(p.handle, params + 0x80, &environment, sizeof environment) &&
        readMemory(p.handle, params + 0x3f0, &size, sizeof size) && size < (1 << 22)) {
      w.resize(size / 2);
      if (!readMemory(p.handle, environment, w.data(), w.size() * 2)) w.clear();
      for (size_t i = 0; i < w.size();) {
        size_t end = std::min(w.find(L'\0', i), w.size());
        if (end > i && w[i] != L'=') p.start += slashed(w.substr(i, end - i)) + '\n';   // "=C:" is the shell's own folder
        i = end + 1;
      }
    }
  }
  return p.start.find(folder) != std::string::npos;
}

// A debug register belongs to one thread, so nothing in the program's code changes.
bool Debugger::setReturnStop(DWORD tid, ULONG64 at) {
  constexpr ULONG64 kFirstUsed = 3, kFirstKind = 0xf0000;   // in Dr7: Dr0 is on, and what it stops at
  CONTEXT ctx{};
  ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
  if (!GetThreadContext(threads_[tid], &ctx) || (at && (ctx.Dr7 & kFirstUsed))) return false;   // the program has one there
  ctx.Dr0 = at;
  ctx.Dr6 = 0;
  ctx.Dr7 = (ctx.Dr7 & ~(kFirstUsed | kFirstKind)) | (at ? 1 : 0);
  return SetThreadContext(threads_[tid], &ctx);
}

// The program just opened a named pipe. Asking about a pipe hangs while someone waits for data on the same handle. Nobody
// can be waiting yet: the call has not returned, and all threads of the program stand still.
bool Debugger::onReturn(Process& p, DWORD tid, ULONG64 at) {
  auto it = pipeOpens_.find(tid);
  if (it == pipeOpens_.end() || it->second.back != at) return false;
  ULONG64 result = it->second.result, handle = 0;
  pipeOpens_.erase(it);
  setReturnStop(tid, 0);
  CONTEXT ctx{};
  ctx.ContextFlags = CONTEXT_INTEGER;
  HANDLE pipe = nullptr;
  if (!GetThreadContext(threads_[tid], &ctx) || (LONG)ctx.Rax < 0 || !readMemory(p.handle, result, &handle, sizeof handle) ||
      !DuplicateHandle(p.handle, (HANDLE)handle, GetCurrentProcess(), &pipe, 0, FALSE, DUPLICATE_SAME_ACCESS))
    return true;
  ULONG server = 0;
  if (GetNamedPipeServerProcessId(pipe, &server) && server > 4 && server != GetCurrentProcessId() && !processes_.count(server))
    outside_.reached((int)server);
  CloseHandle(pipe);
  return true;
}

void Debugger::onCall(Process& p, DWORD tid, const Call& c, const CONTEXT& ctx) {
  ULONG64 args[] = {ctx.Rcx, ctx.Rdx, ctx.R8, ctx.R9};
  std::wstring w;
  std::string path;
  if (c.attributesArg >= 0) reportFolder(p, tid, nullptr);
  if (c.attributesArg < 0) {
    ULONG64 name = 0;   // tenth argument in both searches
    bool one = readMemory(p.handle, ctx.Rsp + 0x50, &name, sizeof name) && readName(p.handle, name, w) &&
               w.find_first_of(L"*?<>\"") == std::wstring::npos;   // one file, no pattern
    std::string folder = one ? folderOf(p.handle, args[0]) : "";
    auto opened = folderOpens_.find(tid);
    bool same = opened != folderOpens_.end() && foldCase(opened->second.q.path) == foldCase(folder);
    std::string typed = same ? opened->second.q.path : "";   // the handle no longer knows how the folder was asked for
    reportFolder(p, tid, same ? &w : nullptr);
    if (!one) return;
    if (folder.empty()) return;
    path = folder + "/" + narrow(w);
    if (same) {
      std::string changed = changedRoot(typed, disk_.root());
      if (wholePathRewritten(typed + "/" + narrow(w), disk_.root()) || (!changed.empty() && !given(p, changed)))
        path = typed + "/" + narrow(w);
    }
  } else {
    ObjectAttributes oa;
    if (!readMemory(p.handle, args[c.attributesArg], &oa, sizeof oa) || !readName(p.handle, oa.name, w))
      return;   // a bad pointer, or a reopen of an existing handle
    if (oa.root) {
      std::string folder = folderOf(p.handle, oa.root);
      if (!folder.empty()) {
        path = folder + "/" + slashed(w);
        trustCurrent(p, oa.root, folder);
      }
    } else {
      if (foldCase(narrow(w.substr(0, 11))) == "\\device\\afd") socket_ = nextLook_ = Clock::now();
      path = disk_.throughRoot(plainPath(w));
      ULONG64 back = 0;
      if (c.accessArg >= 0 && w.size() > 9 && foldCase(narrow(w.substr(0, 9))) == "\\??\\pipe\\" &&
          readMemory(p.handle, ctx.Rsp, &back, sizeof back) && setReturnStop(tid, back))
        pipeOpens_[tid] = {args[0], back};
    }
  }
  if (path.empty()) return;

  Request q;
  q.path = path;
  q.call = c.name;
  constexpr ULONG64 kJustLooking = FILE_READ_ATTRIBUTES | SYNCHRONIZE | READ_CONTROL;
  q.mainThread = tid == p.mainThread;
  q.checkOnly = c.accessArg < 0 || !(args[c.accessArg] & ~kJustLooking & 0xffffffff);
  // Programs open files with NtCreateFile. NtOpenFile for reading is the system's own loader.
  constexpr ULONG64 kReads = FILE_READ_DATA | FILE_EXECUTE | GENERIC_READ;
  q.loads = !std::strcmp(c.name, "NtOpenFile") && (args[1] & kReads) && !(args[1] & DELETE) &&
            foldCase(path).ends_with(".dll");
  if (c.hasDisposition) {
    ULONG how = 0;   // eighth argument
    if (readMemory(p.handle, ctx.Rsp + 0x40, &how, sizeof how)) q.creates = how != 1 && how != 4;
  }
  ULONG options = 0;   // ninth argument of NtCreateFile, sixth of NtOpenFile
  bool opens = c.accessArg >= 0 && disk_.covers(path) && readMemory(p.handle, ctx.Rsp + (c.hasDisposition ? 0x48 : 0x30), &options, sizeof options);
  q.follows = opens && !(options & FILE_OPEN_REPARSE_POINT);   // the other calls are about the link itself
  if (!c.hasDisposition && opens && (options & FILE_DIRECTORY_FILE)) {
    while (q.path.size() > 3 && q.path.back() == '/') q.path.pop_back();
    folderOpens_[tid] = {GetProcessId(p.handle), std::move(q)};
    expectNext(p, tid, 1);
    return;
  }
  report(p, q);
}

bool Debugger::onBreakpoint(Process& p, DWORD tid, ULONG64 at) {
  auto f = std::find_if(std::begin(kFilterEntries), std::end(kFilterEntries), [&](auto& e) { return p.code && at == p.code + e.stop; });
  if (f == std::end(kFilterEntries)) return false;
  CONTEXT ctx{};
  ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
  if (!GetThreadContext(threads_[tid], &ctx)) return false;
  auto c = std::find_if(std::begin(kCalls), std::end(kCalls), [&](auto& k) { return !std::strcmp(k.name, f->call); });
  if (c != std::end(kCalls)) {
    onCall(p, tid, *c, ctx);
  } else {
    reportFolder(p, tid, nullptr);
    onRename(p, ctx);
  }
  if (ctx.Rip == at + 1) return true;   // already behind the stop
  ctx.Rip = at + 1;
  ctx.ContextFlags = CONTEXT_CONTROL;
  return SetThreadContext(threads_[tid], &ctx);
}

// The program gave a pointer that leads nowhere. The call itself shall say so.
bool Debugger::onFilterFault(Process& p, DWORD tid, ULONG64 at) {
  if (!p.code || at < p.code || at >= p.code + sizeof kFilterCode) return false;
  CONTEXT ctx{};
  ctx.ContextFlags = CONTEXT_CONTROL;
  if (!GetThreadContext(threads_[tid], &ctx)) return false;
  ctx.Rip = p.code + kFilterFail;
  return SetThreadContext(threads_[tid], &ctx);
}

// Closing a bad or protected handle only returns an error. When the program is debugged, ntdll raises an exception as well,
// and programs that do not expect it die: Java did, in every Gradle daemon. The program's own exceptions come from elsewhere.
bool onlyForDebuggers(const EXCEPTION_RECORD& x) {
  constexpr DWORD kNotClosable = 0xc0000235;
  if (x.ExceptionCode != (DWORD)EXCEPTION_INVALID_HANDLE && x.ExceptionCode != kNotClosable) return false;
  static const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");   // at the same address in every process
  HMODULE from = nullptr;
  return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)x.ExceptionAddress, &from) && from == ntdll;
}

// Windows finds a program without its ".exe", but not a script such as npm.cmd. Shells do. Next to it there may be a file without
// an ending, for other systems.
std::wstring scriptFor(const std::wstring& command, const wchar_t* folders = nullptr) {
  for (const wchar_t* ending : {L"", L".bat", L".cmd"}) {
    if (!*ending && !isScript(command)) continue;
    std::wstring found(32768, L'\0');
    DWORD n = SearchPathW(folders, (command + ending).c_str(), nullptr, (DWORD)found.size(), found.data(), nullptr);
    if (n && n < found.size()) return found.substr(0, n);
  }
  return L"";
}

// Windows looks into the current folder before PATH, so "python" would be the python.exe of the project. Gives the program or script
// from PATH. Empty when PATH has none or the command names a folder, and then Windows may look.
std::wstring fromPath(const std::wstring& command) {
  if (command.find_first_of(L"\\/:") != std::wstring::npos) return L"";
  std::wstring folders(32768, L'\0'), found(32768, L'\0');
  DWORD n = GetEnvironmentVariableW(L"PATH", folders.data(), (DWORD)folders.size());
  if (!n || n >= folders.size()) return L"";
  if (!isScript(command)) {
    n = SearchPathW(folders.c_str(), command.c_str(), L".exe", (DWORD)found.size(), found.data(), nullptr);
    if (n && n < found.size() && foldCase(narrow(found.substr(0, n))).ends_with(".exe")) return found.substr(0, n);
  }
  return scriptFor(command, folders.c_str());
}

BOOL WINAPI ignoreCtrl(DWORD type) { return type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT; }

WatchResult Debugger::run() {
  auto lineFor = [this](const std::wstring& program, void (*add)(std::wstring&, const std::wstring&)) {
    std::wstring line;
    add(line, program);
    for (size_t i = 1; i < options_.command.size(); ++i) add(line, wide(options_.command[i]));
    return line;
  };
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  // Without this Windows gives debugged programs a slow heap with extra checks.
  SetEnvironmentVariableW(L"_NO_DEBUG_HEAP", L"1");
  std::fflush(nullptr);
  // "cd c:\\game" leaves the typed letters in the current folder, and every relative path would inherit them.
  std::error_code ec;
  auto folder = spelledOnDisk(std::filesystem::current_path(ec));
  rememberListeners(outside_);
  auto start = [&](std::wstring line, const wchar_t* with = nullptr) {
    return CreateProcessW(with, line.data(), nullptr, nullptr, TRUE, DEBUG_PROCESS, nullptr, folder.empty() ? nullptr : folder.c_str(),
                          &si, &pi);
  };
  std::wstring program = wide(options_.command[0]);
  std::wstring known = fromPath(program);
  bool script = isScript(known.empty() ? program : known);
  bool started = !script && start(lineFor(program, addArgument), known.empty() ? nullptr : known.c_str());
  if (!started) {
    DWORD why = script ? ERROR_FILE_NOT_FOUND : GetLastError();
    if (std::wstring file = script && !known.empty() ? known : scriptFor(program); !file.empty()) {
      std::wstring line = lineFor(file, addForScript), shell(MAX_PATH, L'\0');
      if (line.find_first_of(L"\r\n") != std::wstring::npos) {
        result_.error = "cannot start " + options_.command[0] + ": a script cannot get an argument with a line break";
        return result_;
      }
      shell.resize(GetSystemDirectoryW(shell.data(), MAX_PATH));
      shell += L"\\cmd.exe";
      started = start(L"cmd.exe /e:on /v:off /s /c \"" + line + L"\"", shell.c_str());
      why = GetLastError();
    }
    if (!started) {
      result_.error = "cannot start " + options_.command[0] + ": " + systemError(why);
      return result_;
    }
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  SetConsoleCtrlHandler(ignoreCtrl, TRUE);

  auto begin = Clock::now(), checked = begin;
  std::optional<Clock::time_point> mainGone;
  Clock::time_point last = begin;   // when we saw a process
  bool stopped = false, any = false;

  while (!any || !processes_.empty() || (!stopped && Clock::now() - last < std::chrono::seconds(5) && childComing())) {
    auto now = Clock::now();
    if (!processes_.empty()) last = now;
    if (!stopped && !mainGone && options_.timeLimit && now - begin >= std::chrono::seconds(options_.timeLimit)) {
      result_.timedOut = stopped = true;
      stopAll();
    }
    if (!stopped && mainGone && now - *mainGone > std::chrono::seconds(2)) {
      std::set<std::string> busy;
      for (auto& [pid, p] : processes_) {
        catchUp(p);
        if (recorder_.askedSinceMark(p.id)) busy.insert(p.program);
      }
      if (!busy.empty()) result_.gaps.insert(leftBehind(busy));
      stopped = true;
      stopAll();
    }

    if (now - checked >= std::chrono::milliseconds(20)) {
      for (auto& [pid, p] : processes_) catchUp(p);
      lookAround(now);
      outside_.check();
      checked = now;
    }

    DEBUG_EVENT e;
    if (!WaitForDebugEvent(&e, 20)) {
      if (GetLastError() == ERROR_SEM_TIMEOUT) continue;
      result_.error = "lost the program: " + systemError(GetLastError());
      return result_;
    }
    DWORD answer = DBG_CONTINUE;
    if (auto known = processes_.find(e.dwProcessId); known != processes_.end()) catchUp(known->second);
    switch (e.dwDebugEventCode) {
      case CREATE_PROCESS_DEBUG_EVENT: {
        any = true;
        seen_.insert(e.dwProcessId);
        Process& p = processes_[e.dwProcessId];
        p.handle = e.u.CreateProcessInfo.hProcess;   // closed by the system
        p.id = ++nextId_;
        threads_[e.dwThreadId] = e.u.CreateProcessInfo.hThread;
        p.mainThread = e.dwThreadId;
        wchar_t buf[2048];
        DWORD n = 2048;
        if (QueryFullProcessImageNameW(p.handle, 0, buf, &n)) {
          p.program = toUtf8(std::filesystem::path(buf).filename());
          p.own = disk_.covers(disk_.throughRoot(slashed(buf)));
        }
        if (e.u.CreateProcessInfo.hFile) CloseHandle(e.u.CreateProcessInfo.hFile);
        if (stopped) {   // it started while we stopped the others
          p.armed = true;
          TerminateProcess(p.handle, 1);
          break;
        }
        BOOL is32 = FALSE;
        if (IsWow64Process(p.handle, &is32) && is32) {
          p.armed = true;
          result_.gaps.insert(p.program + " is a 32-bit program and was not checked");
        }
        break;
      }
      case CREATE_THREAD_DEBUG_EVENT:
        threads_[e.dwThreadId] = e.u.CreateThread.hThread;
        break;
      case EXIT_THREAD_DEBUG_EVENT:
        reportFolder(processes_[e.dwProcessId], e.dwThreadId, nullptr);
        threads_.erase(e.dwThreadId);
        pipeOpens_.erase(e.dwThreadId);
        break;
      case EXIT_PROCESS_DEBUG_EVENT:
        for (auto it = folderOpens_.begin(); it != folderOpens_.end();) {
          DWORD tid = it->first;
          bool ours = it->second.process == e.dwProcessId;
          ++it;
          if (ours) reportFolder(processes_[e.dwProcessId], tid, nullptr);
        }
        if (e.dwProcessId == pi.dwProcessId && !mainGone) {   // Windows soon gives the number to another one
          result_.exitCode = (int)e.u.ExitProcess.dwExitCode;
          mainGone = Clock::now();
          for (auto& [pid, p] : processes_) catchUp(p);
          recorder_.mark();
        }
        threads_.erase(e.dwThreadId);
        pipeOpens_.erase(e.dwThreadId);
        if (FilterPage* page = processes_[e.dwProcessId].page) UnmapViewOfFile(page);
        processes_.erase(e.dwProcessId);
        break;
      case LOAD_DLL_DEBUG_EVENT:
        // ntdll is always the first library in.
        if (e.u.LoadDll.lpBaseOfDll == (LPVOID)GetModuleHandleW(L"ntdll.dll")) {
          Process& p = processes_[e.dwProcessId];
          if (!stopped) reportProgram(p);
          arm(p);
        }
        if (e.u.LoadDll.hFile) CloseHandle(e.u.LoadDll.hFile);
        break;
      case EXCEPTION_DEBUG_EVENT: {
        auto& x = e.u.Exception.ExceptionRecord;
        Process& p = processes_[e.dwProcessId];
        answer = DBG_EXCEPTION_NOT_HANDLED;
        if (x.ExceptionCode == EXCEPTION_BREAKPOINT) {
          if (onBreakpoint(p, e.dwThreadId, (ULONG64)x.ExceptionAddress)) answer = DBG_CONTINUE;
          else if (!p.started) { p.started = true; answer = DBG_CONTINUE; }
        } else if (x.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || x.ExceptionCode == EXCEPTION_GUARD_PAGE) {
          if (onFilterFault(p, e.dwThreadId, (ULONG64)x.ExceptionAddress)) answer = DBG_CONTINUE;
        } else if (x.ExceptionCode == EXCEPTION_SINGLE_STEP) {
          if (onReturn(p, e.dwThreadId, (ULONG64)x.ExceptionAddress)) answer = DBG_CONTINUE;
        } else if (onlyForDebuggers(x)) {
          answer = DBG_CONTINUE;
        } else if (x.ExceptionCode == 0x4000001f) {   // the same for 32-bit programs
          answer = DBG_CONTINUE;
        }
        break;
      }
      default:
        break;
    }
    ContinueDebugEvent(e.dwProcessId, e.dwThreadId, answer);
  }
  result_.gaps.merge(outside_.gaps());
  result_.hints = outside_.hints();
  return result_;
}

}  // namespace

WatchResult watch(const WatchOptions& options, const Disk& disk, Recorder& recorder) {
  return Debugger(options, disk, recorder).run();
}
