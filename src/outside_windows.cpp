#include "outside_windows.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include <cstring>
#include <set>
#include <utility>
#include <vector>

namespace {

struct Handle {
  HANDLE h;
  explicit Handle(int pid) : h(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, (DWORD)pid)) {}
  ~Handle() { if (h) CloseHandle(h); }
  Handle(const Handle&) = delete;
};

// One text from the start parameters of a process: 0x38 is the current folder, 0x70 the command line.
std::string parameter(int pid, ULONG64 offset) {
  static const auto ask = (LONG(WINAPI*)(HANDLE, int, PVOID, ULONG, PULONG))(void*)GetProcAddress(
      GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
  Handle p(pid);
  if (!p.h || !ask) return "";
  auto read = [&](ULONG64 at, void* to, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(p.h, (LPCVOID)at, to, n, &got) && got == n;
  };
  struct { ULONG64 exitStatus, peb, rest[4]; } basic{};
  ULONG64 params = 0;
  struct { USHORT length, maximum; ULONG pad; ULONG64 buffer; } text{};
  if (ask(p.h, 0, &basic, sizeof basic, nullptr) || !read(basic.peb + 0x20, &params, sizeof params) ||
      !read(params + offset, &text, sizeof text) || text.length < 2)
    return "";
  std::wstring w(text.length / 2, L'\0');
  if (!read(text.buffer, w.data(), w.size() * 2)) return "";
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
  for (char& c : s) if (c == '\\') c = '/';
  return s;
}

struct Connection { DWORD state, here, there; int pid; };

template <class Table, class Row>
void readTable(int family, std::vector<Connection>& out, bool (*local)(const Row&)) {
  static std::vector<char> room(1 << 16);
  DWORD size = (DWORD)room.size(), answer;
  while ((answer = GetExtendedTcpTable(room.data(), &size, FALSE, family, TCP_TABLE_OWNER_PID_ALL, 0)) == ERROR_INSUFFICIENT_BUFFER)
    room.resize(size + size / 2);
  if (answer) return;
  auto* t = (const Table*)room.data();
  for (DWORD i = 0; i < t->dwNumEntries; ++i) {
    auto& r = t->table[i];
    if (r.dwState == MIB_TCP_STATE_LISTEN || (r.dwState == MIB_TCP_STATE_ESTAB && local(r)))
      out.push_back({r.dwState, r.dwLocalPort, r.dwRemotePort, (int)r.dwOwningPid});
  }
}

std::vector<Connection> connections() {
  std::vector<Connection> out;
  readTable<MIB_TCPTABLE_OWNER_PID, MIB_TCPROW_OWNER_PID>(AF_INET, out, [](const MIB_TCPROW_OWNER_PID& r) {
    return (r.dwRemoteAddr & 0xff) == 127 || r.dwRemoteAddr == r.dwLocalAddr;
  });
  readTable<MIB_TCP6TABLE_OWNER_PID, MIB_TCP6ROW_OWNER_PID>(AF_INET6, out, [](const MIB_TCP6ROW_OWNER_PID& r) {
    auto& a = *(const in6_addr*)r.ucRemoteAddr;
    return IN6_IS_ADDR_LOOPBACK(&a) || !std::memcmp(r.ucRemoteAddr, r.ucLocalAddr, sizeof r.ucLocalAddr) || (IN6_IS_ADDR_V4MAPPED(&a) && a.u.Byte[12] == 127);
  });
  return out;
}

}  // namespace

// We only look at the current folder here. Windows has no cheap way to list the open files of another process.
std::set<std::string> tiesOf(int pid, const Disk& disk, bool) {
  std::string folder = disk.throughRoot(parameter(pid, 0x38));
  while (folder.size() > 3 && folder.back() == '/') folder.pop_back();
  if (folder.empty() || !disk.covers(folder)) return {};
  return {folder};
}

std::uint64_t bornAt(int pid) {
  Handle p(pid);
  FILETIME born, other;
  if (!p.h || !GetProcessTimes(p.h, &born, &other, &other, &other)) return 0;
  return (std::uint64_t)born.dwHighDateTime << 32 | born.dwLowDateTime;
}

std::string nameOf(int pid) {
  Handle p(pid);
  wchar_t buf[2048];
  DWORD n = 2048;
  return p.h && QueryFullProcessImageNameW(p.h, 0, buf, &n) ? toUtf8(std::filesystem::path(buf).filename()) : "";
}

bool startedWith(int pid, const std::string& folder) {
  return names(foldCase(parameter(pid, 0x70)), foldCase(folder));
}

void rememberListeners(Outside& outside) {
  for (auto& c : connections())
    if (c.state == MIB_TCP_STATE_LISTEN) outside.known(c.pid);
}

void findPeers(Outside& outside, const std::function<bool(int)>& watched) {
  auto all = connections();
  // Both ends are in the table. We remember where ours lead first, because a program may have thousands and a daemon is not
  // looked at while we compare.
  std::set<std::pair<DWORD, DWORD>> ends;
  for (auto& ours : all)
    if (ours.state == MIB_TCP_STATE_ESTAB && watched(ours.pid)) ends.insert({ours.there, ours.here});
  std::set<int> peers;
  for (auto& c : all)
    if (c.state == MIB_TCP_STATE_ESTAB && ends.count({c.here, c.there}) && c.pid > 4 && c.pid != (int)GetCurrentProcessId() && !watched(c.pid))
      peers.insert(c.pid);
  for (int pid : peers) outside.reached(pid);
}
