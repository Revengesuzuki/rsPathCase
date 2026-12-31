#include "rename.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <vector>

#include "disk.hpp"
#include "git_rules.hpp"
#include "read.hpp"

namespace fs = std::filesystem;

static std::string folderOf(const std::string& path) { return path.substr(0, path.rfind('/') + 1); }
static std::string lastPart(const std::string& path) { return path.substr(path.rfind('/') + 1); }

// What the folder of the file says against another name for it.
static std::string neighbours(const std::string& root, const std::string& path) {
  const std::string name = lastPart(path);
  std::error_code ec;
  for (fs::directory_iterator it(forSystem(root + "/" + folderOf(path)), ec), end; !ec && it != end; it.increment(ec)) {
    const std::string other = toUtf8(it->path().filename());
    if (other == name) continue;
    if (foldCase(other) == foldCase(name)) return "because " + other + " lies next to it";
    // "Hero.png.import" of Godot and "Hero.png.meta" of Unity
    if (other.starts_with(name + ".")) return "because " + other + " belongs to the old name";
  }
  return ec ? "because its folder could not be read" : "";
}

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

std::string renamePatch(Report& report, const Disk& disk, const Recorder& recorder) {
  const std::string root = disk.root();
  std::map<std::string, std::set<std::string>> asked;   // by the name on the disk
  for (auto& f : report.findings)
    if (f.note.empty()) asked[f.real].insert(f.asked);

  std::set<std::string> files;   // that nothing speaks against so far
  for (auto& f : report.findings) {
    if (!f.note.empty()) continue;
    std::error_code ec;
    const auto status = fs::symlink_status(forSystem(root + "/" + f.real), ec);
    if (f.second || recorder.madeNew(f.real)) f.stays = "because the run makes this file itself";
    else if (f.real.empty() || f.real[0] == '/' || f.real.starts_with("../") || (f.real.size() > 1 && f.real[1] == ':')) f.stays = "because it does not lie in the project";
    else if (!f.link.empty()) f.stays = "because the way there goes through a link";
    else if (!f.doubt.empty()) f.stays = "because without --strict this is a note: " + f.doubt;
    else if (folderOf(f.asked) != folderOf(f.real)) f.stays = "because the name of a folder differs, and only files get new names";
    else if (fs::is_directory(status)) f.stays = "because it is a folder, and only files get new names";
    else if (!fs::is_regular_file(status)) f.stays = "because it is no ordinary file";
    else if (lastPart(f.real).find('.', 1) == std::string::npos) f.stays = "because it has no ending, and such files are often looked for under a fixed name";
    else if (programCode(f.real)) f.stays = "because it is program code, which others may name in ways that we do not see";
    else if (fs::file_size(forSystem(root + "/" + f.real), ec) > (512u << 20)) f.stays = "because it is over 512 MB";
    else if (asked[f.real].size() > 1) f.stays = "because the run asked for it under more than one wrong name";
    else if (recorder.uses(f.real)) f.stays = "because the run also used the name on the disk";
    else f.stays = elsewhere(root, f.real);
    if (f.stays.empty()) f.stays = neighbours(root, f.real);
    if (f.stays.empty()) files.insert(f.real);
  }
  if (files.empty()) return "";

  std::map<std::string, std::string> wanted;
  for (auto& file : files) wanted[file] = *asked[file].begin();
  const NamedFiles named = namedInTexts(root, wanted);
  if (named.large) report.gitNotes.push_back(std::to_string(named.large) + (named.large == 1 ? " text file" : " text files") + " over 8 MB may name one of these files, and nobody looked");
  for (size_t i = 0; i < named.failed.size() && i < 3; ++i) report.gitNotes.push_back("could not read " + named.failed[i] + ", which may name one of these files");
  GitRules git(root);
  std::string patch;
  std::map<GitRules::Ends, std::uint64_t> newEnds;
  for (auto& f : report.findings) {
    if (!f.note.empty() || !files.count(f.real)) continue;
    if (auto place = named.places.find(f.real); place != named.places.end()) {
      f.stays = "because " + place->second.file + ":" + std::to_string(place->second.line) + " may need the name on the disk";
      continue;
    }
    std::ifstream in(forSystem(root + "/" + f.real), std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(in), {});
    const char* why = git.refuses(f.real, bytes, true);
    if (!why) why = git.refuses(f.asked, bytes, true);
    if (why) { f.stays = std::string("because of ") + why; continue; }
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
