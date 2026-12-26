#include <algorithm>
#include <filesystem>
#include <fstream>

#include "check.hpp"
#include "outside.hpp"
#include "report.hpp"

namespace fs = std::filesystem;

static fs::path gRoot;

static void touch(const std::string& rel) {
  fs::create_directories((gRoot / rel).parent_path());
  std::ofstream(gRoot / rel) << "x";
}
static std::string at(const std::string& rel) { return toUtf8(gRoot) + "/" + rel; }

static void globs() {
  CHECK(globMatch("*.png", "a/b.png"));
  CHECK(globMatch("a?c", "abc"));
  CHECK(!globMatch("a?c", "ac"));
  CHECK(globMatch("*", ""));
  CHECK(!globMatch("", "a"));
  CHECK(globMatch(".git/*", ".git/CoNfIg"));
  CHECK(!globMatch("*.PNG", "a.png"));
  // a letter outside A to Z takes two bytes or more, but it is one letter
  CHECK(globMatch("a/?.png", "a/\xc3\xa9.png") && globMatch("*?", "\xe2\x82\xac"));
  CHECK(!globMatch("??.png", "\xc3\xa9.png") && !globMatch("*??", "\xc3\xa9"));
}

static void otherWay() {
  Disk d(toUtf8(gRoot), "/way/link");
  CHECK(d.throughRoot("/way/link/Assets/Hero.png") == at("Assets/Hero.png"));
  CHECK(d.throughRoot("/way/x/../link//Assets/Hero.png") == at("Assets/Hero.png"));
  CHECK(d.throughRoot("/way/link2/Assets") == "/way/link2/Assets" && d.throughRoot("/way/link/../x") == at("../x"));
}

static void commandLines() {
  CHECK(names("java -Dx=/a/game", "/a/game") && names("sh -c 'cd /a/game;ls'", "/a/game") && names(std::string("x\0/a/game\0y", 11), "/a/game"));
  CHECK(!names("java /a/game2", "/a/game") && !names("java /a/game(2)/x", "/a/game") && !names("x /a/game+old", "/a/game"));
  CHECK(!names("x /a/game\xc3\xa9", "/a/game") && names("x /a/game2 /a/game", "/a/game"));
}

static void spelling() {
  Disk d(toUtf8(gRoot));
  CHECK(d.look(at("Assets/hero.png")).kind == Spelling::Exact);
  CHECK(d.look(at("Assets/none.png")).kind == Spelling::Missing);
  auto s = d.look(at("Assets/Hero.png"));
  CHECK(s.kind == Spelling::CaseOnly);
  CHECK(s.real == at("Assets/hero.png"));
  CHECK(s.tail == "Hero.png");
  s = d.look(at("assets/hero.png"));
  CHECK(s.kind == Spelling::CaseOnly && s.tail == "assets/hero.png");
  CHECK(d.look(at("./Assets//HERO.png")).kind == Spelling::CaseOnly);
  CHECK(d.look(at("Assets/../Assets/Hero.png")).kind == Spelling::CaseOnly);
  // a wrong folder and a missing file together are just a missing file
  CHECK(d.look(at("assets/none.png")).kind == Spelling::Missing);
  CHECK(d.shorten(at("Assets/../data/x")) == "data/x");
  CHECK(d.shorten(toUtf8(gRoot)) == ".");
  CHECK(d.covers(at("anything")));
  CHECK(!d.covers(toUtf8(gRoot) + "extra/x"));
  CHECK(!d.covers("/usr/lib/x"));
  // letters outside A to Z are compared as they are
  CHECK(d.look(at("Assets/\xc3\x89t\xc3\xa9.png")).kind == Spelling::Missing);
}

static void freshFiles() {
  Disk d(toUtf8(gRoot));
  CHECK(d.look(at("late/New.txt")).kind == Spelling::Missing);
  touch("late/new.txt");
  CHECK(d.look(at("late/New.txt")).kind == Spelling::CaseOnly);
  touch("late/other.txt");
  CHECK(d.look(at("late/Other.txt")).kind == Spelling::CaseOnly);
}

static void rewritten() {
  CHECK(wholePathRewritten("D:/A/MY/SRC/HERO.PNG", "D:/a/My"));
  CHECK(wholePathRewritten("d:/a/my/src/hero.png", "D:/a/My"));
  CHECK(!wholePathRewritten("D:/a/My/src/hero.png", "D:/a/My"));
  CHECK(!wholePathRewritten("d:/a/My/SRC/HERO.PNG", "D:/a/My"));
  // the folder was typed in small letters, the name in the code is mixed
  CHECK(!wholePathRewritten("d:/a/my/src/Hero.png", "D:/a/My"));

  CHECK(changedRoot("d:/a/my/lib", "D:/a/My") == "d:/a/my");
  CHECK(changedRoot("d:/a/my/lib", "D:/a/my") == "d:/a/my");   // only the drive letter tells
  CHECK(changedRoot("D:/A/MY/LIB", "D:/a/my") == "D:/A/MY");
  CHECK(changedRoot("D:/a/my/lib", "D:/a/my").empty());
  CHECK(changedRoot("d:/a/my/Lib", "D:/a/my").empty());
  CHECK(changedRoot("d:/a/my/lib", "d:/a/my").empty());
}

static Request ask(const std::string& rel, bool found, bool checkOnly = false, int process = 1) {
  Request r;
  r.process = process;
  r.program = "p";
  r.path = rel[0] == '/' ? rel : at(rel);
  r.call = checkOnly ? "stat" : "openat";
  r.checkOnly = checkOnly;
  r.found = found;
  return r;
}

static std::string noteAfter(std::vector<Request> rs, bool strict = false) {
  Disk d(toUtf8(gRoot));
  Recorder rec(d, {}, strict);
  for (auto& r : rs) rec.add(r);
  auto f = rec.findings();
  return f.size() == 1 ? f[0].note : std::to_string(f.size()) + " findings";
}

static void rules() {
  CHECK(noteAfter({ask("Assets/Hero.png", false)}).empty());
  CHECK(noteAfter({ask("Assets/none.png", false)}) == "0 findings");

  // gcc style search over folders
  auto elsewhere = noteAfter({ask("inc/Config.h", false), ask("inc2/Config.h", true)});
  CHECK(elsewhere == "found in another folder");
  // same file name, but the wrong part was the folder
  CHECK(noteAfter({ask("assets/hero.png", false), ask("other/hero.png", true)}).empty());
  // another process finding it does not help this one
  CHECK(noteAfter({ask("inc/Config.h", false), ask("inc2/Config.h", true, false, 2)}).empty());

  // node style extensions
  CHECK(noteAfter({ask("Foo", false, true), ask("Foo.js", true)}) == "found with an extension added");
  CHECK(noteAfter({ask("Foo", false, true), ask("Foo.d/x.js", true)}).empty());

  // a bundler that looks for many modules at once comes back to this one much later
  for (bool only : {true, false}) {
    std::vector<Request> busy{ask("Foo", false, only)};
    for (int i = 0; i < 300; ++i) busy.push_back(ask("x" + std::to_string(i), true));
    CHECK(noteAfter(busy).empty());
    busy.push_back(ask("Foo.js", true));
    CHECK(noteAfter(busy).empty() == !only);
  }

  // the program tries the real name itself right away, but on Windows it had the file already
#ifdef _WIN32
  CHECK(noteAfter({ask("Assets/Hero.png", false), ask("Assets/hero.png", true)}).empty());
#else
  CHECK(!noteAfter({ask("Assets/Hero.png", false), ask("Assets/hero.png", true)}).empty());
#endif
  CHECK(!noteAfter({ask("Assets/Hero.png", false, true), ask("Assets/hero.png", true)}).empty());
  // much later is a different place in the code
  std::vector<Request> far{ask("Assets/Hero.png", false)};
  for (int i = 0; i < 5; ++i) far.push_back(ask("x" + std::to_string(i), true));
  far.push_back(ask("Assets/hero.png", true));
  CHECK(noteAfter(far).empty());

  // one explained request does not excuse the next
  CHECK(noteAfter({ask("inc/Config.h", false), ask("inc2/Config.h", true), ask("inc/Config.h", false)}).empty());

  // git style probe: only checked, real name already in use
  auto probe = noteAfter({ask("Assets/hero.png", true), ask("Assets/HeRo.png", false, true)});
  CHECK(probe == "only checked, and the program uses the real name too");
  CHECK(noteAfter({ask("Assets/hero.png", true), ask("Assets/HeRo.png", false, false)}).empty());
  CHECK(noteAfter({ask("Assets/hero.png", true), ask("Assets/HeRo.png", false, true)}, true).empty());

  // new file in a misspelled folder
  Request make = ask("assets/save.dat", false);
  make.creates = true;
  CHECK(noteAfter({make}).empty());
  make.creates = false;
  CHECK(noteAfter({make}) == "0 findings");

  // A configure script makes a file and asks for it in capitals, to learn how the disk behaves.
  auto afterMaking = [](const char* made, const char* asked, bool checkOnly, int between) {
    Request make = ask(made, false, false, 1);
    make.creates = true;
    std::vector<Request> rs{make};
    for (int i = 0; i < between; ++i) rs.push_back(ask("Assets/none", false, false, 3));
    rs.push_back(ask(asked, false, checkOnly, 2));   // often another process
    return noteAfter(rs);
  };
  const std::string kProbe = "the run made this file just before, to see how the disk treats letters";
  CHECK(afterMaking("Assets/hero.png", "Assets/HERO.PNG", true, 0) == kProbe);
  CHECK(afterMaking("Assets/hero.png", "Assets/HERO.PNG", true, 5) == kProbe);
  CHECK(afterMaking("Assets/hero.png", "Assets/HERO.PNG", true, 50).empty());   // long ago
  CHECK(afterMaking("Assets/hero.png", "Assets/HERO.PNG", false, 0).empty());   // wants to read it
  CHECK(afterMaking("Assets/hero.png", "Assets/Hero.png", true, 0).empty());    // a slip, not a probe
  CHECK(afterMaking("Assets/hero.png", "assets/HERO.PNG", true, 0).empty());    // the folder is wrong too
  CHECK(noteAfter({ask("Assets/HERO.PNG", false, true)}).empty());        // nobody made it

  // Microsoft's tools and the files they make for themselves
  Request pdb = ask("Assets/Hero.pdb", false);
  touch("Assets/hero.pdb");
  pdb.program = "link.exe";
  CHECK(noteAfter({pdb}) == "a file Microsoft's build tools make for themselves");
  pdb.program = "game.exe";
  CHECK(noteAfter({pdb}).empty());
  pdb = ask("Assets/Hero.png", false);
  pdb.program = "link.exe";
  CHECK(noteAfter({pdb}).empty());

  touch("obj/DLSS Tool.dll");
  pdb = ask("obj/dlss tool.dll", false);
  pdb.program = "XamlCompiler.exe";
  CHECK(!noteAfter({pdb}).empty());

  // NuGet on Linux knows three spellings of its settings file
  touch("net/nuget.config");
  CHECK(noteAfter({ask("net/NuGet.Config", false)}) == "NuGet accepts this spelling on Linux too");
  CHECK(noteAfter({ask("Net/nuget.config", false)}).empty());
  touch("net2/NUGET.config");
  CHECK(noteAfter({ask("net2/NuGet.Config", false)}).empty());

  // the ending comes from Windows, the rest of the name from the program
  touch("bin/tool.cmd");
#ifdef _WIN32
  CHECK(noteAfter({ask("bin/tool.CMD", false)}) == "only the ending of a Windows command differs");
#else
  CHECK(noteAfter({ask("bin/tool.CMD", false)}).empty());   // nobody adds one there, so the program has it wrong
#endif
  CHECK(noteAfter({ask("bin/Tool.CMD", false)}).empty());
  CHECK(noteAfter({ask("Bin/tool.cmd", false)}).empty());

  // the system's loader
  touch("bin/pq.dll");
  Request load = ask("bin/PQ.dll", false);
  load.loads = true;
  CHECK(!noteAfter({ask("bin/PQ.dll", false, true), load}).empty());
  CHECK(noteAfter({ask("bin/PQ.dll", false), load}).empty());
  std::string assembly(512, '\0');   // 64-bit, with a .NET header
  assembly.replace(0, 2, "MZ");
  assembly[0x3c] = 0x40;
  assembly.replace(0x40, 2, "PE");
  assembly[0x58] = 0x0b, assembly[0x59] = 0x02;
  std::ofstream(gRoot / "bin/pq.dll", std::ios::binary) << assembly;
  CHECK(!isAssembly(gRoot / "bin/pq.dll"));
  assembly[0x58 + 112 + 14 * 8] = 1;
  std::ofstream(gRoot / "bin/pq.dll", std::ios::binary) << assembly;
  CHECK(isAssembly(gRoot / "bin/pq.dll"));
  CHECK(noteAfter({load}).empty());

  // new file next to one that differs only in case
  Request twin = ask("Assets/Hero.png", false);
  twin.creates = true;
  CHECK(noteAfter({twin, ask("Assets/hero.png", true)}).empty());
  twin.from = at("Assets/hero.png");
  CHECK(noteAfter({twin}) == "0 findings");
  twin = ask("Assets/new/", false);
  twin.creates = true;
  CHECK(noteAfter({twin}) == "0 findings");
  twin = ask("assets/new/", false);
  twin.creates = true;
  CHECK(noteAfter({twin}).empty());

  {
    // --keep-going gave the program a file that was only a note. The miss before it is another matter.
    Disk d(toUtf8(gRoot));
    Recorder rec(d, {}, false);
    rec.add(ask("inc/Config.h", false, true));
    rec.add(ask("net/NuGet.Config", false));
    rec.served(1);
    rec.add(ask("inc2/Config.h", true));
    CHECK(!rec.findings()[0].note.empty() && !rec.findings()[1].note.empty());
  }

  Disk d(toUtf8(gRoot));
  Recorder rec(d, {"Assets/H*"}, false);
  rec.add(ask("Assets/Hero.png", false));
  CHECK(rec.findings().empty() && rec.ignored() == 1);
}

static Report reportFor(const WatchResult& run, bool mismatch, bool any = true) {
  Disk d(toUtf8(gRoot));
  Recorder rec(d, {}, false);
  if (any) rec.add(ask("Assets/hero.png", true));
  if (mismatch) rec.add(ask("Assets/\"Hero\".png", false)), rec.add(ask("Assets/Hero.png", false, false, 2));
  Options o;
  o.watch.timeLimit = 5;
  return makeReport(o, d, rec, run);
}

static void exitCodes() {
  WatchResult ok;
  CHECK(reportFor(ok, false).code == kClean);
  CHECK(reportFor(ok, true).code == kMismatch);
  CHECK(reportFor(ok, false, false).code == kIncomplete);
  WatchResult bad;
  bad.exitCode = 7;
  CHECK(reportFor(bad, false).code == kIncomplete);
  CHECK(reportFor(bad, true).code == kMismatch);
  WatchResult killed;
  killed.signal = 11;
  CHECK(reportFor(killed, false).code == kIncomplete);
  WatchResult limit;
  limit.timedOut = true;
  limit.signal = 15;
  CHECK(reportFor(limit, false).code == kClean);
  WatchResult gap;
  gap.gaps.insert("x is a 32-bit program");
  CHECK(reportFor(gap, false).code == kIncomplete);
  CHECK(asText(reportFor(ok, false)).find("pass") == std::string::npos);
}

static void json() {
  Report r;
  r.root = "/r";
  r.findings.push_back({"a\"b\\\n\xff", "\xc3\xa9", "openat", "p", 2, ""});
  std::string s = asJson(r);
  CHECK(s.find("a\\\"b\\\\\\u000a\\ufffd") != std::string::npos);
  CHECK(s.find("\xc3\xa9") != std::string::npos);
  CHECK(asText(r).find("\\x0a") != std::string::npos);
  r.findings[0].real = "\xc2\x9b" "31m \xc2\xa0";   // one of the old control characters, and a space
  r.incomplete.push_back("\x1b[2J ran in its own file tree");
  r.hints.push_back("\x1b[2J was already running");
  CHECK(asText(r).find("\\x9b31m \xc2\xa0") != std::string::npos);
  CHECK(asText(r).find('\x1b') == std::string::npos);
  for (int i = 0; i < 9; ++i) r.findings.push_back({"n" + std::to_string(i), "N", "stat", "p", 1, "why"});
  CHECK(asText(r).find("and 4 more notes") != std::string::npos);
  CHECK(asJson(r).find("\"n8\"") != std::string::npos);
}

static void github() {
  Report r;
  r.root = "/r";
  r.findings.push_back({"a%0A::x\n|`b", "A", "openat", "p", 1, ""});
  std::string s = asAnnotations(r);
  CHECK(s == "::error title=Wrong letter case::p asked for a%250A::x\\x0a|`b, on disk it is A\n");
  CHECK(asSummary(r).find("| `` a%0A::x\\x0a\\|`b `` | ` A ` | ` p ` |") != std::string::npos);
  auto marks = [&] {
    std::string s = asAnnotations(r);
    return std::count(s.begin(), s.end(), '\n');
  };
  for (int i = 0; i < 9; ++i) r.findings.push_back({"n", "N", "openat", "p", 1, ""});
  CHECK(marks() == 10 && asAnnotations(r).find("more in the log") == std::string::npos);
  for (int i = 0; i < 2; ++i) r.findings.push_back({"n", "N", "openat", "p", 1, ""});
  CHECK(marks() == 10 && asAnnotations(r).find("::3 more in the log") != std::string::npos);   // GitHub drops an eleventh
  r.findings.clear();
  r.findings.push_back({"a/Hero.png", "a/hero.png", "openat", "p", 1, "", "a/link.png"});
  CHECK(asAnnotations(r) == "::error title=Wrong letter case::p asked for a/Hero.png through the link a/link.png, on disk it is a/hero.png\n");
  CHECK(asSummary(r).find("| ` a/Hero.png ` through the link ` a/link.png ` | ` a/hero.png ` |") != std::string::npos);
  r.findings.clear();
  CHECK(asAnnotations(r).empty());
  r.incomplete.push_back("why");
  CHECK(asAnnotations(r) == "::error title=Incomplete run::why\n");
  r.incomplete[0] = "a|b is a 32-bit program";
  CHECK(asSummary(r).find("Incomplete run: ` a|b is") != std::string::npos);   // only a table needs a backslash there
  r.timedOut = true;
  r.timeLimit = 5;
  CHECK(asSummary(r).find("stopped after 5 seconds") != std::string::npos);
}

static void options() {
  CHECK(parseOptions({}).error == "no command given");
  CHECK(parseOptions({"--"}).error == "no command given");
  auto o = parseOptions({"--root", "x", "--time-limit=3", "--ignore", "a", "--ignore=b", "--", "cmd", "--root"});
  CHECK(o.error.empty() && o.root == "x" && o.watch.timeLimit == 3 && o.ignore.size() == 2);
  CHECK(o.watch.command.size() == 2);
  CHECK(!parseOptions({"--time-limit", "0", "x"}).error.empty());
  CHECK(!parseOptions({"--time-limit", "3s", "x"}).error.empty());
  CHECK(!parseOptions({"--nope", "x"}).error.empty());
  CHECK(!parseOptions({"--root"}).error.empty());
  CHECK(parseOptions({"cmd", "--strict"}).watch.command.size() == 2);
}

int main() {
  gRoot = fs::temp_directory_path() / "rspathcase_core_test";
  fs::remove_all(gRoot);
  fs::create_directories(gRoot);
  gRoot = fs::canonical(gRoot);
  touch("Assets/hero.png");
  touch("Assets/\xc3\xa9t\xc3\xa9.png");
  touch("other/hero.png");
  touch("inc/config.h");
  touch("inc2/Config.h");
  touch("foo/x.js");
  touch("Foo.js");
  globs();
  otherWay();
  commandLines();
  spelling();
  freshFiles();
  rewritten();
  rules();
  exitCodes();
  json();
  github();
  options();
  fs::remove_all(gRoot);
  return done();
}
