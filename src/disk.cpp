#include "disk.hpp"

#include <chrono>
#include <vector>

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

std::string foldCase(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return s;
}

bool wholePathRewritten(const std::string& asked, const std::string& root) {
  size_t from = asked.size() > 1 && asked[1] == ':' ? 2 : 0;   // drive letters vary anyway
  if (asked.size() < root.size() || asked.compare(from, root.size() - from, root, from, root.size() - from) == 0) return false;
  bool capitals = false, small = false;
  for (size_t i = from; i < asked.size(); ++i) {
    capitals |= asked[i] >= 'A' && asked[i] <= 'Z';
    small |= asked[i] >= 'a' && asked[i] <= 'z';
  }
  return !(capitals && small);
}

static std::string normal(const std::string& path) {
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

Disk::Disk(std::string root) : root_(normal(root)), foldedRoot_(foldCase(root_)) {}

bool Disk::covers(const std::string& path) const { return under(foldCase(normal(path)), foldedRoot_); }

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

const Disk::Listing* Disk::list(const std::string& dir, Listing& scratch) {
  std::error_code ec;
  fs::path native = toNative(dir);
  auto stamp = fs::last_write_time(native, ec);
  if (ec) return nullptr;
  auto it = cache_.find(dir);
  if (it != cache_.end() && it->second.stamp == stamp) return &it->second;

  scratch = {};
  scratch.stamp = stamp;
  fs::directory_iterator d(native, ec), end;
  for (; !ec && d != end; d.increment(ec)) {
    std::string name = toUtf8(d->path().filename());
    // With several candidates the first in byte order wins, so reports are stable.
    auto [f, fresh] = scratch.folded.try_emplace(foldCase(name), name);
    if (!fresh && name < f->second) f->second = name;
    scratch.names.insert(std::move(name));
  }
  if (ec) return nullptr;
  // A folder changed moments ago can change again within one clock tick.
  if (fs::file_time_type::clock::now() - stamp < std::chrono::seconds(2)) return &scratch;
  return &(cache_[dir] = std::move(scratch));
}

Spelling Disk::look(const std::string& path) {
  Spelling out;
  std::string cur;
  std::vector<std::string> parts;
  size_t rootParts = split(root_).size();

  // Walk the path as it was asked, so ".." after a link means what the system means by it.
  auto asked = split(path);
  auto rootSplit = split(root_);
  bool direct = asked.size() >= rootParts;
  for (size_t i = 0; direct && i < rootParts; ++i) direct = foldCase(asked[i]) == foldCase(rootSplit[i]);
  if (!direct) asked = split(normal(path));
  if (asked.size() < rootParts) return out;

  size_t firstWrong = std::string::npos;
#ifndef _WIN32   // there the way to the project says nothing about another machine
  for (size_t i = 0; i < rootParts; ++i)
    if (asked[i] != rootSplit[i] && firstWrong == std::string::npos) firstWrong = i;
#endif
  cur = root_ == "/" ? "" : root_;

  for (size_t i = rootParts; i < asked.size(); ++i) {
    const std::string& part = asked[i];
    if (part == ".") continue;
    if (part == "..") { cur += "/.."; continue; }
    Listing scratch;
    const Listing* l = list(cur.empty() ? "/" : cur, scratch);
    if (!l) return out;
    if (l->names.count(part)) { cur += "/" + part; continue; }
    auto hit = l->folded.find(foldCase(part));
    if (hit == l->folded.end()) return out;
    if (firstWrong == std::string::npos) firstWrong = i;
    cur += "/" + hit->second;
  }

  if (firstWrong == std::string::npos) { out.kind = Spelling::Exact; return out; }
  out.kind = Spelling::CaseOnly;
#ifdef _WIN32
  out.rewritten = wholePathRewritten(path, root_);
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
