#include "rename.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "disk.hpp"
#include "git_rules.hpp"
#include "read.hpp"

namespace fs = std::filesystem;

static std::string folderOf(const std::string& path) { return path.substr(0, path.rfind('/') + 1); }
static std::string lastPart(const std::string& path) { return path.substr(path.rfind('/') + 1); }

// What the folder of a file says against another name for it. Every folder is read once.
class Neighbours {
 public:
  explicit Neighbours(const std::string& root) : root_(root) {}
  std::string against(const std::string& path) {
    const std::string name = lastPart(path);
    auto [it, fresh] = folders_.try_emplace(folderOf(path));
    Folder& f = it->second;
    if (fresh) {
      std::error_code ec;
      for (fs::directory_iterator d(forSystem(root_ + "/" + it->first), ec), end; !ec && d != end; d.increment(ec)) {
        const std::string other = toUtf8(d->path().filename());
        f.names.insert(other);
        f.folded.insert({foldCase(other), other});
      }
      f.failed = (bool)ec;
    }
    for (auto [at, end] = f.folded.equal_range(foldCase(name)); at != end; ++at)
      if (at->second != name) return "because " + at->second + " lies next to it";
    // "Hero.png.import" of Godot and "Hero.png.meta" of Unity
    if (auto at = f.names.lower_bound(name + "."); at != f.names.end() && at->starts_with(name + ".")) return "because " + *at + " belongs to the old name";
    return f.failed ? "because its folder could not be read" : "";
  }

 private:
  struct Folder { std::set<std::string> names; std::multimap<std::string, std::string> folded; bool failed = false; };
  std::string root_;
  std::unordered_map<std::string, Folder> folders_;
};

// A folder on the way that is no part of this project.
static std::string elsewhere(const std::string& root, const std::string& path) {
  std::error_code ec;
  for (size_t from = 0, to; (to = path.find('/', from)) != std::string::npos; from = to + 1) {
    const std::string part = path.substr(from, to - from);
    if (skippedFolder(part)) return "because it lies in " + part + ", which another program looks after";
    if (fs::exists(fs::symlink_status(forSystem(root + "/" + path.substr(0, to) + "/.git"), ec))) return "because it lies in a repository of its own";
  }
  return "";
}

// Compilers and interpreters look for these by "import Hero" and "#include <hero.h>", and no list of names shows that.
static bool programCode(const std::string& path) {
  static const std::set<std::string> endings{
      "py", "pyw", "pyi", "pyx", "rb", "lua", "js", "jsx", "mjs", "cjs", "ts", "tsx", "mts", "cts", "c", "h", "cc", "cpp", "cxx", "hh", "hpp", "hxx", "inl", "ipp", "m", "mm", "cs", "java",
      "kt", "kts", "groovy", "scala", "go", "rs", "swift", "dart", "php", "pl", "pm", "sh", "bash", "ps1", "bat", "cmd", "gd", "hx", "hs", "ml", "zig", "d", "nim", "r", "jl", "vb", "fs",
      "pas", "asm", "s", "f", "f90", "cmake", "mk", "gradle", "tcl", "ex", "exs", "erl", "clj", "el", "vue", "svelte", "css", "scss", "sass", "less", "sty", "cls", "tex", "nut", "as", "proto"};
  return endings.count(foldCase(path.substr(path.rfind('.') + 1))) > 0;
}

// Where a path below the root is when all links to folders are followed. One file can be reached in several ways.
class Ways {
 public:
  explicit Ways(const std::string& root) : root_(root), top_(real(root)) {}
  std::string to(const std::string& path) {
    const std::string folder = folderOf(path);
    auto [it, fresh] = folders_.try_emplace(folder);
    if (fresh) it->second = folder.empty() ? top_ : real(root_ + "/" + folder.substr(0, folder.size() - 1));
    return it->second + "/" + lastPart(path);
  }
  bool direct(const std::string& path) { return same(to(path)) == same(top_ + "/" + path); }

 private:
  static std::string real(const std::string& folder) {
    std::error_code ec;
#ifdef _WIN32
    const fs::path p = finalPath(forSystem(folder));
#else
    const fs::path p = fs::canonical(folder, ec);
#endif
    std::string s = ec || p.empty() ? folder : toUtf8(p);
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
  }
  static std::string same(const std::string& path) {
#ifdef _WIN32
    return foldCase(path);
#else
    return path;
#endif
  }
  std::string root_, top_;
  std::unordered_map<std::string, std::string> folders_;
};

std::string renamePatch(Report& report, const Disk& disk, const Recorder& recorder) {
  const std::string root = disk.root();
  Ways ways(root);
  Neighbours near(root);
  std::map<std::string, std::set<std::string>> asked;   // by the place of the file
  for (auto& f : report.findings)
    if (f.note.empty()) asked[ways.to(f.real)].insert(folderOf(f.asked) == folderOf(f.real) ? lastPart(f.asked) : f.asked);
  std::unordered_set<std::string> used, made;
  if (!asked.empty()) {
    for (auto& path : recorder.used()) used.insert(ways.to(path));
    for (auto& path : recorder.made()) made.insert(ways.to(path));
  }

  std::map<std::string, std::string> wanted;   // the files that nothing speaks against so far, with their new names
  for (auto& f : report.findings) {
    if (!f.note.empty()) continue;
    std::error_code ec;
    const auto status = fs::symlink_status(forSystem(root + "/" + f.real), ec);
    if (f.second || made.count(ways.to(f.real))) f.stays = "because the run makes this file itself";
    else if (f.real.empty() || f.real[0] == '/' || f.real.starts_with("../") || (f.real.size() > 1 && f.real[1] == ':')) f.stays = "because it does not lie in the project";
    else if (!f.link.empty() || !ways.direct(f.real)) f.stays = "because the way there goes through a link";
    else if (!f.doubt.empty()) f.stays = "because without --strict this is a note: " + f.doubt;
    else if (folderOf(f.asked) != folderOf(f.real)) f.stays = "because the name of a folder differs, and only files get new names";
    else if (fs::is_directory(status)) f.stays = "because it is a folder, and only files get new names";
    else if (!fs::is_regular_file(status)) f.stays = "because it is no ordinary file";
    else if (lastPart(f.real).find('.', 1) == std::string::npos) f.stays = "because it has no ending, and such files are often looked for under a fixed name";
    else if (programCode(f.real)) f.stays = "because it is program code, which others may name in ways that we do not see";
    else if (fs::file_size(forSystem(root + "/" + f.real), ec) > (512u << 20)) f.stays = "because it is over 512 MB";
    else if (asked[ways.to(f.real)].size() > 1) f.stays = "because the run asked for it under more than one wrong name";
    else if (used.count(ways.to(f.real))) f.stays = "because the run also used the name on the disk";
    else f.stays = elsewhere(root, f.real);
    if (f.stays.empty()) f.stays = near.against(f.real);
    if (f.stays.empty()) wanted[f.real] = f.asked;
  }
  if (wanted.empty()) return "";

  // What names a file may lie anywhere in the repository, also outside of a root that was given.
  GitRules git(root);
  const std::string top = git.repository() ? git.projectTop() : root, below = top == root ? "" : git.below();
  std::map<std::string, std::string> fromTop;
  for (auto& [real, name] : wanted) fromTop[below + real] = below + name;
  const NamedFiles named = namedInTexts(top, fromTop);
  auto fromRoot = [&](const std::string& path) {
    if (path.starts_with(below)) return path.substr(below.size());
    return toUtf8((toNative(top) / toNative(path)).lexically_relative(toNative(root)));
  };
  if (named.large) report.gitNotes.push_back(std::to_string(named.large) + (named.large == 1 ? " text file" : " text files") + " over 8 MB may name one of these files, and nobody looked");
  for (size_t i = 0; i < named.failed.size() && i < 3; ++i) report.gitNotes.push_back("could not read " + fromRoot(named.failed[i]) + ", which may name one of these files");
  std::string patch;
  std::map<GitRules::Ends, std::uint64_t> newEnds;
  for (auto& f : report.findings) {
    if (!f.note.empty() || !wanted.count(f.real)) continue;
    if (auto place = named.places.find(below + f.real); place != named.places.end()) {
      f.stays = "because " + fromRoot(place->second.file) + (place->second.line ? ":" + std::to_string(place->second.line) : "") + " may need the name on the disk";
      continue;
    }
    std::ifstream in(forSystem(root + "/" + f.real), std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(in), {});
    const char* why = git.refuses(f.real, bytes, true);
    if (!why) why = git.refuses(f.asked, bytes, true);
    if (why) { f.stays = std::string("because of ") + why; continue; }
    if ((why = git.refusesName(f.real, f.asked))) { f.stays = std::string("because ") + why; continue; }
    ++newEnds[git.endsOf(f.real, bytes, false, f.asked)];
    // Git takes the names in a patch with such a header from the top of the repository, wherever it is started.
    const std::string from = quotedPath("a/" + git.below() + f.real), to = quotedPath("b/" + git.below() + f.asked);
    patch += "diff --git " + from + " " + to + "\nsimilarity index 100%\nrename from " + quotedPath(git.below() + f.real) + "\nrename to " + quotedPath(git.below() + f.asked) + "\n";
    f.renamed = true;
    ++report.renamed;
  }
  if (!report.renamed) return "";
#ifdef _WIN32
  if (!git.repository()) report.gitNotes.push_back("on Windows git can only do this in a repository, and this folder is in none");
#else
  for (auto& [ends, n] : newEnds)
    if (ends != GitRules::Same) report.gitNotes.push_back(endsNote(ends == GitRules::Windows, n));
#endif
  return patch;
}
