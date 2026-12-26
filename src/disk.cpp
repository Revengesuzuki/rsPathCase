#include "disk.hpp"

#include <chrono>
#include <cwchar>
#include <cstdint>
#include <fstream>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

fs::path toNative(const std::string& s) {
#ifdef _WIN32
  return fs::path(std::u8string(s.begin(), s.end()));
#else
  return fs::path(s);
#endif
}

std::string toUtf8(const fs::path& p) {
#ifdef _WIN32
  try {
    auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
  } catch (const std::exception&) {
    return "?";   // a name with broken UTF-16
  }
#else
  return p.string();
#endif
}

fs::path forSystem(const std::string& s) {
#ifdef _WIN32
  if (s.size() == 2 && s[1] == ':') return toNative(s + "/");
  if (s.size() > 200) {   // the limit is 260, or 248 for a folder
    fs::path p = toNative(s).make_preferred();
    return s.rfind("//", 0) == 0 ? fs::path(L"\\\\?\\UNC\\" + p.wstring().substr(2)) : fs::path(L"\\\\?\\" + p.wstring());
  }
#endif
  return toNative(s);
}

#ifdef _WIN32
fs::path finalPath(const fs::path& p) {
  HANDLE h = CreateFileW(p.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (h == INVALID_HANDLE_VALUE) return {};
  std::wstring real(32768, L'\0');
  DWORD n = GetFinalPathNameByHandleW(h, real.data(), (DWORD)real.size(), 0);
  CloseHandle(h);
  if (!n || n >= real.size()) return {};
  real.resize(n);
  if (real.rfind(L"\\\\?\\UNC\\", 0) == 0) return fs::path(L"\\\\" + real.substr(8));
  return fs::path(real.substr(real.rfind(L"\\\\?\\", 0) == 0 ? 4 : 0));
}

fs::path spelledOnDisk(const fs::path& p) {
  fs::path real = finalPath(p);
  bool same = CompareStringOrdinal(real.c_str(), -1, p.c_str(), -1, TRUE) == CSTR_EQUAL;
  return same ? real : p;
}
#endif

bool isAssembly(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  auto number = [&](std::uint64_t at, int bytes) {
    unsigned char b[4] = {};
    f.seekg((std::streamoff)at);
    f.read((char*)b, bytes);
    return f ? b[0] | b[1] << 8 | b[2] << 16 | (std::uint32_t)b[3] << 24 : 0u;
  };
  std::uint64_t header = number(0x3c, 4);
  if (number(0, 2) != 0x5a4d || number(header, 4) != 0x4550) return false;   // "MZ" and "PE"
  std::uint64_t optional = header + 24, folders = optional + (number(optional, 2) == 0x20b ? 112 : 96);
  return number(folders + 14 * 8, 4) != 0;   // the .NET header
}

std::string foldCase(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return s;
}

static bool oneCase(const std::string& s, size_t from) {
  bool capitals = false, small = false;
  for (size_t i = from; i < s.size(); ++i) {
    capitals |= s[i] >= 'A' && s[i] <= 'Z';
    small |= s[i] >= 'a' && s[i] <= 'z';
  }
  return !(capitals && small);
}

bool wholePathRewritten(const std::string& asked, const std::string& root) {
  size_t from = asked.size() > 1 && asked[1] == ':' ? 2 : 0;   // drive letters vary anyway
  if (asked.size() < root.size() || asked.compare(from, root.size() - from, root, from, root.size() - from) == 0) return false;
  return oneCase(asked, from);
}

std::string changedRoot(const std::string& start, const std::string& root) {
  if (start.size() < root.size() || start.compare(0, root.size(), root) == 0 || !oneCase(start, 0)) return "";
  return start.substr(0, root.size());
}

// Most paths are clean already, and taking them apart is slow.
static bool isNormal(const std::string& s) {
  bool rooted = s.size() > 1 && (s[0] == '/' || (s[1] == ':' && s[2] == '/'));
  if (!rooted || s.back() == '/') return false;
  for (size_t i = s.find('/'); i != std::string::npos; i = s.find('/', i + 1)) {
    if (s[i + 1] == '/') return false;
    if (s[i + 1] != '.') continue;
    size_t j = i + (s[i + 2] == '.' ? 3 : 2);   // the string ends in a zero, so this stays inside
    if (j >= s.size() || s[j] == '/') return false;
  }
  return true;
}

static std::string normal(const std::string& path) {
  if (isNormal(path)) return path;
  std::string s = toUtf8(toNative(path).lexically_normal());
  while (s.size() > 1 && s.back() == '/') s.pop_back();
  return s;
}

static std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> parts;
  for (size_t i = 0; i < s.size();) {
    size_t j = s.find('/', i);
    if (j == std::string::npos) j = s.size();
    if (j > i) parts.push_back(s.substr(i, j - i));
    i = j + 1;
  }
  return parts;
}

static bool under(const std::string& path, const std::string& root) {
  if (root == "/") return true;
  return path.compare(0, root.size(), root) == 0 && (path.size() == root.size() || path[root.size()] == '/');
}

Disk::Disk(std::string root, std::string otherWay)
    : root_(normal(root)), foldedRoot_(foldCase(root_)), otherWay_(otherWay.empty() ? "" : normal(otherWay)) {
#ifdef _WIN32
  otherWay_ = foldCase(otherWay_);
  if (otherWay_ == foldedRoot_) otherWay_.clear();
#else
  if (otherWay_ == root_) otherWay_.clear();
#endif
}

std::string Disk::throughRoot(const std::string& path) const {
  if (otherWay_.empty()) return path;
#ifdef _WIN32
  bool there = under(foldCase(path.substr(0, otherWay_.size() + 1)), otherWay_);
#else
  bool there = under(path, otherWay_);
#endif
  if (there) return root_ + path.substr(otherWay_.size());
  if (isNormal(path)) return path;
  std::string clean = normal(path);   // "/way/x/../link"
  return isNormal(clean) && throughRoot(clean) != clean ? throughRoot(clean) : path;
}

bool Disk::covers(const std::string& path) const {
  if (!isNormal(path)) return under(foldCase(normal(path)), foldedRoot_);
  return path.size() >= root_.size() && under(foldCase(path.substr(0, root_.size() + 1)), foldedRoot_);
}

std::string Disk::shorten(const std::string& path) const {
  std::string p = normal(path);
#ifdef _WIN32
  if (!under(foldCase(p), foldedRoot_)) return p;
#else
  // Keep the whole path when the root itself is misspelled.
  if (!under(p, root_)) return p;
#endif
  size_t cut = root_ == "/" ? 1 : root_.size() + 1;
  return p.size() > cut ? p.substr(cut) : ".";
}

#ifdef _WIN32
// Junctions and other things that lead elsewhere do not exist on Linux.
static bool isLink(const WIN32_FIND_DATAW& d) {
  return (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && d.dwReserved0 == IO_REPARSE_TAG_SYMLINK;
}

// What a link names, in the letters that whoever made it used.
static std::string targetOf(const std::string& link) {
  std::error_code ec;
  std::string to = toUtf8(fs::read_symlink(forSystem(link), ec));
  if (ec) return "";
  return to.rfind("//?/", 0) == 0 ? to.substr(4) : to;
}

// The library's own way fails on long paths with some compilers, and asks about every file in a folder.
static bool changedAt(const fs::path& dir, std::int64_t& stamp, bool& longAgo) {
  auto number = [](const FILETIME& t) { return (std::int64_t)t.dwHighDateTime << 32 | t.dwLowDateTime; };
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(dir.c_str(), GetFileExInfoStandard, &d) || !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
  FILETIME now;
  GetSystemTimeAsFileTime(&now);
  stamp = number(d.ftLastWriteTime);
  longAgo = number(now) - stamp >= 20'000'000;
  return true;
}

template <class F>
static bool eachName(const fs::path& dir, F&& found) {
  WIN32_FIND_DATAW d;
  HANDLE h = FindFirstFileExW((dir / L"*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
  if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;   // the top of an empty drive
  bool more = true;
  while (more && (!std::wcscmp(d.cFileName, L".") || !std::wcscmp(d.cFileName, L"..") || found(toUtf8(fs::path(d.cFileName)), isLink(d))))
    more = FindNextFileW(h, &d);
  bool ok = more || GetLastError() == ERROR_NO_MORE_FILES;
  FindClose(h);
  return ok;
}
#else
static bool changedAt(const fs::path& dir, std::int64_t& stamp, bool& longAgo) {
  std::error_code ec;
  auto t = fs::last_write_time(dir, ec);
  stamp = t.time_since_epoch().count();
  longAgo = fs::file_time_type::clock::now() - t >= std::chrono::seconds(2);
  return !ec;
}

template <class F>
static bool eachName(const fs::path& dir, F&& found) {
  std::error_code ec;
  fs::directory_iterator d(dir, ec), end;
  for (; !ec && d != end; d.increment(ec))
    if (!found(d->path().filename().string(), false)) return true;
  return !ec;
}
#endif

// Asks the system for this one name. A folder can hold thousands, and a build that fills it changes it all the time.
static bool there(const fs::path& dir, const std::string& name, std::string& real, [[maybe_unused]] bool& link) {
#ifdef _WIN32
  if (name.find_first_of("*?<>\"") != std::string::npos) return false;
  WIN32_FIND_DATAW d;
  HANDLE h = FindFirstFileExW((dir / toNative(name)).c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
  if (h == INVALID_HANDLE_VALUE) return false;
  FindClose(h);
  link = isLink(d);
  real = toUtf8(fs::path(d.cFileName));   // the way it is on the disk, or the long form of "HEROPI~1.PNG"
  return true;
#else
  std::error_code ec;
  real = name;
  return fs::exists(fs::symlink_status(dir / name, ec));
#endif
}

Disk::Match Disk::find(const std::string& dir, const std::string& name, std::string& real, [[maybe_unused]] bool creates, bool& link) {
  using Clock = std::chrono::steady_clock;
  fs::path native = forSystem(dir);
  std::string wanted = foldCase(name);
  std::int64_t stamp = 0;
  // A folder changed moments ago can change again within one clock tick.
  bool settled = false;
#ifdef _WIN32
  if (!changedAt(native, stamp, settled)) return None;
  if (!settled) {
    if (!there(native, name, real, link) || foldCase(real) != wanted) return None;
    if (real == name) return Same;   // else the listing may still have it: a folder can be set to tell letters apart
  }
#else
  if (there(native, name, real, link)) return Same;
  if (!changedAt(native, stamp, settled)) return None;
#endif
  auto it = cache_.find(dir);
  for (bool again = false;; again = true) {
    bool current = it != cache_.end() && !again && it->second.settled && it->second.stamp == stamp;
    // Reading a large folder for every new file would take longer than the build. An old listing knows the names that the run
    // added since, and it is never older than twenty times what reading it cost.
    bool old = it != cache_.end() && !again && !settled && it->second.names.size() >= 256 && Clock::now() < it->second.until;
    if (!current && !old) {
      Listing fresh;
      fresh.stamp = stamp;
      fresh.settled = settled;
      auto begin = Clock::now();
      if (!eachName(native, [&](std::string found, bool isLink) {
            // With several candidates the first in byte order wins, so reports are stable.
            auto [f, first] = fresh.folded.try_emplace(foldCase(found), found);
            if (!first && found < f->second) f->second = found;
            if (isLink) fresh.links.insert(found);
            fresh.names.insert(std::move(found));
            return true;
          }))
        return None;
      fresh.until = Clock::now() + (Clock::now() - begin) * 20;
      it = cache_.insert_or_assign(dir, std::move(fresh)).first;
      again = true;
    }
#ifdef _WIN32
    if (auto hit = it->second.folded.find(wanted); hit == it->second.folded.end()) {
      if (!old) return None;
    } else if (!it->second.names.count(name)) {
      if (settled) real = hit->second;
      return OtherCase;
    } else if (!old) {
      link = it->second.links.count(name) > 0;
      return Same;
    }
#else
    auto [hit, added] = it->second.folded.try_emplace(wanted, name);   // for the next request, when this one makes the file
    if (added) {
      if (creates) it->second.names.insert(name);
      else it->second.folded.erase(hit);
      return None;
    }
    // The listing may be old, or have a name that the program never managed to make.
    if (hit->second != name && there(native, hit->second, real, link)) {
      if (creates) {
        it->second.names.insert(name);
        if (name < hit->second) hit->second = name;
      }
      return OtherCase;
    }
    if (again) return None;
#endif
  }
}

Spelling Disk::look(const std::string& path, bool creates, [[maybe_unused]] bool follow) {
  Spelling out;
  std::string cur;
  size_t rootParts = split(root_).size();

  // Walk the path as it was asked, so ".." after a link means what the system means by it.
  auto asked = split(path);
  auto rootSplit = split(root_);
  bool direct = asked.size() >= rootParts;
  for (size_t i = 0; direct && i < rootParts; ++i) direct = foldCase(asked[i]) == foldCase(rootSplit[i]);
  if (!direct) asked = split(normal(path));
  if (asked.size() < rootParts) return out;

  size_t firstWrong = std::string::npos;
  [[maybe_unused]] size_t lastWrong = 0;
#ifndef _WIN32   // there the way to the project says nothing about another machine
  for (size_t i = 0; i < rootParts; ++i)
    if (asked[i] != rootSplit[i] && firstWrong == std::string::npos) firstWrong = i;
#endif
  cur = root_ == "/" ? "" : root_;

  size_t first = rootParts;
#ifdef _WIN32
  // Most requests go to a folder that was right a moment ago. Making or renaming something ends that for its name.
  std::string whole = cur, folder;
  for (size_t i = rootParts; i < asked.size(); ++i) {
    if (asked[i] == "." || asked[i] == "..") { whole.clear(); break; }
    if (i + 1 == asked.size()) folder = whole;
    whole += "/" + asked[i];
  }
  if (creates && !whole.empty()) {
    std::string made = foldCase(whole);
    for (auto it = right_.lower_bound(made); it != right_.end() && it->first.starts_with(made);)
      it = it->first.size() == made.size() || it->first[made.size()] == '/' ? right_.erase(it) : std::next(it);
  }
  if (whole.empty()) folder.clear();
  if (auto it = folder.empty() ? right_.end() : right_.find(foldCase(folder)); it != right_.end() && it->second == folder) {
    first = asked.size() - 1;
    cur = folder;
  }
#endif

  for (size_t i = first; i < asked.size(); ++i) {
    const std::string& part = asked[i];
    if (part == ".") continue;
    if (part == "..") { cur += "/.."; continue; }
    std::string real;
    bool link = false;
    Match m = find(cur.empty() ? "/" : cur, part, real, creates && i + 1 == asked.size(), link);
    if (m == None) return out;
    if (m == Same) {
      cur += "/" + part;
#ifdef _WIN32
      if (link && out.behindLink.empty() && firstWrong == std::string::npos && (follow || i + 1 < asked.size())) {
        std::string to = targetOf(cur);
        if (!to.empty() && to.find(':') != 1 && to[0] != '/') to = cur.substr(0, cur.rfind('/') + 1) + to;
        for (size_t k = i + 1; !to.empty() && k < asked.size(); ++k) to += "/" + asked[k];
        out.behindLink = to;
      }
      if (cur == folder && out.behindLink.empty()) right_.insert_or_assign(foldCase(folder), folder);
#endif
      continue;
    }
    if (firstWrong == std::string::npos) firstWrong = i;
    lastWrong = i;
    cur += "/" + real;
  }

  if (firstWrong == std::string::npos) { out.kind = Spelling::Exact; return out; }
  out.kind = Spelling::CaseOnly;
#ifdef _WIN32
  out.rewritten = wholePathRewritten(path, root_);
  std::string start = root_.rfind("//", 0) == 0 ? "//" : "";
  for (size_t i = 0; i <= lastWrong; ++i) start += (i ? "/" : "") + asked[i];
  out.changedRoot = changedRoot(start, root_);
#endif
  out.real = cur;
  for (size_t i = firstWrong; i < asked.size(); ++i) out.tail += (out.tail.empty() ? "" : "/") + asked[i];
  return out;
}

bool Disk::ignoresCase(bool& answer) const {
  auto swapped = [](std::string s) {
    for (char& c : s) {
      if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
      else if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    }
    return s;
  };
  auto probe = [&](const fs::path& dir, const std::string& name) {
    std::string other = swapped(name);
    if (other == name) return false;
    std::error_code ec;
    // A real twin would make the answer meaningless.
    for (fs::directory_iterator d(dir, ec), end; !ec && d != end; d.increment(ec))
      if (toUtf8(d->path().filename()) == other) return false;
    if (ec) return false;
    answer = fs::exists(fs::symlink_status(dir / toNative(other), ec));
    return true;
  };
  std::error_code ec;
  fs::path root = toNative(root_);
  int tried = 0;
  for (fs::directory_iterator d(root, ec), end; !ec && d != end && tried < 16; d.increment(ec), ++tried)
    if (probe(root, toUtf8(d->path().filename()))) return true;
  return probe(root.parent_path(), toUtf8(root.filename()));
}
