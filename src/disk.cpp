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

Disk::Disk(std::string root) : root_(normal(root)), foldedRoot_(foldCase(root_)) {}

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

Disk::Match Disk::find(const std::string& dir, const std::string& name, std::string& real) {
  std::error_code ec;
  fs::path native = toNative(dir);
  auto stamp = fs::last_write_time(native, ec);
  if (ec) return None;
  auto it = cache_.find(dir);
  std::string wanted = foldCase(name);

  if (it == cache_.end() || it->second.stamp != stamp) {
    // A folder changed moments ago can change again within one clock tick, so it is read but not kept.
    bool keep = fs::file_time_type::clock::now() - stamp >= std::chrono::seconds(2);
    Listing fresh;
    fresh.stamp = stamp;
    Match match = None;
    fs::directory_iterator d(native, ec), end;
    for (; !ec && d != end; d.increment(ec)) {
      std::string found = toUtf8(d->path().filename());
      if (!keep) {
        if (found.size() != name.size()) continue;
        if (found == name) return Same;
        // With several candidates the first in byte order wins, so reports are stable.
        if (foldCase(found) == wanted && (match == None || found < real)) { match = OtherCase; real = found; }
        continue;
      }
      auto [f, first] = fresh.folded.try_emplace(foldCase(found), found);
      if (!first && found < f->second) f->second = found;
      fresh.names.insert(std::move(found));
    }
    if (ec) return None;
    if (!keep) return match;
    it = cache_.insert_or_assign(dir, std::move(fresh)).first;
  }
  if (it->second.names.count(name)) return Same;
  auto hit = it->second.folded.find(wanted);
  if (hit == it->second.folded.end()) return None;
  real = hit->second;
  return OtherCase;
}

Spelling Disk::look(const std::string& path) {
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
#ifndef _WIN32   // there the way to the project says nothing about another machine
  for (size_t i = 0; i < rootParts; ++i)
    if (asked[i] != rootSplit[i] && firstWrong == std::string::npos) firstWrong = i;
#endif
  cur = root_ == "/" ? "" : root_;

  for (size_t i = rootParts; i < asked.size(); ++i) {
    const std::string& part = asked[i];
    if (part == ".") continue;
    if (part == "..") { cur += "/.."; continue; }
    std::string real;
    Match m = find(cur.empty() ? "/" : cur, part, real);
    if (m == None) return out;
    if (m == Same) { cur += "/" + part; continue; }
    if (firstWrong == std::string::npos) firstWrong = i;
    cur += "/" + real;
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
