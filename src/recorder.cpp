#include "recorder.hpp"

#include <algorithm>
#include <utility>

// How many later requests of the same process may still explain a miss.
static constexpr std::uint64_t kSearchWindow = 200;
static constexpr std::uint64_t kFallbackWindow = 4;

// A probe looks for the file it just made. Another process may have made it, so this counts the requests of all.
static constexpr std::uint64_t kProbeWindow = 20;

#ifdef _WIN32
static constexpr bool kOpensAnyCase = true;
#else
static constexpr bool kOpensAnyCase = false;
#endif

static const char* const kLoaded = "Windows loads a library under the name in the program, Linux never loads a .dll";

static bool endsWith(const std::string& s, const std::string& tail) {
  return s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0 &&
         s[s.size() - tail.size() - 1] == '/';
}

// Foo.js for Foo
static bool extended(const std::string& path, const std::string& asked) {
  return path.size() > asked.size() + 1 && path.compare(0, asked.size(), asked) == 0 && path[asked.size()] == '.' &&
         path.find('/', asked.size()) == std::string::npos;
}

bool globMatch(const std::string& p, const std::string& t) {
  // One letter may take several bytes. A name that is no UTF-8 goes byte by byte.
  auto next = [&](size_t at) {
    size_t n = 1;
    if ((unsigned char)t[at] >= 0xc0)
      while (n < 4 && at + n < t.size() && ((unsigned char)t[at + n] & 0xc0) == 0x80) ++n;
    return at + n;
  };
  size_t i = 0, j = 0, star = std::string::npos, mark = 0;
  while (j < t.size()) {
    if (i < p.size() && p[i] == '*') { star = i++; mark = j; }
    else if (i < p.size() && p[i] == '?') { ++i; j = next(j); }
    else if (i < p.size() && p[i] == t[j]) { ++i; ++j; }
    else if (star != std::string::npos) { i = star + 1; j = mark = next(mark); }
    else return false;
  }
  while (i < p.size() && p[i] == '*') ++i;
  return i == p.size();
}

// Pictures, sounds, fonts, models and shaders
bool picture(const std::string& path) {
  static const std::set<std::string> kinds{"png", "jpg", "jpeg", "bmp",  "gif", "tga",  "dds", "webp", "svg",  "ico",  "psd",  "qoi",  "ktx",
                                           "hdr", "ogg", "wav",  "mp3",  "flac", "opus", "mid", "xm",    "s3m",  "ttf",  "otf",
                                           "fnt", "mtl",  "glb",  "gltf", "fbx",  "dae", "iqm",  "blend", "vert", "frag", "glsl", "hlsl",
                                           "tmx", "ldtk", "atlas"};
  return kinds.count(foldCase(path.substr(path.rfind('.') + 1))) > 0;
}

// These tools exist only on Windows, and so do the files they pass to each other.
static bool microsoftBuildTool(const std::string& program) {
  static const std::set<std::string> tools{"cl.exe", "link.exe", "lib.exe", "mspdbsrv.exe", "msbuild.exe",
                                           "mt.exe", "rc.exe", "cvtres.exe", "tracker.exe", "xamlcompiler.exe"};
  return tools.count(foldCase(program)) > 0;
}
static bool microsoftBuildFile(const std::string& program, const std::string& path) {
  static const std::set<std::string> kinds{"pdb", "exp", "ilk", "idb", "iobj", "ipdb", "lib", "obj", "pch", "res", "tlog", "manifest",
                                           "dll", "winmd", "xbf"};
  return microsoftBuildTool(program) && kinds.count(foldCase(path.substr(path.rfind('.') + 1)));
}

// Windows looks for the command "npm" as npm.CMD, whatever the file is called.
static bool commandEnding(const std::string& asked, const std::string& real) {
  static const std::set<std::string> endings{".com", ".exe", ".bat", ".cmd"};
  if (asked.size() < 5 || asked.size() != real.size()) return false;
  size_t dot = asked.size() - 4;
  return endings.count(foldCase(asked.substr(dot))) && asked.compare(0, dot, real, 0, dot) == 0;
}

// "CONFTEST.CIF" for "conftest.cif". Nobody writes every letter the other way by mistake. Gives the number of letters, 0 when one
// of them is right.
static size_t lettersTurned(const std::string& asked, const std::string& real) {
  size_t letters = 0;
  if (asked.size() != real.size()) return 0;
  for (size_t i = 0; i < asked.size(); ++i) {
    bool letter = (asked[i] | 32) >= 'a' && (asked[i] | 32) <= 'z';
    if (letter && asked[i] == real[i]) return 0;
    letters += letter;
  }
  return letters;
}
static bool everyLetterTurned(const std::string& asked, const std::string& real, size_t atLeast = 3) {
  size_t cut = asked.rfind('/') + 1;
  return asked.compare(0, cut, real, 0, cut) == 0 && real.size() > cut && lettersTurned(asked.substr(cut), real.substr(cut)) >= atLeast;
}
static bool turnedStem(const std::string& asked, const std::string& real) {
  size_t cut = asked.rfind('/') + 1, dot = asked.find('.', cut + 1);
  return everyLetterTurned(asked, real, 1) && lettersTurned(asked.substr(cut, dot - cut), real.substr(cut, dot - cut));
}
// How programs find out whether the disk ignores case: "CoNfIg" for "config" as git does, or "hERO.PNG" for "Hero.png". A game may
// well ask for "HERO.PNG" by mistake, so that one wants large and small letters in the name itself.
static bool oddLetters(const std::string& asked, const std::string& real) {
  size_t cut = asked.rfind('/') + 1;
  if (asked.compare(0, cut, real, 0, cut) != 0 || real.size() <= cut) return false;
  auto stem = [&](const std::string& path) {
    size_t dot = path.rfind('.');
    return path.substr(cut, dot != std::string::npos && dot > cut ? dot - cut : std::string::npos);
  };
  auto letter = [](char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; };
  auto everySecond = [&](const std::string& name) {
    for (size_t i = 0; i < name.size(); ++i)
      if (!letter(name[i]) || (i && (name[i] & 32) == (name[i - 1] & 32))) return false;
    return name.size() >= 5;
  };
  std::string name = stem(real);
  if (everySecond(stem(asked)) && !everySecond(name)) return true;
  return name.size() >= 3 && foldCase(name) != name && std::any_of(name.begin(), name.end(), [](char c) { return c >= 'a' && c <= 'z'; }) &&
         everyLetterTurned(asked, real);
}

// NuGet asks for "/home/me/myapp" while it stands in "/home/me/MyApp", so every "dotnet build" does.
static bool smallLetters(const std::string& asked, const std::string& folder) { return asked != folder && asked == foldCase(folder); }

static bool nugetSettings(const std::string& asked, const std::string& real) {
  static const std::set<std::string> names{"nuget.config", "NuGet.config", "NuGet.Config"};
  size_t cut = asked.rfind('/') + 1;   // 0 when there is no folder
  return asked.size() == real.size() && asked.compare(0, cut, real, 0, cut) == 0 &&
         names.count(asked.substr(cut)) && names.count(real.substr(cut));
}

// Only the last name differs, not a folder on the way.
static bool sameFolder(const std::string& asked, const std::string& real) {
  size_t cut = asked.rfind('/') + 1;
  return asked.size() == real.size() && asked.compare(0, cut, real, 0, cut) == 0;
}
static std::string plainName(const std::string& program) {
  std::string name = foldCase(program);
  return name.size() > 4 && name.ends_with(".exe") ? name.substr(0, name.size() - 4) : name;
}

// rake looks for "rakefile" and then for "Rakefile", and takes either. Each row has the names in the order in which its program tries
// them. Whoever asks for a later one while an earlier one is there did not come from that search.
static bool buildScript(const std::string& program, const std::string& asked, const std::string& real) {
  static const std::vector<std::vector<std::string>> rows{
      {"rakefile", "Rakefile"},  {"SConstruct", "Sconstruct", "sconstruct"}, {"gulpfile", "Gulpfile"},     {"Gruntfile", "gruntfile"},
      {"jakefile", "Jakefile"},  {"Taskfile", "taskfile"},                   {"Doxyfile", "doxyfile"},     {"Snakefile", "snakefile"},
      {"capfile", "Capfile"},    {"Dockerfile", "dockerfile"},               {"makefile", "Makefile"}};
  size_t cut = asked.rfind('/') + 1, dot = std::min(asked.find('.', cut), asked.size());
  if (!sameFolder(asked, real) || asked.compare(dot, std::string::npos, real, dot) != 0) return false;
  std::string first = asked.substr(cut, dot - cut), later = real.substr(cut, dot - cut);
  if (first == "makefile" && plainName(program) != "bmake") return false;   // GNU make reads the folder, so there it is a mistake
  return std::any_of(rows.begin(), rows.end(), [&](auto& row) {
    auto at = std::find(row.begin(), row.end(), first);
    return at != row.end() && std::find(at, row.end(), later) != row.end();
  });
}

// "make test" looks for a file "test", which nobody expects, and there is a folder "Test". A file that make needs has an ending.
static bool makeTarget(const std::string& program, const std::string& asked, const std::string& real) {
  static const std::set<std::string> makes{"make", "gmake", "mingw32-make", "bmake", "ninja"};
  return makes.count(plainName(program)) && sameFolder(asked, real) && asked.find('.', asked.rfind('/') + 1) == std::string::npos;
}

// debhelper looks for "configure" to guess the build system, and OpenSSL has a "Configure". It leaves out what is misspelled in "debian".
static bool guessesBuild(const std::string& program, const std::string& asked, const std::string& real) {
  return (program == "dh" || program.starts_with("dh_")) && sameFolder(asked, real) &&
         !("/" + asked.substr(0, asked.rfind('/'))).ends_with("/debian");
}

// "git log HEAD" looks whether there is a file "HEAD", because the word could mean either. That comes before Git reads its index.
// Afterwards it looks for the files in there.
bool Recorder::branchName(const Process& p, const std::string& program, const std::string& asked, const std::string& real) {
  auto inGit = [](const std::string& path) { return ("/" + path).find("/.git/") != std::string::npos; };
  return plainName(program) == "git" && sameFolder(asked, real) && asked.find('.', asked.rfind('/') + 1) == std::string::npos && !inGit(asked) &&
         std::none_of(p.used.begin(), p.used.end(), [&](auto& u) { return u.ends_with("/index") && inGit(u); });
}

// cargo and setuptools look for a README to pack, and do without one. automake insists on its own.
static bool readme(const std::string& program, const std::string& asked, const std::string& real) {
  static const std::set<std::string> names{"README", "README.md", "README.rst", "README.txt"};
  return sameFolder(asked, real) && names.count(asked.substr(asked.rfind('/') + 1)) && !plainName(program).starts_with("automake");
}

// TeX Live looks through the folder for other letter cases by itself, but not for the folder.
static bool texFinds(const std::string& program, const std::string& asked, const std::string& real) {
  static const std::set<std::string> programs{"tex",    "latex",   "pdftex", "pdflatex", "xetex",
                                              "xelatex", "luatex", "luahbtex", "lualatex", "bibtex"};
  return programs.count(plainName(program)) && sameFolder(asked, real);
}

// A path where even the way to the project is in one case. A wrong name in the project cannot cause that, but a program that changes its
// own paths can, and so can the user who typed "d:\\game\\main.py".
bool Recorder::rewritesPaths(const Request& r, const Spelling& s) const {
  std::string way = s.changedRoot.empty() && s.rewritten ? r.path.substr(0, disk_.root().size()) : s.changedRoot;
  if (way.empty()) return false;
  if (microsoftBuildTool(r.program)) return true;
  bool python = foldCase(r.program).starts_with("python");
  if (python) {   // it opens its modules like that, whoever typed the path
    std::string path = foldCase(r.path);
    if (path.ends_with(".py") || path.ends_with("/lib") || path.find("/site-packages") != std::string::npos) return true;
  }
  // A whole path that somebody handed over in one case says nothing about the program either.
  return (!r.own || python) && !(r.given && r.given(way) && !(s.rewritten && r.given(r.path)));
}

void Recorder::Process::use(const std::string& path) {
  if (used.insert(path).second) useFolder(path);
}
void Recorder::Process::useFolder(std::string path) {
  for (size_t cut; (cut = path.rfind('/')) != std::string::npos && cut > 0;) {
    path.resize(cut);
    if (!folders.insert(path).second) return;   // and those above it
  }
}

Recorder::Recorder(Disk& disk, std::vector<std::string> ignore, bool strict)
    : disk_(disk), ignore_(std::move(ignore)), strict_(strict) {}

void Recorder::explain(Process& p, const std::string& path) {
  for (auto it = p.recent.begin(); it != p.recent.end();) {
    std::uint64_t age = p.requests - it->at;
    std::string why;
    if (extended(path, it->asked))
      why = "found with an extension added";
    else if (path != it->asked && endsWith(path, it->tail))
      why = "found in another folder";
    else if (!it->got && age <= kFallbackWindow && path == it->real)
      why = "the program then used the real name";
    if (why.empty()) { ++it; continue; }
    ++it->entry->explained;
    it->entry->why = why;
    it = p.recent.erase(it);
  }
}

// Is this the old name of something that the program itself gave other letters? "git mv Dir dir" checks afterwards that all of it
// is gone, and opens the old folder to see whether anything is left. Opening an old file is a mistake.
bool Recorder::changedItself(const Process& p, const std::string& asked, const std::string& real, bool checkOnly) {
  if (p.recased.empty()) return false;
  std::error_code ec;
  if (!checkOnly) return p.recased.count(asked) && std::filesystem::is_directory(forSystem(real), ec);
  for (size_t cut = asked.size(); cut != std::string::npos && cut; cut = asked.rfind('/', cut - 1))
    if (p.recased.count(asked.substr(0, cut))) return true;
  return false;
}

// "git checkout" looks whether "file.txt" is free, takes "File.txt" away and makes the new one. When the old one stays, the new one
// is reported as a second file. With checkout.workers it leaves the making to a Git that it starts.
void Recorder::wasFree(int process, const std::string& made) {
  const Process& p = processes_[process];
  auto parent = p.keepsNames ? processes_.find(p.parent) : processes_.end();
  bool both = parent != processes_.end() && parent->second.keepsNames;
  for (auto it = entries_.lower_bound(made); it != entries_.end() && it->first.starts_with(made); ++it) {
    if (it->first.size() != made.size() && it->first[made.size()] != '/') continue;
    for (int id : {process, both ? p.parent : process})
      if (it->second.processes.count(id)) it->second.makers.insert(id);
  }
}

// "git restore" makes "dir" while "Dir" is still there, and "hg mv" copies a file before it deletes the old one. One name is left in
// the end. Only for programs that know what they do with names: on Windows any other would delete the file it just wrote.
void Recorder::tookAway(int process, Process& p) {
  std::string path = std::move(p.removing);
  p.removing.clear();
  std::error_code ec;
  if (path.empty() || std::filesystem::exists(std::filesystem::symlink_status(forSystem(path), ec))) return;
  std::string real = disk_.shorten(path);
  for (auto [it, end] = twins_.equal_range(real); it != end; ++it)
    if (it->second->twins.erase(process)) it->second->makers.insert(process);
  p.recased.insert(real);   // "hg backout" asks once more for what it deleted
}

// With --keep-going a program gets the real file for a wrong name. These keep the names themselves. "git checkout" would stop, because
// it believes that the new "file.txt" is there already, and "git add" would write down a name that no file has.
static bool keepsNames(const std::string& program) {
  static const std::set<std::string> programs{"git", "hg", "svn"};
  return programs.count(plainName(program)) > 0;
}

std::string Recorder::add(Request r) {
  Process& p = processes_[r.process];
  p.parent = r.parent;
  p.keepsNames = keepsNames(r.program);
  if (!p.removing.empty()) tookAway(r.process, p);
  std::string real = judge(r);
  return p.keepsNames ? "" : real;
}
std::string Recorder::judge(Request& r) {
  ++requests_;
  waits_ = false;
  Process& p = processes_[r.process];
  ++p.requests;
  while (!p.recent.empty() && p.requests - p.recent.front().at > kSearchWindow) p.recent.pop_front();

  bool covered = disk_.covers(r.path);
  if (covered) ++inRoot_;
  Spelling s;
#ifdef _WIN32
  // Windows finds the file either way, so the listing has the last word.
  if (covered) s = disk_.look(r.path, r.creates, r.follows);
  // Windows also finds what a link names in other letters. Linux does not.
  Spelling next = s;
  for (int links = 0; next.kind == Spelling::Exact && !next.behindLink.empty() && links < 40; ++links) {
    std::string to = disk_.throughRoot(next.behindLink);
    if (!disk_.covers(to)) break;
    next = disk_.look(to, r.creates, r.follows);
    if (next.kind != Spelling::CaseOnly) continue;
    r.link = r.path;
    r.path = to;
    s = next;
  }
  bool good = s.kind == Spelling::Exact;
#else
  // On a case-sensitive disk a path that was found is spelled right.
  if (covered && !r.found) s = disk_.look(r.path, r.creates);
  bool good = r.found;
#endif

  right_ = good;
  missing_ = covered && !good && s.kind == Spelling::Missing;
  while (!made_.empty() && requests_ - made_.front().second > kProbeWindow) made_.pop_front();
  if (covered && r.creates && s.kind != Spelling::CaseOnly) {
    made_.push_back({disk_.shorten(r.path), requests_});
    if (!good) new_.insert(made_.back().first);
    if (!good || p.keepsNames) wasFree(r.process, made_.back().first);   // another process of theirs may have been faster
  }

  if (good) {
    if (r.starts) {
      if (covered) started_.insert(disk_.shorten(r.path));
      return "";
    }
    if (covered) {
      p.last = disk_.shorten(r.path);
      p.lastAt = p.requests;
      p.use(p.last);
      if (r.removes && p.keepsNames) p.removing = toUtf8(toNative(r.path).lexically_normal());
    }
    if (!p.recent.empty()) {
      std::string path = toUtf8(toNative(r.path).lexically_normal());
      explain(p, path);
      // A program that reads another file of the project has given up looking. A game goes on like that without its picture.
      // Others may only remember where they found the name before, as Node does with "package.json".
      std::error_code ec;
      if (covered && r.mainThread && !r.checkOnly && !r.creates && std::filesystem::is_regular_file(forSystem(r.path), ec))
        std::erase_if(p.recent, [](const Miss& m) { return m.lone; });
    }
    return "";
  }
  bool second = false;
  if (covered && r.creates) {
    size_t end = r.path.find_last_not_of('/') + 1, cut = r.path.rfind('/', end ? end - 1 : 0);
    if (cut != std::string::npos && cut > 0) {
      Spelling folder = disk_.look(r.path.substr(0, cut));
      if (s.kind == Spelling::CaseOnly) {
        second = folder.kind == Spelling::Exact;
      } else {   // the file is new, but its folder may be misspelled
        if (folder.kind == Spelling::Exact) p.useFolder(disk_.shorten(r.path));
        s = folder;
        s.real += r.path.substr(cut, end - cut);
        s.tail += r.path.substr(cut, end - cut);
      }
    }
  }
  if (s.kind != Spelling::CaseOnly) return "";
  // Changing only the case of a name leaves one file.
  if (second && !r.from.empty() && toUtf8(toNative(r.from).lexically_normal()) == toUtf8(toNative(s.real).lexically_normal())) {
    p.recased.insert(disk_.shorten(s.real));
    wasFree(r.process, disk_.shorten(r.path));
    return "";
  }

  std::string asked = disk_.shorten(r.path);
  for (auto& g : ignore_)
    if (globMatch(g, asked)) { ++ignored_; return ""; }

  Entry& e = entries_[asked];
  if (!e.f.times) {
    e.f.asked = asked;
    e.f.real = disk_.shorten(s.real);
    e.f.call = r.call;
    e.f.program = r.program;
    if (!r.link.empty()) e.f.link = disk_.shorten(r.link);
  }
  if (e.onlyChecks && !r.checkOnly) {   // an open says more than a check
    e.onlyChecks = false;
    e.f.call = r.call;
    e.f.program = r.program;
  }
  ++e.f.times;
  e.checks += r.checkOnly;
  // "hg qpush" makes "dir/sub" while there is only "Dir", sees that it cannot, makes "dir" and tries again.
  e.opens += !r.checkOnly && !second && !(r.creates && p.keepsNames);
  e.processes.insert(r.process);
  std::string harmless;
  bool probe = false;   // it asks how the disk treats letters, so with --keep-going it still has to hear the truth
  if (rewritesPaths(r, s)) harmless = "the program rewrites whole paths in one case";
  else if (microsoftBuildFile(r.program, r.path)) harmless = "a file Microsoft's build tools make for themselves";
  else if (kOpensAnyCase && commandEnding(asked, e.f.real)) harmless = "only the ending of a Windows command differs";
  else if (!second && nugetSettings(asked, e.f.real)) harmless = "NuGet accepts this spelling on Linux too";
  else if (!second && buildScript(r.program, asked, e.f.real)) {
    probe = true;
    harmless = "build tools try both spellings of this name";
  } else if (r.checkOnly && makeTarget(r.program, asked, e.f.real)) {
    probe = true;
    harmless = "make looks whether its target is a file, and it need not be one";
  } else if (r.checkOnly && guessesBuild(r.program, asked, e.f.real)) {
    probe = true;
    harmless = "debhelper only guesses the build system from this";
  } else if (r.checkOnly && branchName(p, r.program, asked, e.f.real)) {
    harmless = "Git looks whether a branch or commit has the name of a file";
  } else if (r.checkOnly && readme(r.program, asked, e.f.real)) {
    probe = true;
    harmless = "a check for a README, and nothing breaks without one";
  } else if (!second && texFinds(r.program, asked, e.f.real)) {
    probe = true;
    harmless = "TeX Live finds this file on Linux too";
  } else if (r.checkOnly && everyLetterTurned(asked, e.f.real) &&
           std::any_of(made_.begin(), made_.end(), [&](auto& m) { return m.first == e.f.real; })) {
    probe = true;
    harmless = "the run made this file just before, to see how the disk treats letters";
  } else if (std::string way = r.path.substr(0, disk_.root().size());
           r.checkOnly && (oddLetters(asked, e.f.real) || (r.path.size() == way.size() && keepsNames(r.program) && everyLetterTurned(way, disk_.root(), 1)) ||
                           ((everyLetterTurned(way, disk_.root()) || lettersTurned(way, disk_.root()) >= 3) &&
                            !(r.given && r.given(way))))) {
    probe = true;
    harmless = "a check with odd letters, to see how the disk treats them";
  } else if (r.checkOnly && r.standsIn && smallLetters(r.path, r.standsIn())) {
    probe = true;
    harmless = "a check for the current folder in small letters, to see how the disk treats them";
  } else if (!second && changedItself(p, asked, s.real, r.checkOnly)) {
    probe = true;
    harmless = "the program itself changed the letters of this name";
  } else if (r.loads && !isAssembly(forSystem(s.real))) { harmless = kLoaded; ++e.loads; }
  if (!harmless.empty()) {
    ++e.explained;
    e.why = harmless;
    return probe ? "" : s.real;
  }
  if (second) {   // both files are there now, so nothing later explains it
    e.f.second = true;
    if (e.twins.insert(r.process).second) twins_.emplace(e.f.real, &e);
    return "";
  }
  std::error_code ec;
  // Windows has given it the file, so it has no reason to look on, and the same name in another folder is another file. A folder does not
  // open as a file.
  if (kOpensAnyCase && !r.checkOnly && std::filesystem::is_regular_file(forSystem(s.real), ec)) return s.real;
  p.recent.push_back({&e, toUtf8(toNative(r.path).lexically_normal()),
                      toUtf8(toNative(s.real).lexically_normal()), s.tail, p.requests, kOpensAnyCase && !r.checkOnly, r.mainThread && picture(asked)});
  if (r.checkOnly) {
    // Mercurial asks for ".HG" after ".hg".
    if (everyLetterTurned(asked, e.f.real, 1) && (p.used.count(e.f.real) || p.folders.count(e.f.real))) return "";
    // "git mv File.txt file.txt" looks at the one, wants to hear that there is no other, and renames it. Whoever asks again gets
    // the same answer.
    if (p.told.try_emplace(asked, p.last == e.f.real && p.requests == p.lastAt + 1).first->second) return "";
  }
  waits_ = true;
  return s.real;
}

std::vector<Finding> Recorder::findings() {
  for (auto& [id, p] : processes_)
    if (!p.removing.empty()) tookAway(id, p);
  std::vector<Finding> out;
  for (auto& [asked, e] : entries_) {
    Finding f = e.f;
    if (f.second) {
      if (e.twins.empty() && !e.opens && e.makers == e.processes) f.note = "the program made it and then took the old one away";
    } else if (e.explained == f.times) {
      f.note = e.why;
    } else if (e.loads && e.loads + e.checks == f.times) {
      f.note = kLoaded;
    } else if (!e.onlyChecks && !e.opens && e.makers == e.processes) {
      f.note = "the program made the folder first, and then this";
    } else if (e.onlyChecks) {
      auto everyone = [&](auto knows) {
        return std::all_of(e.processes.begin(), e.processes.end(), [&](int id) {
          auto it = processes_.find(id);
          return it != processes_.end() && knows(it->second);
        });
      };
      // Mercurial asks for ".HG" after ".hg". A name with only some letters changed is a mistake, even when the program reads the whole
      // folder and so knows the right one as well. In "1.PNG" the ending alone says nothing.
      if (turnedStem(f.asked, f.real) && everyone([&](auto& p) { return p.used.count(f.real) > 0; }))
        f.note = "only checked, with every letter turned, and the program uses the real name too";
      else if (e.makers == e.processes)
        f.note = "only checked, and the program then made it";
      // webpack looks for hundreds of modules at once, so its next try can be thousands of requests away.
      else if (everyone([&](auto& p) { return std::any_of(p.used.begin(), p.used.end(), [&](auto& u) { return extended(u, f.asked); }); }))
        f.note = "only checked, and the program found it with an extension added";
      else if (everyLetterTurned(f.asked, f.real) && everyone([&](auto& p) { return p.folders.count(f.real) > 0; }))
        f.note = "only checked, with every letter turned, and the program uses the folder's real name";
    }
    if (strict_) f.doubt = std::exchange(f.note, "");
    if (!f.note.empty()) f.second = false;
    out.push_back(std::move(f));
  }
  std::stable_partition(out.begin(), out.end(), [](const Finding& f) { return f.note.empty(); });
  return out;
}
