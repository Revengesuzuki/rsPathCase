#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "check.hpp"
#include "outside.hpp"
#include "read.hpp"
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
  CHECK(!names("ls / x", "/"));   // everybody names that one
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

#ifndef _WIN32
static void linuxSpelling() {
  // the way to the project is wrong too
  Disk d(toUtf8(gRoot));
  std::string base = toUtf8(gRoot.parent_path()), last = toUtf8(gRoot.filename()), wrong = last;
  wrong[0] = (char)std::toupper((unsigned char)wrong[0]);
  auto s = d.look(base + "/" + wrong + "/Assets/hero.png");
  CHECK(s.kind == Spelling::CaseOnly && s.real == at("Assets/hero.png") && s.tail == wrong + "/Assets/hero.png");
  CHECK(d.shorten(base + "/" + wrong + "/Assets") == base + "/" + wrong + "/Assets");
  s = d.look(base + "/x/../" + last + "/Assets/Hero.png");
  CHECK(s.kind == Spelling::CaseOnly && s.real == at("Assets/hero.png"));

  Disk all("/");
  CHECK(all.covers("/usr") && all.shorten("/usr/lib") == "usr/lib" && all.look(at("Assets/Hero.png")).kind == Spelling::CaseOnly);

  // of two that would do, always the same one
  touch("two/a.TXT");
  touch("two/A.txt");
  touch("two/a.txt");
  CHECK(d.look(at("two/A.TXT")).real == at("two/A.txt"));

  bool loose = true;
  CHECK(d.ignoresCase(loose) && !loose);
  touch("twins/a/1");
  touch("twins/A/2");
  loose = true;
  CHECK(Disk(at("twins")).ignoresCase(loose) && !loose);   // they say nothing, the folder's own name does
}
#endif

// A listing is kept until the folder changes.
static void oldFolder() {
  using namespace std::chrono_literals;
  Disk d(toUtf8(gRoot));
  std::error_code ec;
  auto dated = [&](auto ago) { fs::last_write_time(gRoot / "aged", fs::file_time_type::clock::now() - ago, ec); };
  touch("aged/one.txt");
  dated(100s);
  if (ec) { std::puts("cannot change the time of a folder here, that test is left out"); return; }   // MinGW
  CHECK(d.look(at("aged/One.txt")).kind == Spelling::CaseOnly && d.look(at("aged/Two.txt")).kind == Spelling::Missing);
  touch("aged/two.txt");
  dated(50s);
  CHECK(d.look(at("aged/Two.txt")).kind == Spelling::CaseOnly);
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

static bool harmless(std::vector<Request> rs) {
  std::string note = noteAfter(std::move(rs));
  return !note.empty() && note != "0 findings";
}

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

static void rules() {
  CHECK(noteAfter({ask("Assets/Hero.png", false)}).empty());
  CHECK(noteAfter({ask("Assets/none.png", false)}) == "0 findings");

  // gcc style search over folders
#ifdef _WIN32
  // Windows gave it the first file, so nothing was left to search for. A game loads "enemy/1.png" and then "player/1.png".
  CHECK(noteAfter({ask("inc/Config.h", false), ask("inc2/Config.h", true)}).empty());
  touch("Bare/hero");
  touch("Bare/Hero.js");
  CHECK(noteAfter({ask("Bare/Hero", false), ask("Bare/Hero.js", true)}).empty());
  // It does not open a folder as a file, so the program looks on.
  touch("inc/Part/a.h");
  touch("inc2/part");
  CHECK(noteAfter({ask("inc/part", false), ask("inc2/part", true)}) == "found in another folder");
#else
  CHECK(noteAfter({ask("inc/Config.h", false), ask("inc2/Config.h", true)}) == "found in another folder");
#endif
  CHECK(noteAfter({ask("inc/Config.h", false, true), ask("inc2/Config.h", true)}) == "found in another folder");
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
    CHECK(harmless(busy) == only);
  }

  // the program tries the real name itself right away, but on Windows it had the file already
#ifdef _WIN32
  CHECK(noteAfter({ask("Assets/Hero.png", false), ask("Assets/hero.png", true)}).empty());
#else
  CHECK(harmless({ask("Assets/Hero.png", false), ask("Assets/hero.png", true)}));
#endif
  CHECK(harmless({ask("Assets/Hero.png", false, true), ask("Assets/hero.png", true)}));
  // much later is a different place in the code
  std::vector<Request> far{ask("Assets/Hero.png", false)};
  for (int i = 0; i < 5; ++i) far.push_back(ask("x" + std::to_string(i), true));
  far.push_back(ask("Assets/hero.png", true));
  CHECK(noteAfter(far).empty());
#ifndef _WIN32
  far.erase(far.begin() + 1, far.begin() + 3);   // the fourth request may still explain it
  CHECK(harmless(far));
#endif

  // one explained request does not excuse the next
  CHECK(noteAfter({ask("inc/Config.h", false), ask("inc2/Config.h", true), ask("inc/Config.h", false)}).empty());

  {
    // the older of two waits on
    Disk d(toUtf8(gRoot));
    Recorder rec(d, {}, false);
    rec.add(ask("Assets/Hero.png", false));
    rec.add(ask("inc/Config.h", false, true));
    rec.add(ask("inc2/Config.h", true));
    auto f = rec.findings();
    CHECK(f.size() == 2 && f[0].asked == "Assets/Hero.png" && f[0].note.empty() && f[1].asked == "inc/Config.h" && !f[1].note.empty());
  }

  // a check with every letter turned, real name already in use
  auto probe = noteAfter({ask("Assets/hero.png", true), ask("Assets/HERO.PNG", false, true)});
  CHECK(probe == "only checked, with every letter turned, and the program uses the real name too");
  CHECK(noteAfter({ask("Assets/hero.png", true), ask("Assets/HERO.PNG", false, false)}).empty());
  CHECK(noteAfter({ask("Assets/hero.png", true), ask("Assets/HERO.PNG", false, true)}, true).empty());
  // A game loads the whole folder, and then the level file asks for "Hero.png". It goes on without the picture.
  CHECK(noteAfter({ask("Assets/hero.png", true), ask("Assets/Hero.png", false, true)}).empty());
  touch("Assets/1.png");
  CHECK(noteAfter({ask("Assets/1.png", true), ask("Assets/1.PNG", false, true)}).empty());   // the ending alone says nothing
  touch(".hg/x");
  CHECK(harmless({ask(".hg", true, true), ask(".HG", false, true)}));

  // Git looks whether the new name is free, takes the old one away and makes the new one.
  auto creates = [](const char* rel, int process = 1) { Request r = ask(rel, false, false, process); r.creates = true; return r; };
  {
    const std::string kMade = "only checked, and the program then made it";
    for (int maker : {1, 2}) {
      touch("Free/File.txt");
      Disk d(toUtf8(gRoot));
      Recorder rec(d, {}, false);
      rec.add(ask("Free/File.txt", true));
      rec.add(ask("Free/file.txt", false, true));
      fs::remove(gRoot / "Free/File.txt");
      rec.add(creates("Free/file.tx", maker));
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note.empty());
      rec.add(creates("Free/file.txt", maker));
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note == (maker == 1 ? kMade : ""));   // whoever else made it
      rec.add(creates("Free/file.txt", 3 - maker));
      CHECK(!rec.findings()[0].note.empty());
      touch("Free/File.txt");
      rec.add(ask("Free/file.txt", false, true, 3));   // this one goes without it
      CHECK(rec.findings()[0].note.empty());
      fs::remove(gRoot / "Free/File.txt");
    }
    touch("Free/Dir/a");
    Disk d(toUtf8(gRoot));
    Recorder rec(d, {}, false);
    rec.add(ask("Free/dir/a", false, true));
    fs::rename(gRoot / "Free/Dir", gRoot / "Free/other");
    rec.add(creates("Free/dir"));
    CHECK(rec.findings().size() == 1 && rec.findings()[0].note == kMade);
    fs::rename(gRoot / "Free/other", gRoot / "Free/Dir");
  }
#ifndef _WIN32
  {
    const std::string kMade = "only checked, and the program then made it", kAway = "the program made it and then took the old one away";
    // With checkout.workers one Git looks, and one that it starts makes the file.
    struct { const char *looks, *makes; int parent; bool fine; } pairs[] = {
        {"git", "git", 1, true}, {"p", "git", 1, false}, {"git", "sh", 1, false}, {"git", "git", 0, false}, {"git", "git", 3, false}};
    for (auto& t : pairs) {
      touch("Free/File.txt");
      Disk d(toUtf8(gRoot));
      Recorder rec(d, {}, false);
      Request look = ask("Free/file.txt", false, true), make = creates("Free/file.txt", 2), other = ask("Assets/hero.png", true, false, 3);
      look.program = t.looks;
      make.program = t.makes;
      make.parent = t.parent;
      other.program = "git";
      rec.add(other);
      rec.add(look);
      fs::remove(gRoot / "Free/File.txt");
      rec.add(make);
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note == (t.fine ? kMade : ""));
    }
    // "git restore" and "hg mv" make the new one first
    auto git = [&](Request r) { r.program = "git"; return r; };
    auto deletes = [&](Recorder& rec, const char* rel, bool works = true) {
      Request r = git(ask(rel, true));
      r.removes = true;
      rec.add(r);
      if (works) fs::remove(gRoot / rel);
    };
    enum { Fine, Later, Fails, Other, Reader, Again };
    for (int how : {Fine, Later, Fails, Other, Reader, Again}) {
      touch("Free/File.txt");
      touch("Free/more.txt");
      Disk d(toUtf8(gRoot));
      Recorder rec(d, {}, false);
      if (how == Reader) rec.add(ask("Free/file.txt", false, true, 2));   // another program looked for it
      if (how == Again) {   // once it was right, and the next time both stay
        rec.add(git(ask("Free/file.txt", false, true)));
        fs::remove(gRoot / "Free/File.txt");
        rec.add(git(creates("Free/file.txt")));
        CHECK(rec.findings()[0].note == kMade);
        touch("Free/File.txt");
      }
      rec.add(git(creates("Free/file.txt")));
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note.empty() && rec.findings()[0].second);
      if (how != Again) deletes(rec, how == Other ? "Free/more.txt" : "Free/File.txt", how != Fails);
      if (how == Later) {   // what happens afterwards is another matter
        rec.add(git(ask("Assets/hero.png", true)));
        touch("Free/File.txt");
      }
      bool fine = how == Fine || how == Later;
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note == (fine ? kAway : "") && rec.findings()[0].second == !fine);
    }
    for (const char* file : {"Free/File.txt", "Free/more.txt"}) fs::remove(gRoot / file);
    // Two processes of Mercurial want the same new folder, and the other one is faster.
    for (const char* program : {"hg", "p"}) {
      touch("Free/Dir/a");
      Disk d(toUtf8(gRoot));
      Recorder rec(d, {}, false);
      Request make = creates("Free/dir/sub");
      make.program = program;
      rec.add(make);
      fs::remove_all(gRoot / "Free/Dir");
      touch("Free/dir/sub/x");
      make.found = true;
      rec.add(make);
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note.empty() == (*program == 'p'));
      fs::remove_all(gRoot / "Free/dir");
    }
    // Others may have needed what they looked for.
    for (const char* program : {"git", "p"}) {
      touch("Free/File.txt");
      Disk d(toUtf8(gRoot));
      Recorder rec(d, {}, false);
      Request look = ask("Free/file.txt", false, true), make = creates("Free/file.txt");
      look.program = make.program = program;
      rec.add(look);
      fs::rename(gRoot / "Free/File.txt", gRoot / "Free/file.txt");
      make.found = true;
      rec.add(make);
      CHECK(rec.findings().size() == 1 && rec.findings()[0].note.empty() == (*program == 'p'));
      fs::remove(gRoot / "Free/file.txt");
    }
  }
#endif
  touch("Free/save.dat");
  CHECK(noteAfter({ask("Free/save.dat", true), ask("Free/Save.dat", false, true), creates("Free/Save.dat")}).empty());   // a second file

  // A program that reads another file of the project has stopped looking.
  auto mainly = [](Request r) { r.mainThread = true; return r; };
  touch("enemy/2.PNG");
  touch("player/2.png");
  touch("player/1.png");
  for (bool only : {true, false}) {
    Request miss = mainly(ask("enemy/2.png", false, only)), hit = mainly(ask("player/2.png", true)), next = mainly(ask("player/1.png", true));
    Request look = next, writes = next, side = miss, far = next;
    CHECK(noteAfter({miss, next, hit}).empty());
    look.checkOnly = writes.creates = true;
    side.mainThread = false;
    far.path = "/usr/bin/env";
    CHECK(harmless({miss, look, writes, far, mainly(ask("player", true)), hit}) == (only || !kWindows));
    CHECK(harmless({side, next, hit}) == (only || !kWindows));   // several threads look for several files
    next.mainThread = false;
    CHECK(harmless({miss, next, hit}) == (only || !kWindows));
    // Node remembers where it found "package.json", and comes to the next one much later
    CHECK(harmless({mainly(ask("inc/Config.h", false, only)), mainly(ask("player/1.png", true)), mainly(ask("inc2/Config.h", true))}) == (only || !kWindows));
  }

  // new file in a misspelled folder
  Request make = ask("assets/save.dat", false);
  make.creates = true;
  CHECK(noteAfter({make}).empty());
  touch("other/save.dat");
  touch("x/assets/save.dat");
  CHECK(noteAfter({make, ask("other/save.dat", true)}).empty() && harmless({make, ask("x/assets/save.dat", true)}));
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
  // Others ask for a file that was there before. Nobody writes "hERO" by mistake, but "HERO.PNG" may be one.
  const std::string kLearns = "a check with odd letters, to see how the disk treats them";
  touch("Mixed/ReadMe.txt");
  CHECK(noteAfter({ask("Mixed/rEADmE.TXT", false, true)}) == kLearns);
  CHECK(noteAfter({ask("Mixed/rEADmE.TXT", false)}).empty() && noteAfter({ask("Mixed/README.TXT", false, true)}).empty());
  CHECK(noteAfter({ask("mixed/rEADmE.TXT", false, true)}).empty());
  touch("Mixed/a.PNG");
  CHECK(noteAfter({ask("Mixed/A.png", false, true)}).empty());   // too short to tell
  // or for the folder that they work in
  const std::string kWorks = "only checked, with every letter turned, and the program uses the folder's real name";
  CHECK(noteAfter({ask("INC", false, true), ask("inc/config.h", true)}) == kWorks);
  CHECK(noteAfter({ask("inc/config.h", true), ask("INC", false, true)}) == kWorks);
  CHECK(noteAfter({ask("INC", false, true), ask("inc2/Config.h", true)}).empty());
  CHECK(noteAfter({ask("INC", false, true), ask("inc/config.h", true, false, 2)}).empty());   // another process
  CHECK(noteAfter({ask("Inc", false, true), ask("inc/config.h", true)}).empty());
  Request log = ask("inc/log.txt", false);
  log.creates = true;
  CHECK(noteAfter({ask("INC", false, true), log}) == kWorks);
  // git and Vite turn every second letter
  touch("Mixed/client.mjs");
  CHECK(noteAfter({ask("Mixed/cLiEnT.mjs", false, true)}) == kLearns && noteAfter({ask("Mixed/ClIeNt.mjs", false, true)}) == kLearns);
  CHECK(noteAfter({ask("Mixed/cLiEnT.mjs", false)}).empty() && noteAfter({ask("Mixed/clIent.mjs", false, true)}).empty());
  touch("Mixed/logo.png");
  CHECK(noteAfter({ask("Mixed/LoGo.png", false, true)}).empty());
  // or for a whole path, where the way to the project is turned as well
  std::string whole = toUtf8(gRoot);
  for (char& c : whole) c = (char)(std::isupper((unsigned char)c) ? std::tolower((unsigned char)c) : std::toupper((unsigned char)c));
  Request turned = ask("", false, true);
  turned.path = whole + "/ASSETS/HERO.PNG";
  CHECK(noteAfter({turned}) == kLearns || (whole[1] == ':' && harmless({turned})));   // Windows has a rule for paths in one case
  turned.given = [&](const std::string& folder) { return folder == whole; };   // the user typed it like that
  CHECK(noteAfter({turned}) != kLearns);
#ifndef _WIN32   // there an open gets the file, and only the way below the project counts
  std::string last = toUtf8(gRoot.filename());
  for (char& c : last) c = (char)std::toupper((unsigned char)c);
  Request own = ask(toUtf8(gRoot.parent_path()) + "/" + last, false, true);
  CHECK(noteAfter({own}) == kLearns);
  turned.checkOnly = false;
  CHECK(noteAfter({turned}).empty());
  // Mercurial turns the name of the project folder, however short it is
  touch("q7/x");
  for (auto [program, path, looks, fine] : {std::tuple{"hg", "Q7", true, true}, {"p", "Q7", true, false}, {"hg", "Q7", false, false}, {"hg", "Q7/x", true, false}}) {
    Disk d(at("q7"));
    Recorder rec(d, {}, false);
    Request r = ask(path, false, looks);
    r.program = program;
    CHECK(rec.add(r).empty() || !fine);
    CHECK(rec.findings().size() == 1 && rec.findings()[0].note == (fine ? kLearns : ""));
  }
#endif
  touch("tiny/abc");
  touch("tiny/xy");
  CHECK(afterMaking("tiny/abc", "tiny/ABC", true, 0) == kProbe && afterMaking("tiny/xy", "tiny/XY", true, 0).empty());

  {
    // With --keep-going these must not get the real file, or git believes that the disk ignores case. Others need the help.
    Disk d(toUtf8(gRoot));
    Recorder rec(d, {}, false);
    CHECK(rec.add(ask("Mixed/cLiEnT.mjs", false, true)).empty() && rec.add(ask("Mixed/rEADmE.TXT", false, true)).empty());
    CHECK(rec.add(ask("tiny/XY", false, true)) == at("tiny/xy"));
    rec.add(ask("tiny/xy", true));
    CHECK(rec.add(ask("tiny/XY", false, true)).empty() && rec.add(ask("TINY", false, true)).empty());
    CHECK(rec.add(ask("tiny/XY", false)) == at("tiny/xy"));
    CHECK(rec.add(ask("Mixed/Readme.txt", false, true)) == at("Mixed/ReadMe.txt"));
    // "git mv" looks at the right name first, and whoever asks again gets the same answer
    rec.add(ask("Mixed/client.mjs", true));
    CHECK(rec.add(ask("Mixed/Client.mjs", false, true)).empty() && rec.add(ask("Mixed/Client.mjs", false, true)).empty());
    CHECK(rec.add(ask("Mixed/Client.mjs", false)) == at("Mixed/client.mjs"));
    rec.add(ask("Mixed/ReadMe.txt", true));
    CHECK(rec.add(ask("Mixed/Readme.txt", false, true)) == at("Mixed/ReadMe.txt"));
    // another spelling is another question, and so is a check that does not come right after the real name
    CHECK(rec.add(ask("Mixed/CLient.mjs", false, true)) == at("Mixed/client.mjs"));
    touch("Mixed/sprite.png");
    rec.add(ask("Mixed/sprite.png", true));
    rec.add(ask("Mixed/none.png", false, true));
    CHECK(rec.add(ask("Mixed/Sprite.png", false, true)) == at("Mixed/sprite.png"));
    // build tools try both spellings, but not every spelling, and each in its own order
    for (const char* name : {"Rakefile", "Gulpfile.js", "gruntfile.js", "Jakefile", "taskfile.yml", "sconstruct", "doxyfile", "snakefile", "Capfile",
                             "dockerfile", "taskfile.dist.yml"})
      touch(std::string("Build/") + name);
    for (const char* name : {"rakefile", "gulpfile.js", "Gruntfile.js", "jakefile", "Taskfile.yml", "SConstruct", "Sconstruct", "Doxyfile", "Snakefile",
                             "capfile", "Dockerfile", "Taskfile.dist.yml"})
      CHECK(rec.add(ask(std::string("Build/") + name, false, true)).empty());
    for (const char* name : {"RAKEFILE", "gulpfile.JS", "GruntFile.js", "build/Jakefile"})
      CHECK(!rec.add(ask(name[0] == 'b' ? name : std::string("Build/") + name, false, true)).empty());
    for (const char* name : {"rakefile", "Gruntfile.js", "Doxyfile", "Dockerfile"}) touch(std::string("Late/") + name);
    for (const char* name : {"Rakefile", "gruntfile.js", "doxyfile", "dockerfile"})
      CHECK(!rec.add(ask(std::string("Late/") + name, false, true)).empty());
  }

  auto by = [](const char* program, const char* path, bool checkOnly = true, bool creates = false) {
    Request r = ask(path, false, checkOnly);
    r.program = program;
    r.creates = creates;
    return r;
  };
  // bmake tries both, GNU make reads the folder first
  touch("Make/Makefile");
  CHECK(harmless({by("bmake", "Make/makefile", false)}) && noteAfter({by("make", "Make/makefile", false)}).empty());
  // a new file next to the old one is a second file, whoever makes it
  touch("Make/rakefile");
  touch("Make/nuget.config");
  touch("Make/part.tex");
  for (const char* name : {"Make/NuGet.Config", "Make/Part.tex"}) CHECK(noteAfter({by("pdflatex", name, false, true)}).empty());
  touch("Make2/Rakefile");
  CHECK(noteAfter({by("p", "Make2/rakefile", false, true)}).empty());
  // "make test" with a folder "Test". What make needs is another matter
  touch("Make/Test/a.c");
  for (const char* make : {"make", "GMAKE.EXE", "mingw32-make.exe", "bmake", "ninja"}) CHECK(harmless({by(make, "Make/test")}));
  touch("Make/hero.h");
  CHECK(noteAfter({by("make", "Make/Hero.h")}).empty() && noteAfter({by("make", "make/Test")}).empty());
  CHECK(noteAfter({by("make", "Make/test", false)}).empty() && noteAfter({by("cmake", "Make/test")}).empty());
  // cargo and setuptools ask for a README and do without one
  touch("Make/readme.md");
  CHECK(harmless({by("cargo", "Make/README.md")}) && harmless({by("python3", "Make/README.md")}));
  CHECK(noteAfter({by("cargo", "Make/README.md", false)}).empty() && noteAfter({by("cargo", "make/README.md")}).empty());
  CHECK(noteAfter({by("cargo", "Make/Readme.md")}).empty() && noteAfter({by("automake-1.16", "Make/README.md")}).empty());
  // debhelper guesses the build system. What lies in "debian" it needs, or leaves out without a word
  touch("Make/Configure");
  touch("Make/debian/Copyright");
  CHECK(harmless({by("dh", "Make/configure")}) && harmless({by("dh_auto_clean", "Make/configure")}));
  touch("debian/Copyright");
  touch("olddebian/Configure");
  CHECK(noteAfter({by("dh_installdocs", "Make/debian/copyright")}).empty() && noteAfter({by("dh_installdocs", "debian/copyright")}).empty());
  CHECK(harmless({by("dh", "olddebian/configure")}) && noteAfter({by("dh", "make/Configure")}).empty());
  CHECK(noteAfter({by("dh", "Make/configure", false)}).empty() && noteAfter({by("dhcpcd", "Make/configure")}).empty());
  // Git looks whether a file has the name of a branch. After it has read its index it looks for the files in there
  touch("Make/head");
  touch(".git/index");
  touch(".git/config");
  for (const char* git : {"git", "git.exe"}) CHECK(harmless({by(git, "Make/HEAD")}) && harmless({by(git, "Make/test")}));
  auto found = [](const char* path) { Request r = ask(path, true); r.program = "git"; return r; };
  touch("Make/index");
  CHECK(harmless({found(".git/config"), found("Make/index"), by("git", "Make/HEAD")}));
  {   // both look on by themselves, so --keep-going does not help them
    Disk d(toUtf8(gRoot));
    Recorder rec(d, {}, false);
    CHECK(rec.add(by("git", "Make/HEAD")).empty() && rec.add(by("dh", "Make/configure")).empty());
    // Whatever keeps the names of files hears the truth about all of them, and it stays a mismatch.
    for (const char* program : {"git", "GIT.EXE", "hg", "svn"})
      CHECK(rec.add(by(program, "Make/Hero.h")).empty() && rec.add(by(program, "Make/Hero.h", false)).empty());
    CHECK(!rec.add(by("tig", "Make/Hero.h")).empty() && !rec.add(by("tig", "Make/Hero.h", false)).empty());
    auto all = rec.findings();
    CHECK(std::any_of(all.begin(), all.end(), [](auto& f) { return f.asked == "Make/Hero.h" && f.note.empty(); }));
  }
  CHECK(noteAfter({found(".git/index"), by("git", "Make/HEAD")}).empty());
  CHECK(noteAfter({by("git", "Make/HEAD", false)}).empty() && noteAfter({by("git", "make/head")}).empty());
  CHECK(noteAfter({by("git", "Make/Hero.h")}).empty() && noteAfter({by("tig", "Make/HEAD")}).empty());
  // "git log head" works on Windows only
  touch(".git/HEAD");
  touch("Make/.git/HEAD");
  CHECK(noteAfter({by("git", ".git/head")}).empty() && noteAfter({by("git", "Make/.git/head")}).empty());
  // TeX Live finds a file under any letter case, but not a folder
  CHECK(harmless({by("pdflatex", "Make/Part.tex", false)}) && harmless({by("bibtex.exe", "Make/PART.tex")}));
  CHECK(noteAfter({by("pdflatex", "make/part.tex", false)}).empty() && noteAfter({by("game", "Make/Part.tex", false)}).empty());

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
  CHECK(harmless({pdb}));

#ifdef _WIN32
  {
    // Python and Microsoft's tools change whole paths. When the game does, or somebody typed the folder like that, Linux finds nothing.
    touch("Proj/Assets/Hero.png");
    touch("Proj/Lib/site-packages/X.py");
    const std::string root = toUtf8(gRoot / "Proj");
    auto small = [&](const char* rel, const char* program) {
      Request r;
      r.process = 1;
      r.program = program;
      r.path = foldCase(root + "/" + rel);
      return r;
    };
    auto isNote = [&](const Request& r) {
      Disk d(root);
      Recorder rec(d, {}, false);
      rec.add(r);
      return !rec.findings().at(0).note.empty();
    };
    auto given = [&](Request r, const std::string& what) {
      r.given = [what](const std::string& path) { return what.find(path) != std::string::npos; };
      return isNote(r);
    };
    const std::string typed = foldCase(root), whole = typed + "/assets/hero.png";
    auto game = small("Assets/Hero.png", "game.exe"), python = small("Assets/Hero.png", "python3.12.exe"), cl = small("Assets/Hero.png", "CL.exe");
    CHECK(isNote(game) && given(game, "") && !given(game, typed) && given(game, whole));
    CHECK(given(python, "") && !given(python, typed) && given(cl, typed));
    std::string drive = typed;   // "D:\\game" for "D:\\Game"
    drive[0] = (char)std::toupper((unsigned char)drive[0]);
    game.path = drive + "/assets/hero.png";
    CHECK(isNote(game) && !given(game, drive));
    for (const char* rel : {"Assets/Tool.py", "Lib", "Lib/site-packages/X.py", "Lib/site-packages"}) {
      if (rel[0] == 'A') touch("Proj/Assets/Tool.py");
      CHECK(given(small(rel, "python.exe"), typed) && !given(small(rel, "game.exe"), typed));
    }
    game.own = python.own = cl.own = true;
    CHECK(!given(game, "") && !given(game, whole) && given(python, "") && given(cl, ""));
  }
#endif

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
  CHECK(harmless({ask("bin/PQ.dll", false, true), load}));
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
  bad.exitCode = -1073741819;
  CHECK(reportFor(bad, false).incomplete[0] == "the program ended with exit code 0xc0000005");
  Report r = reportFor(ok, true);
  CHECK(r.root == toUtf8(gRoot) && r.requests == 3 && r.inRoot == 3 && r.timeLimit == 5 && !r.keepGoing);
}

// Whether a text is JSON and nothing else. Only what our reports use: objects, lists, strings, whole numbers, true and false.
static bool value(const std::string& s, size_t& i) {
  auto skip = [&] { while (i < s.size() && (s[i] == ' ' || s[i] == '\n')) ++i; };
  auto is = [&](char c) { skip(); return i < s.size() && s[i] == c && ++i; };
  auto text = [&] {
    if (!is('"')) return false;
    for (; i < s.size() && s[i] != '"'; ++i) {
      if ((unsigned char)s[i] < 0x20) return false;
      if (s[i] != '\\') continue;
      if (s[++i] == 'u') { for (int k = 0; k < 4; ++k) if (!std::isxdigit((unsigned char)s[++i])) return false; }
      else if (s[i] != '"' && s[i] != '\\') return false;
    }
    return i++ < s.size();
  };
  skip();
  if (s[i] == '"') return text();
  for (const char* word : {"true", "false"})
    if (s.compare(i, std::strlen(word), word) == 0) { i += std::strlen(word); return true; }
  if (std::isdigit((unsigned char)s[i])) { while (std::isdigit((unsigned char)s[i])) ++i; return true; }
  bool object = s[i] == '{';
  if (!object && s[i] != '[') return false;
  char end = object ? '}' : ']';
  ++i;
  if (is(end)) return true;
  do {
    if (object && (!text() || !is(':'))) return false;
    if (!value(s, i)) return false;
  } while (is(','));
  return is(end);
}
static bool isJson(const std::string& s) {
  size_t i = 0;
  return value(s, i) && s.find_first_not_of('\n', i) == std::string::npos;
}

// Every line that a report can have.
static Report fullReport() {
  Report r;
  r.root = "/r";
  r.findings.push_back({"A.png", "a.png", "openat", "game", 2, ""});
  r.findings.push_back({"B.png", "b.png", "stat", "game", 1, "", "l|nk.png"});
  r.findings.push_back({"C.dat", "c.dat", "openat", "sh", 1, "", "", true});
  r.findings.push_back({"D", "d", "access", "sh", 1, "found in another folder"});
  r.requests = 9;
  r.inRoot = 7;
  r.ignored = 1;
  r.timedOut = true;
  r.timeLimit = 1;
  r.incomplete = {"why", "and why"};
  r.hints = {"d|emon was there", "so was this"};
  r.code = kMismatch;
  return r;
}

static void everyLine() {
  Report r = fullReport();
  std::string text =
      "mismatch  asked for  A.png\n          on disk    a.png\n          openat by game, 2 times\n"
      "mismatch  asked for  B.png\n          on disk    b.png\n          stat by game, 1 time\n          through a link, as l|nk.png\n"
      "mismatch  asked for  C.dat\n          on disk    c.dat\n          openat by sh, 1 time\n          on Linux this makes a second file\n"
      "note      asked for  D\n          on disk    d\n          access by sh, 1 time\n          found in another folder\n"
      "rspathcase: 3 mismatches, 1 note, 1 request ignored (7 requests under /r)\n"
      "rspathcase: stopped the program after 1 second\n"
      "rspathcase: incomplete run, why\nrspathcase: incomplete run, and why\n"
      "rspathcase: d|emon was there\nrspathcase: so was this\n", more;
#ifndef _WIN32
  more = "rspathcase: the program may have stopped asking after this, --keep-going shows more\n";
#endif
  CHECK(asText(r) == text + more);
  r.keepGoing = true;
  CHECK(asText(r) == text);
  r.keepGoing = false;
  r.findings.erase(r.findings.begin(), r.findings.begin() + 2);   // the program got its second file
  CHECK(asText(r).find("--keep-going") == std::string::npos);
  r.findings.erase(r.findings.begin());
  CHECK(asText(r).find("rspathcase: no mismatch in the files this run asked for, 1 note, 1 request ignored") != std::string::npos);
  for (int i = 0; i < 4; ++i) r.findings.push_back(r.findings[0]);
  CHECK(asText(r).find("more note") == std::string::npos);
  r.findings.push_back(r.findings[0]);
  CHECK(asText(r).find("          and 1 more note, --json lists all\n") != std::string::npos);

  r = fullReport();
  CHECK(asJson(r) ==
        "{\n  \"version\": \"" RSPATHCASE_VERSION "\",\n  \"exit_code\": 1,\n  \"root\": \"/r\",\n  \"requests\": 9,\n"
        "  \"requests_under_root\": 7,\n  \"requests_ignored\": 1,\n  \"time_limit_reached\": true,\n"
        "  \"incomplete\": [\"why\", \"and why\"],\n  \"hints\": [\"d|emon was there\", \"so was this\"],\n  \"findings\": [\n"
        "    {\"kind\": \"mismatch\", \"asked\": \"A.png\", \"on_disk\": \"a.png\", \"call\": \"openat\", \"program\": \"game\", \"times\": 2},\n"
        "    {\"kind\": \"mismatch\", \"asked\": \"B.png\", \"on_disk\": \"b.png\", \"call\": \"stat\", \"program\": \"game\", \"times\": 1, \"link\": \"l|nk.png\"},\n"
        "    {\"kind\": \"mismatch\", \"asked\": \"C.dat\", \"on_disk\": \"c.dat\", \"call\": \"openat\", \"program\": \"sh\", \"times\": 1, \"second_file\": true},\n"
        "    {\"kind\": \"note\", \"asked\": \"D\", \"on_disk\": \"d\", \"call\": \"access\", \"program\": \"sh\", \"times\": 1, \"why\": \"found in another folder\"}\n"
        "  ]\n}\n");
  CHECK(isJson(asJson(r)) && isJson(asJson(Report())) && !isJson(asJson(r) + "}") && !isJson("{\"a\": 1,}") && !isJson("[\"\x01\"]"));

  CHECK(asSummary(r) ==
        "### rsPathCase\n\n3 files are asked for with the wrong letter case.\n\n| Asked for | On disk | Program |\n|---|---|---|\n"
        "| ` A.png ` | ` a.png ` | ` game ` |\n| ` B.png ` through the link ` l\\|nk.png ` | ` b.png ` | ` game ` |\n| ` C.dat ` | ` c.dat ` | ` sh ` |\n"
        "\nThe program was stopped after 1 second.\n\nIncomplete run: ` why `\n\nIncomplete run: ` and why `\n"
        "\nNot checked: ` d|emon was there `\n\nNot checked: ` so was this `\n\n");
  r.findings = {r.findings[3]};
  CHECK(asSummary(r).find("No mismatch in the files this run asked for (7 requests).\n") != std::string::npos);
  r.findings.assign(100, {"A|", "b|", "openat", "c|", 1, ""});
  std::string s = asSummary(r);
  CHECK(std::count(s.begin(), s.end(), '\n') == 117 && s.find("more in the log") == std::string::npos);
  CHECK(s.find("| ` A\\| ` | ` b\\| ` | ` c\\| ` |\n") != std::string::npos);
  r.findings.push_back(r.findings[0]);
  s = asSummary(r);
  CHECK(std::count(s.begin(), s.end(), '\n') == 119 && s.find("\n1 more in the log.\n") != std::string::npos);
}

// What is no UTF-8 is replaced, byte by byte, and the rest stays.
static void letters() {
  auto inJson = [](const std::string& name) {
    Report r;
    r.findings.push_back({name, "", "", "", 1, ""});
    std::string s = asJson(r);
    CHECK(isJson(s));
    size_t from = s.find("\"asked\": \"") + 10;
    return s.substr(from, s.find("\", \"on_disk") - from);
  };
  for (std::string good : {"\x7f", "\xc2\x80", "\xdf\xbf", "\xe0\xa0\x80", "\xed\x9f\xbf", "\xee\x80\x80", "\xef\xbf\xbf", "\xf0\x90\x80\x80",
                           "\xf4\x8f\xbf\xbf", " "})
    CHECK(inJson(good) == good && inJson("a" + good + "b") == "a" + good + "b");
  for (std::string bad : {"\x80", "\xc1\xbf", "\xc3", "\xe0\x9f\xbf", "\xed\xa0\x80", "\xe2\x82", "\xf0\x8f\xbf\xbf", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xf0\x90\x80"}) {
    std::string all;
    for (size_t i = 0; i < bad.size(); ++i) all += "\\ufffd";
    CHECK(inJson(bad) == all && inJson("a" + bad + "b") == "a" + all + "b");
  }
  CHECK(inJson("\x1f") == "\\u001f");
  Report r;
  r.findings.push_back({"\xc2\x80 \xc2\x9f \xc2\xa0 \x7f \xc2", "", "", "", 1, ""});
  CHECK(asText(r).find("asked for  \\x80 \\x9f \xc2\xa0 \\x7f \xc2\n") != std::string::npos);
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
  CHECK(!parseOptions({"--json", "--", "cmd"}).error.empty() && parseOptions({"--json=--", "--", "cmd"}).json == "--");
  CHECK(parseOptions({"--help"}).help && parseOptions({"-h"}).help && parseOptions({"--version"}).version && !o.help && !o.version);
  CHECK(parseOptions({"cmd", "--strict"}).watch.command.size() == 2);
}

static bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

static std::string texts(const std::string& line, const std::string& file) {
  bool inBlock = false;
  std::string all;
  for (auto& n : namesIn(line, file, inBlock)) all += (n.why ? "#" : "") + n.text + "\n";
  return "\n" + all;
}
static bool reads(const std::string& line, const std::string& file, const std::string& name) {
  return texts(line, file).find("\n" + name + "\n") != std::string::npos;
}

static void namesInLines() {
  CHECK(reads("load('it''s') load(\"a b/Hero.png\")", "x.py", "a b/Hero.png"));
  CHECK(reads("it's `Hero.png`, isn't it", "x.md", "#Hero.png"));
  CHECK(reads("os.path.join(\"Assets\", 'x', \"Hero.png\")", "x.py", "Assets") && reads("join('Assets', 'Hero.png')", "x.js", "Assets/Hero.png"));
  CHECK(reads("Path('Assets') / 'Hero.png'", "x.py", "Assets/Hero.png") && reads("dir = \"Assets/\" .. \"Hero.png\"", "x.lua", "Assets/Hero.png"));
  CHECK(!reads("Project(\"{1}\") = \"Tool\", \"Tool\\Tool.csproj\"", "x.sln", "Tool/Tool\\Tool.csproj"));
  CHECK(!reads("list = ['a', 'Hero.png']", "x.py", "a/Hero.png"));
  CHECK(reads("skin=image:Hero.png", "x.cfg", "Hero.png") == false && reads("x(\"image:Hero.png\")", "x.lua", "Hero.png"));
  // no quotes
  CHECK(reads("map_Kd Wood.png", "x.mtl", "Wood.png") && reads("door = my door.png", "x.ini", "my door.png") && reads("- img: Hero.png", "x.yml", "Hero.png"));
  CHECK(reads("Hero.png", "x.txt", "Hero.png") && !reads("see Hero.png there", "x.txt", "Hero.png"));
  CHECK(reads("![a](img/Hero.png \"title\")", "x.md", "img/Hero.png") && reads("a{b:url(img/Hero.png)}", "x.css", "img/Hero.png"));
  CHECK(reads("local P = require(\"Lib.Player\")", "x.lua", "Lib/Player.lua") && reads("require 'Lib.Player'", "x.lua", "Lib/Player/init.lua"));
  // comments
  CHECK(reads("x = 'a#b' # 'Hero.png'", "x.py", "#Hero.png") && reads("x = '#'; y = 'Hero.png'", "x.py", "Hero.png"));
  CHECK(reads("load(\"Hero.png\"); // \"Tree.png\"", "x.cpp", "Hero.png") && reads("load(\"Hero.png\"); // \"Tree.png\"", "x.cpp", "#Tree.png"));
  CHECK(reads("a(\"http://x\", \"Hero.png\")", "x.js", "Hero.png") && reads("REM \"Hero.png\"", "x.bat", "#Hero.png"));
  bool regex = false;
  namesIn("x.replace(/\\/*$/, '')", "x.js", regex);
  CHECK(!regex);
  bool inBlock = false;
  namesIn("/* one", "x.cpp", inBlock);
  CHECK(inBlock);
  auto two = namesIn("\"a.png\" */ \"b.png\"", "x.cpp", inBlock);
  CHECK(!inBlock && std::any_of(two.begin(), two.end(), [](auto& n) { return n.text == "a.png" && n.why; }) &&
        std::any_of(two.begin(), two.end(), [](auto& n) { return n.text == "b.png" && !n.why; }));
}

static void write(const std::string& rel, const std::string& text) {
  fs::create_directories((gRoot / rel).parent_path());
  std::ofstream(gRoot / rel, std::ios::binary) << text;
}

static void reading() {
  const std::string root = toUtf8(gRoot) + "/read";
  auto look = [&](std::vector<std::string> ignore = {}) { return readProject(root, ignore); };
  auto found = [&](const ReadResult& r, const std::string& name) -> const Written* {
    for (auto& w : r.findings) if (w.name == name) return &w;
    return nullptr;
  };
  // what a file says, and which wrong name comes out of it
  auto says = [&](const std::string& file, const std::string& text, std::vector<std::string> names) {
    write("read/" + file, text);
    auto r = look();
    bool ok = r.findings.size() == names.size();
    for (auto& n : names) ok &= found(r, n) != nullptr;
    if (!ok) { std::printf("%s: %s\n", file.c_str(), text.c_str()); for (auto& w : r.findings) std::printf("  %s\n", w.name.c_str()); }
    fs::remove(gRoot / "read" / file);
    return ok;
  };
  for (auto f : {"assets/hero.png", "assets/Door.png", "other/tree.png", "src/config.h", "src/deep/x", "other.deep/x", "lib/player.lua", "lib/box/init.lua", "lib/Box.lua", "data/deep/list.csv", "Main.java"})
    write(std::string("read/") + f, "");
  CHECK(look().findings.empty() && look().files == 11 && look().names == 0);

  CHECK(says("game.py", "load('assets/Hero.png')", {"assets/Hero.png"}));
  CHECK(says("game.py", "load('assets/hero.png'); load('assets/none.png'); load('hero.png')", {}));
  CHECK(says("game.py", "load('Hero.png')", {"Hero.png"}) && says("game.py", "load('Assets/hero.png')", {"Assets/hero.png"}));
  CHECK(says("game.py", "load(join('assets', 'Hero.png'))", {"Hero.png"}) && says("game.py", "load(join('Assets', 'hero.png'))", {"Assets/hero.png"}));
  CHECK(says("game.cs", "Load(\"assets\\\\Hero.png\"); Load(@\"assets\\door.png\")", {"assets/Hero.png", "assets/door.png"}));
  CHECK(says("a.html", "<img src=\"./assets/Hero.png?v=2\"><a href='/assets/door.png#x'>", {"assets/Hero.png", "assets/door.png"}));
  CHECK(says("a.js", "f(`${base}/assets/Hero.png`, '@/other/Tree.png', `img/${x}.png`)", {"assets/Hero.png", "other/Tree.png"}));
  CHECK(says("a.gd", "load(\"res://assets/Hero.png\")", {"assets/Hero.png"}));
  CHECK(says("a.md", "https://x.org/assets/Hero.png \"https://x.org/assets/Hero.png\" ![x](https://x.org/Hero.png)", {}));
  CHECK(says("a.txt", "C:\\assets\\Hero.png\n\\\\server\\assets\\Hero.png\n~/assets/Hero.png\n//x.org/Hero.png", {}));
  CHECK(says("a.txt", "assets/*.PNG\nassets/Hero\nassets/Hero.png2\nxassets/Hero.png", {}));
  CHECK(says("src/deep/a.pas", "f('Config.h')", {}) && says("src/deep/a.pas", "f('main.java')", {"main.java"}));
  // source code has to be where the name leads
  CHECK(says("other/a.c", "#include \"Config.h\"", {"Config.h"}) && says("src/deep/a.c", "#include \"Config.h\"", {"Config.h"}) && says("other/a.c", "f(\"Config.h\")", {}) && says("src/a.c", "f(\"Config.h\")", {"Config.h"}));
  CHECK(says("src/deep/a.c", "f(\"../Config.h\")", {"Config.h"}) && says("a.kt", "f(\"main.java\")", {"main.java"}) && says("src/a.kt", "f(\"main.java\")", {"main.java"}));
  CHECK(says("src/deep/a.kt", "f(\"Lib/player.lua\")", {"Lib/player.lua"}) && says("other/a.kt", "f(\"Player.lua\")", {}));
  CHECK(says("src/a.py", "f(\"Deep/list.csv\", \"List.csv\")", {"Deep/list.csv"}));
  CHECK(says("main.lua", "require('Lib.player') require 'lib.Player' require('lib.player')", {"Lib/player.lua", "lib/Player.lua"}));
  CHECK(says("main.lua", "require('lib.box')", {}));   // init.lua is right, Box.lua does not matter

  // folders that build tools shorten, addresses of WPF, lists for pip
  CHECK(says("a.js", "import x from '@other/Tree.png'; import z from '~/other/Tree.png'", {"Tree.png"}));
  CHECK(says("a.js", "import x from '@scope/Tree.png'", {"Tree.png"}) && says("a.js", "import x from '@scope/tree.png'", {}));
  CHECK(says("a.js", "import x from '@types/Config.h'", {}));
  // WPF finds its resources in any case and runs on Windows only. Avalonia does neither.
  CHECK(says("a.xaml", "<Image Source=\"pack://application:,,,/assets/Hero.png\"/>", {}) && says("a.axaml", "<Image Source=\"avares://Tool/assets/Hero.png\"/>", {"assets/Hero.png"}));
  write("read/reqs/base.txt", "");
  CHECK(says("reqs/dev.txt", "-r Base.txt\n--constraint=Base.txt", {"Base.txt"}) && says("dev.txt", "-r reqs/Base.txt # x", {"reqs/Base.txt"}) && says("dev.txt", "use -r Base.txt", {}));
  fs::remove_all(gRoot / "read/reqs");
  // running text in a .txt file
  write("read/a.txt", "This part has the files, src/Config.h, that nobody needs any more.\n");
  CHECK(look().findings.size() == 1 && look().findings[0].note());
  fs::remove(gRoot / "read/a.txt");
  CHECK(says("a.txt", "door, assets/Hero.png, 3, 4", {"assets/Hero.png"}));

  // notes: nothing opens a file under that name there
  auto note = [&](const std::string& file, const std::string& text, const std::string& why) {
    write("read/" + file, text);
    auto r = look();
    fs::remove(gRoot / "read" / file);
    return r.findings.size() == 1 && r.findings[0].note() && r.findings[0].places[0].why == why && codeOf(r, false) == kClean;
  };
  CHECK(note("a.md", "The file `assets/Hero.png` is new", "only in the text of a document") && says("a.md", "[x](assets/Hero.png)", {"assets/Hero.png"}));
  CHECK(!note("a.md", "<img src=\"assets/Hero.png\">", "only in the text of a document"));
  CHECK(note("a.py", "if name.lower().endswith('Hero.png'):", "the line turns letters or compares without them"));
  CHECK(note("tests/a.c", "open(\"Src/config.h\")", "only in a test") && note("a_test.go", "open(\"assets/Hero.png\")", "only in a test"));
  CHECK(note("a.xml", "<file name=\"Assets/Hero.png\" source=\"assets/hero.png\"/>", "the right name is on the same line"));
  CHECK(note("me.deck", "name:\"Me.deck\"", "a file that names itself"));
  CHECK(says("a.cs", "Name(\"Other.Deep\")", {}));

  // the same name in several places
  write("read/a.py", "\n'assets/Hero.png'\n# 'assets/Hero.png'\n");
  write("read/b.py", "# 'assets/Hero.png' and 'Tree.png'\r\n'assets/Hero.png'\r\n");
  auto r = look();
  auto hero = found(r, "assets/Hero.png"), tree = found(r, "Tree.png");
  CHECK(r.findings.size() == 2 && hero && tree && !hero->note() && tree->note() && hero->places.size() == 4 && hero->real == "assets/hero.png");
  CHECK(hero && hero->places[0].file == "a.py" && hero->places[0].line == 2 && !hero->places[0].why && hero->places[1].why && hero->places[3].line == 2);
  CHECK(codeOf(r, false) == kMismatch && &r.findings[0] == hero);
  CHECK(has(asText(r, false), "in         a.py:2, a.py:3, b.py:1 and 1 more line") && has(asText(r, false), "only in a comment"));
  CHECK(has(asJson(r, false), "\"written\": \"assets/Hero.png\"") && has(asJson(r, false), "{\"file\": \"a.py\", \"line\": 3, \"why\": \"only in a comment\"}"));
  CHECK(has(asAnnotations(r, false), "::error file=a.py,line=2,title=") && !has(asAnnotations(r, false), "Tree") && has(asAnnotations(r, true), "Tree"));
  CHECK(has(asSummary(r, false), "1 name is written") && has(asSummary(r, true), "2 names are written"));
  r = look({"b.py"});
  CHECK(r.findings.size() == 1 && r.files == 12);
  r = look({"assets/*"});
  CHECK(r.findings.size() == 1 && r.ignored == 4 && codeOf(r, false) == kClean && codeOf(r, true) == kMismatch);
  fs::remove(gRoot / "read/a.py"), fs::remove(gRoot / "read/b.py");

  // two files would fit, and one that fits exactly ends the matter
  write("read/more/hero.png", "");
  write("read/a.py", "'Hero.png'");
  r = look();
  CHECK(r.findings.size() == 1 && r.findings[0].others == 1 && r.findings[0].real == "more/hero.png");
  write("read/more/deep/x", "");
  fs::remove(gRoot / "read/more/hero.png"), fs::remove(gRoot / "read/a.py");

  // what is not read
  for (auto dir : {".git", "node_modules", ".venv"}) write(std::string("read/") + dir + "/a.py", "'assets/Hero.png'");
  write("read/a.bin", std::string("'assets/Hero.png'\0", 18));
  CHECK(look().findings.empty() && look().failed.empty() && look().large == 0);
  write("read/big.txt", std::string((8u << 20) + 1, 'x') + "\n'assets/Hero.png'");
  CHECK(look().findings.empty() && look().large == 1 && codeOf(look(), false) == kClean && has(asText(look(), false), "left out 1 text file over 8 MB"));
  fs::remove(gRoot / "read/big.txt");
  // UTF-16 with its mark
  write("read/a.rc", std::string("\xff\xfe'\0H\0e\0r\0o\0.\0p\0n\0g\0'\0", 22));
  CHECK(look().findings.size() == 1);
  fs::remove(gRoot / "read/a.rc");
  // files of one long line
  auto repeated = [](const std::string& part) {
    std::string s;
    while (s.size() < 4000000) s += part;
    return s;
  };
  for (std::string part : {"\"a\" + /* */ '", "\"a\",", "\"assets/Hero.png\",", "[a](", "require('", "'a' .. ", "\"x/y/", "((((", "\\", "a/../", "//", "<!--"}) {
    for (auto file : {"read/long.js", "read/long.json", "read/long.lua", "read/long.md"}) {
      write(file, repeated(part));
      auto begin = std::chrono::steady_clock::now();
      look();
      auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
      CHECK(took < 20000);
      if (took >= 20000) std::printf("%s %s: %d ms\n", file, part.c_str(), (int)took);
      fs::remove(gRoot / file);
    }
  }
  auto none = readProject(root + "/none", {});
  CHECK(none.failed.size() == 1 && codeOf(none, false) == kIncomplete);
  // names cannot steer GitHub or the terminal
  ReadResult bad;
  bad.files = 1;
  bad.findings.push_back({"a\n::error::b", "a%0A", 0, {{"x,line=9:\n::warning::y", 1}}});
  CHECK(!has(asAnnotations(bad, false), "\n::error::b") && !has(asAnnotations(bad, false), "\n::warning") && has(asAnnotations(bad, false), "file=x%2Cline=9%3A"));
  CHECK(!has(asText(bad, false), "\n::"));
  fs::remove_all(gRoot / "read");
}

static void setVariable(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

static void patches() {
  // The settings of whoever runs the tests stay out.
  setVariable("GIT_CONFIG_NOSYSTEM", "1");
  setVariable("GIT_CONFIG_GLOBAL", toUtf8(gRoot / "none"));
  setVariable("XDG_CONFIG_HOME", toUtf8(gRoot / "none"));
  const std::string root = toUtf8(gRoot) + "/patch";
  for (auto f : {"assets/hero.png", "one/tree.png", "two/TREE.png", "same/door.png", "more/door.png", "lib/player.lua"}) write(std::string("patch/") + f, "");
  auto patch = [&](const std::string& file, const std::string& text) {
    write("patch/" + file, text);
    auto r = readProject(root, {}, true);
    fs::remove(gRoot / "patch" / file);
    return r;
  };
  // The text after the correction, for a file of at most four lines, and "" when there is none.
  auto after = [&](const std::string& file, const std::string& text) {
    const std::string p = patch(file, text).patch;
    std::string out;
    bool kept = false;
    for (size_t i = 0; i < p.size();) {
      size_t to = p.find('\n', i) + 1;
      if (p[i] == '\\' && kept) out.pop_back();
      kept = (p[i] == '+' && p.compare(i, 4, "+++ ") != 0) || p[i] == ' ';
      if (kept) out += p.substr(i + 1, to - i - 1);
      i = to;
    }
    return out;
  };
  auto r = patch("a.py", "1\n2\n3\n4\nload('Assets/Hero.png')\n6");
  CHECK(r.patch == "--- a/a.py\n+++ b/a.py\n@@ -2,5 +2,5 @@\n 2\n 3\n 4\n-load('Assets/Hero.png')\n+load('assets/hero.png')\n 6\n\\ No newline at end of file\n");
  CHECK(r.patchedNames == 1 && r.patchedFiles == 1 && r.findings[0].places[0].patched && has(asJson(r, false, true), "\"line\": 5, \"in_patch\": true"));
  CHECK(has(asText(r, false, "x.patch"), "corrections of 1 name in 1 file are in x.patch") && !has(asText(r, false, "x.patch"), "not in the patch") && !has(asText(r, false), " are in "));
  CHECK(has(asSummary(r, false, true), "The corrections of 1 name in 1 file are in the patch.") && !has(asJson(r, false), "in_patch"));
  write("patch/a.py", "'Assets/Hero.png'");
  CHECK(readProject(root, {}).patch.empty());   // nobody asked
  fs::remove(gRoot / "patch/a.py");
  // changes that are up to six lines apart share a part, others do not
  CHECK(has(patch("a.py", "'Hero.png'\n2\n3\n4\n5\n6\n'Hero.png'\n").patch, "@@ -1,7 +1,7 @@"));
  auto apart = patch("a.py", "'Hero.png'\n2\n3\n4\n5\n6\n7\n8\n'Hero.png'\n").patch;
  CHECK(has(apart, "@@ -1,4 +1,4 @@") && has(apart, "@@ -6,4 +6,4 @@"));

  CHECK(after("a.py", "a\r\n'Hero.png'\r\nb") == "a\r\n'hero.png'\r\nb");
  CHECK(after("a.py", "\xef\xbb\xbf\xe9 'Assets/Hero.png', 'assets/HERO.png', 'Hero.png'") == "\xef\xbb\xbf\xe9 'assets/hero.png', 'assets/hero.png', 'hero.png'");
  CHECK(after("a.py", "join( 'Assets' , \"Hero.png\" )") == "join( 'Assets' , \"hero.png\" )");   // two kinds of quotes are not joined
  CHECK(after("a.py", "join( ' Assets' , 'Hero.png ' ) 'Assets'") == "join( ' assets' , 'hero.png ' ) 'Assets'");
  CHECK(after("a.cs", "f(\"..\\\\Assets\\\\Hero.png\", @\"Assets\\Hero.png\")") == "f(\"..\\\\assets\\\\hero.png\", @\"assets\\hero.png\")");
  CHECK(after("a.gd", "f(\"res://Assets/./x/../Hero.png?Hero.png\", \"image:Hero.png\")") == "f(\"res://assets/./x/../hero.png?Hero.png\", \"image:hero.png\")");
  CHECK(after("a.lua", "require('Lib.Player')") == "require('lib.player')");
  CHECK(after("a.md", "`Hero.png` [x](Assets/Hero.png)") == "`Hero.png` [x](assets/hero.png)");
  CHECK(after("a.py", "'Hero.png' # 'Hero.png'") == "'hero.png' # 'Hero.png'");
  CHECK(after("a.py", "'Same/Door.png'") == "'same/door.png'" && after("a.py", "'Door.png'") == "'door.png'");   // both are called door.png
  CHECK(after("tests/a.py", "'Hero.png'").empty() && after("a.py", "'hero.png'").empty());
  // UTF-16 in both orders, with letters of one, two and three bytes in UTF-8 in front. One of them has the byte of a line end.
  for (bool little : {true, false}) {
    auto wide = [&](const std::u16string& s) {
      std::string out;
      for (char16_t c : u"\ufeff" + s) { char low = (char)(c & 255), high = (char)(c >> 8); out += little ? low : high; out += little ? high : low; }
      return out;
    };
    CHECK(after("a.py", wide(u"\u00e9\u010a\u6f22 'Assets/Hero.png'")) == wide(u"\u00e9\u010a\u6f22 'assets/hero.png'"));
  }
  // left out, and the report says why
  r = patch("a.py", "'Tree.png' 'Hero.png'");
  CHECK(r.findings.size() == 2 && r.patchedNames == 1 && has(asText(r, false, "p"), "not in the patch, because the files that fit are spelled in more than one way") && has(asJson(r, false, true), "\"in_patch\": false"));
  r = patch("a.py", "'Tree.png'");
  CHECK(r.patch.empty() && has(asText(r, false, "p"), "there is nothing to correct in p") && has(asSummary(r, false, true), "Patch: there is nothing to correct"));
  // names of the text files as git reads them
  CHECK(has(patch("a b/c.py", "'Hero.png'").patch, "--- a/a b/c.py\t\n+++ b/a b/c.py\t\n"));
#ifndef _WIN32
  CHECK(has(patch("a\"\n\\.py", "'Hero.png'").patch, "--- \"a/a\\\"\\012\\\\.py\"\n"));
#endif
  // what we wrote ourselves is not read
  CHECK(patch("old.patch", kPatchStart + " \n-'Hero.png'\n").files == 6 && patch("old.json", asJson(r, false)).files == 6 && patch("other.json", "{\n  \"version\": \"1\", \"x\": \"Hero.png\"}").findings.size() == 1);
  // git settings that make "git apply" do more, or refuse. We read them, git is not started.
  write("patch/.git/HEAD", "x");
  write("patch/.git/config", "[core]\n\tautocrlf = true ; x\n");
  r = patch("a.py", "'Hero.png'\n");
  CHECK(r.gitNotes.size() == 1 && has(asText(r, false, "p"), "core.autocrlf or eol gives Windows line ends to 1 file") && has(asJson(r, false, true), "core.autocrlf or eol"));
  CHECK(patch("a.py", "'Hero.png'\r\n").gitNotes.empty() && patch("a.py", "'hero.png'\n").gitNotes.empty());
  write("patch/.git/config", "[core]\n\tautocrlf = input\n[other]\n autocrlf = true\n");
  CHECK(patch("a.py", "'Hero.png'\n").gitNotes.empty());
  write("patch/.gitattributes", "# x\n*.py text eol=crlf\n*.rc working-tree-encoding=UTF-16LE-BOM eol=lf\nsub/*.rc -working-tree-encoding\n");
  CHECK(patch("a.py", "'Hero.png'\n").gitNotes.size() == 1 && patch("a.js", "'Hero.png'\n").gitNotes.empty() && patch("sub/a.py", "a\r\n'Hero.png'\n").gitNotes.size() == 1);
  // git would refuse the whole patch because of this file, so it is not in there
  const std::string wide("\xff\xfe'\0H\0e\0r\0o\0.\0p\0n\0g\0'\0", 22);
  r = patch("a.rc", wide);
  CHECK(r.patch.empty() && !r.patchedNames && !r.findings[0].places[0].patched && r.gitNotes.size() == 1 && has(r.gitNotes[0], "working-tree-encoding") && has(r.gitNotes[0], "a.rc"));
  CHECK(!patch("sub/a.rc", wide).patch.empty());
  write("patch/sub/.gitattributes", "*.rc working-tree-encoding=UTF-16\n");
  CHECK(patch("sub/a.rc", wide).patch.empty());
  // Each of these was wrong before we compared the rules with git itself.
  auto notes = [&](const std::string& settings, const std::string& attributes, const std::string& text = "'Hero.png'\n") {
    write("patch/.git/config", settings);
    write("patch/.gitattributes", attributes);
    std::string all;
    for (auto& n : patch("sub/deep/a.py", text).gitNotes) all += n.substr(0, n.find(" when")) + ";";
    return all;
  };
  fs::remove(gRoot / "patch/sub/.gitattributes");
  const std::string encoding = "not in the patch because of working-tree-encoding, git might refuse all of it: sub/deep/a.py;", windows = "core.autocrlf or eol gives Windows line ends to 1 file;";
  for (auto pattern : {"*.[Pp]y", "sub/**/a.py", "**/a.py", "\"\\141.py\"", "sub/deep/?.py", "/sub/*/a.py"}) CHECK(notes("", std::string(pattern) + " working-tree-encoding=UTF-16\n") == encoding);
  for (auto pattern : {"sub/*.py", "sub/**.py", "!a.py", "a.py/", "[a.py", "*.[!p]y", "x/**/a.py"}) CHECK(notes("", std::string(pattern) + " working-tree-encoding=UTF-16\n").empty());
  CHECK(notes("", "*.py working-tree-encoding=UTF8\n").empty() && notes("", "[attr]wide working-tree-encoding=UTF-16\n*.py wide\n") == encoding);
  CHECK(notes("[core]\nignorecase\n", "A.PY working-tree-encoding=UTF-16\n") == encoding && notes("", "A.PY working-tree-encoding=UTF-16\n").empty());
  const std::string up = "[filter \"up\"]\n\tclean = tr a-z \\\n A-Z\n";
  CHECK(has(notes(up, "*.py filter=up\n"), "because of a filter") && notes("", "*.py filter=up\n").empty() && notes(up, "*.py filter=down\n").empty());
  CHECK(has(notes("", "*.py ident\n", "'Hero.png' $Id: 1 $\n"), "because of the attribute ident") && notes("[core]\neol=lf\n", "*.py ident\n").empty());
  CHECK(notes("[core]\n autocrlf = \"in\"put # x\n eol = crlf\n", "* text\n").empty() && notes("[core]\neol=CRLF\n", "* crlf\n") == windows && notes("[core]\neol=lf\n", "* text=auto\n").empty());
  CHECK(notes("[include]\npath = ../extra\n", "").empty());
  write("patch/extra", "[core]\r\n\tautocrlf\r\n");
  CHECK(notes("[include]\npath = ../extra\n", "") == windows && notes("[core]\nautocrlf\n[core \"x\"]\nautocrlf = false\n", "") == windows);
  fs::remove(gRoot / "patch/extra");
  // the only line with a Windows end is far away from the correction, so git takes it for a line of its own
  CHECK(notes("", "* text eol=lf\n", "'Hero.png'\n2\n3\n4\n5\r\n") == "core.autocrlf or eol gives Unix line ends to 1 file;" && notes("", "* text eol=lf\n", "'Hero.png'\n2\n3\n4\r\n").empty());
  // a worktree, where .git is a file, and an empty folder of that name, which git passes by
  fs::remove(gRoot / "patch/.gitattributes");
  fs::remove(gRoot / "patch/.git/HEAD");
  CHECK(notes("[core]\nautocrlf\n", "").empty());
  fs::remove_all(gRoot / "patch/.git");
  write("patch/.git", "gitdir: ../store/worktrees/patch\n");
  write("store/worktrees/patch/HEAD", "x");
  write("store/worktrees/patch/commondir", "../..\n");
  write("store/config", "[core]\nautocrlf = yes\n");
  write("patch/.gitattributes", "");
  CHECK(patch("a.py", "'Hero.png'\n").gitNotes.size() == 1);
  fs::remove_all(gRoot / "store");
  fs::remove_all(gRoot / "patch");
}

// Which texts keep a file from getting a new name.
static void namedFiles() {
  for (auto f : {"assets/Hero.png", "assets/Drop_1.ogg", "assets/Drop_2.ogg", "other/Tree.png", "assets/Tree.png", "Door.tar.gz"}) write(std::string("named/") + f, "");
  auto keeps = [&](const std::string& file, const std::string& text, const std::string& path, const std::string& wanted) {
    write("named/" + file, text);
    auto r = namedInTexts(toUtf8(gRoot) + "/named", {{path, wanted}});
    fs::remove(gRoot / "named" / file);
    return r.places.count(path) ? r.places[path].line : 0;
  };
  auto hero = [&](const std::string& file, const std::string& text) { return keeps(file, text, "assets/Hero.png", "assets/hero.png"); };
  CHECK(hero("a.py", "\n'assets/Hero.png'") == 2 && hero("a.py", "'Hero.png'") && hero("a.py", "'Hero'") && hero("a.cs", "\"..\\\\Hero.png\"") && hero("tests/a.py", "'Hero.png'"));
  CHECK(hero("a.py", "f('Hero.png'.lower())") && hero("a.json", "{\"Hero\": 1}") && hero("a.csv", "1,Hero,2") && hero("a.md", "[x](assets/Hero.png)"));
  CHECK(!hero("a.py", "'hero.png'") && !hero("a.py", "'Heroes'") && !hero("a.py", "# 'Hero.png'") && !hero("a.md", "The Hero.png is nice.") && !hero("a.py", "class Hero: pass") && !hero("a.py", "'He'"));
  auto drop = [&](const std::string& text) { return keeps("a.py", text, "assets/Drop_1.ogg", "assets/drop_1.ogg"); };
  CHECK(drop("f'assets/Drop_{n}.ogg'") && drop("'Drop_%d.ogg'") && drop("'Drop_' + n") && drop("'Drop' + '_'"));
  CHECK(!drop("f'assets/drop_{n}.ogg'") && !drop("'Dr'") && !drop("'Dro'") && !drop("'Drop_2.ogg'") && !drop("f'{n}.ogg'"));
  // a name with its folder means the file there
  auto tree = [&](const std::string& text) { return keeps("a.py", text, "assets/Tree.png", "assets/tree.png"); };
  CHECK(tree("'Tree.png'") && tree("'assets/Tree.png'") && tree("'none/Tree.png'") && !tree("'other/Tree.png'") && !tree("'../other/Tree.png'"));
  CHECK(keeps("a.py", "'Door'", "Door.tar.gz", "door.tar.gz") && keeps("a.py", "'Door.tar'", "Door.tar.gz", "door.tar.gz"));
  // names without quotes, in kinds of files that we know nothing about
  CHECK(hero("one.level", "10 20 Hero.png") && hero("one.level", "x\nassets/Hero.png;1") == 2 && hero(".gitattributes", "Hero.png -text") && hero("a.sh", "cp assets/Hero.png x"));
  CHECK(!hero("one.level", "MyHero.png Hero.png.bak Hero.pngs") && !hero("one.level", "hero.png") && !hero("a.sh", "# assets/Hero.png") && !hero("a.rst", "See Hero.png there."));
  CHECK(!keeps("one.level", "1 other/Tree.png", "assets/Tree.png", "assets/tree.png"));
#ifndef _WIN32
  fs::create_symlink("assets/Hero.png", gRoot / "named/icon.png");
  CHECK(namedInTexts(toUtf8(gRoot) + "/named", {{"assets/Hero.png", "assets/hero.png"}}).places.count("assets/Hero.png"));
  fs::remove(gRoot / "named/icon.png");
#endif
  // the text is in UTF-16, and what we wrote ourselves does not count
  CHECK(hero("a.rc", std::string("\xff\xfe'\0H\0e\0r\0o\0'\0", 14)) && !hero("old.patch", kPatchStart + "\n'Hero.png'"));
  auto stays = [&](const std::string& file, const std::string& text, const std::string& path, const std::string& wanted) {
    write("named/" + file, text);
    write("named/" + path, "x");
    const bool found = namedInTexts(toUtf8(gRoot) + "/named", {{path, wanted}}).places.count(path) > 0;
    fs::remove(gRoot / "named" / file);
    return found;
  };
  // a folder that the program fills in
  CHECK(drop("f'{ASSETS}/Drop_{i}.ogg'") && drop("'%s/Drop_%d.ogg'") && drop("`${dir}/Drop_${a[i]}.ogg`") && drop("f'{dir}/Drop_{i/2}.ogg'") && !drop("f'{dir}/drop_{i}.ogg'"));
  CHECK(hero("a.py", "f'{dir}/Hero' + e") && hero("a.sh", "play $DIR/Hero") && hero("a.bat", "copy %DIR%\\Hero x") && !hero("a.py", "f'{dir}/hero'"));
  // search patterns, and a command in one string
  CHECK(drop("'Drop_*.ogg'") && drop("'Drop_?.ogg'") && drop("'Drop_[0-9].ogg'") && drop("r'Drop_\\d+\\.ogg'") && drop("r'Drop_(.*)'") && drop("'Drop_<n>'") && drop("\"Drop_\\(i).ogg\""));
  CHECK(!drop("'*.ogg'") && !drop("'*_1.ogg'") && !drop("'D{a}'") && drop("'play Drop_%d.ogg now'") && !drop("'Drop it'"));
  // one line of --read: 2 is a mismatch, 1 a note
  auto line = [&](const std::string& file, const std::string& text) {
    fs::create_directories((gRoot / "line" / file).parent_path());
    write("line/img/hero.png", "x");
    write("line/" + file, text);
    const ReadResult r = readProject(toUtf8(gRoot) + "/line", {}, true);
    fs::remove_all(gRoot / "line");
    const int kind = r.findings.size() != 1 ? 0 : r.findings[0].note() ? 1 : 2;
    return kind == 2 && !has(r.patch, "img/hero.png") ? 3 : kind;
  };
  // "latest" is no test, and "flower(" makes no small letters
  for (const char* file : {"latest/a.html", "contest/a.py", "Contests/a.py", "testimonials.html", "a/testament.py"}) CHECK(line(file, "load('img/Hero.png')") == 2);
  for (const char* file : {"test/a.py", "Tests/a.py", "UnitTests/a.cs", "test_a.py", "a_test.go", "testing/a.py", "x/spec/a.rb", "a.test.js", "tests.py"}) CHECK(line(file, "load('img/Hero.png')") == 1);
  for (const char* text : {"draw_flower('img/Hero.png')", "follower('img/Hero.png')", "supper('img/Hero.png')"}) CHECK(line("a.py", text) == 2);
  for (const char* text : {"'img/Hero.png'.lower()", "lower('img/Hero.png')", "x.toLower('img/Hero.png')", "makeLower('img/Hero.png')", "strtoupper('img/Hero.png')", "'img/Hero.png'.toLowerCase()", "'img/Hero.png'.ToUpperInvariant()", "'img/Hero.png'.to_lowercase()"}) CHECK(line("a.py", text) == 1);
  // without quotes
  CHECK(line("a.html", "<img src=img/Hero.png>") == 2 && line("a.html", "<a class=x href=img/Hero.png id=y>") == 2 && line("a.html", "<!-- <img src=img/Hero.png> -->") == 1);
  CHECK(line("a.md", "[x]: img/Hero.png") == 2 && line("a.md", "[x]: <img/Hero.png> 'title'") == 2 && line("a.md", "see [x] img/Hero.png") == 0);
  CHECK(line("a.yml", "x: img/Hero.png # y") == 2 && line("a.toml", "x = 'img/Hero.png' # y") == 2 && line("a.yml", "# img/Hero.png") != 2);
  // what other languages put into a name
  for (auto text : {"'Drop_%(n)s.ogg' % d", "'Drop_%(n)02d.ogg' % d", "'Drop_%zu.ogg'", "'Drop_%hhu.ogg'", "'Drop_%I64d.ogg'", "'Drop_%*d.ogg'", "'Drop_%1$d.ogg'", "'Drop_%2$02d.ogg'", "'Drop_%1_x%2.ogg'", "'Drop_@N@.ogg'", "'Drop_@n.ogg'",
                    "'Drop_@(n).ogg'", "'Drop_@{[$n]}.ogg'", "'Drop_!n!.ogg'", "'Drop_[0-9]+.ogg'", "r'Drop_[0-9]+\\.ogg'", "r'^Drop_.*\\.ogg$'", "r'Drop_.+\\.ogg'", "r'Drop_.\\.ogg'", "r'Drop_[^.]+'", "r'Drop_[0-9]{2,3}\\.ogg'", "'/^Drop_\\d+\\.ogg$/i'"}) {
    std::string small = text;
    small[small.find("Drop")] = 'd';
    const bool second = has(text, "%2.ogg");   // for Drop_1_x2.ogg
    auto there = [&](const std::string& t) { return second ? stays("a.py", t, "Drop_1_x2.ogg", "drop_1_x2.ogg") : drop(t); };
    if (!there(text) || there(small)) { CHECK(false); std::printf("%s\n", text); }
  }
  CHECK(stays("a.js", "s.match(/^Drop_\\d+\\.ogg$/)", "Drop_1.ogg", "drop_1.ogg") && !stays("a.js", "s.match(/^drop_\\d+\\.ogg$/)", "Drop_1.ogg", "drop_1.ogg") && !stays("a.js", "a = b / Drop_1 / c", "Drop_12.ogg", "drop_12.ogg"));
  // lists without quotes
  CHECK(stays("MANIFEST.in", "recursive-include snd Drop_*.ogg", "Drop_1.ogg", "drop_1.ogg") && stays("Dockerfile", "COPY snd/Drop_?.ogg /x/", "Drop_1.ogg", "drop_1.ogg") && stays("a.sh", "cp Drop_@(1|2).ogg x", "Drop_1.ogg", "drop_1.ogg"));
  CHECK(stays(".npmignore", "!snd/Drop_*.ogg", "Drop_1.ogg", "drop_1.ogg") && hero("a.pl", "@x = qw(Tree Hero);") && hero("a.rb", "%w[Hero Tree].each") && hero("a.rb", "x = %w[\n  Tree\n  Hero\n]") == 3 && !hero("a.rb", "%w[hero Tree]; say(Hero)"));
  CHECK(hero("a.tex", "\\bibliography{one,Hero}") && hero("a.tex", "\\bibliography{one, Hero, two}") && hero("a.tex", "\\input Hero") && !hero("a.tex", "\\bibliography{one,hero}"));
  // a number or a new word starts without a sign between them
  auto level = [&](const std::string& text) { return stays("a.py", text, "Level1.png", "level1.png"); };
  CHECK(level("'Level' + str(n)") && level("f'L{x}1.png'") && stays("a.py", "f'W{piece}.png'", "WP.png", "wP.png") && stays("a.py", "f'lvl{x}P{n}.png'", "lvl1P2.png", "lvl1p2.png") && !level("'Leve'") && !level("'Levels'") && !level("'level' + n"));
  CHECK(stays("a.py", "'Hero' + 'Big.png'", "HeroBig.png", "heroBig.png") && stays("a.py", "f'P{n}.png'", "P1.png", "p1.png"));
  // the end of a name
  auto big = [&](const std::string& text) { return stays("a.py", text, "hero_Big.png", "hero_big.png"); };
  CHECK(big("name + '_Big.png'") && big("name + 'Big.png'") && big("f'{name}_Big.png'") && big("f'{name}_Big' + e") && !big("name + '_big.png'") && !big("'ig.png'"));
  CHECK(stays("a.py", "name + '.PNG'", "hero.PNG", "hero.png") && !stays("a.py", "save(x, 'PNG')", "hero.PNG", "hero.png"));
  CHECK(big("a + 'Big' + b") && big("a .. '_Big' .. b") && !big("a + 'big' + b") && !big("say('Big')") && big("'%s%s_Big.png' % v") && drop("'%s/Drop%s%s' % v"));
  CHECK(stays("a.py", "'Up' + n", "Up12.png", "up12.png") && stays("a.py", "f'{dir}/P{n}'", "P12.png", "p12.png") && !stays("a.py", "f'P{n}'", "P12.png", "p12.png"));
  CHECK(stays("a.py", "'Run' + n", "Runtree.png", "runtree.png") && !stays("a.py", "say('Run')", "Runtree.png", "runtree.png") && stays("a.py", "n + ' Fire' + m", "big Fire 1.png", "big fire 1.png"));
  // other ways to write a letter
  CHECK(stays("a.html", "<img src=\"my%20Photo.png\">", "my Photo.png", "my photo.png") && hero("a.js", "x('o/assets%2FHero.png?alt')"));
  CHECK(stays("a.html", "<img src=\"a &amp; B.png\">", "a & B.png", "a & b.png") && stays("a.html", "'a&#32;B&#x2e;png'", "a B.png", "a b.png"));
  CHECK(stays("a.json", "[\"\\u00e9B.png\"]", "\xc3\xa9" "B.png", "\xc3\xa9" "b.png") && stays("a.sh", "cp my\\ Photo.png x", "my Photo.png", "my photo.png"));
  CHECK(hero("a.py", "'a.png\\nHero.png'.split()") && hero("a.json", "[\"assets\\/Hero.png\"]") && !stays("a.html", "<img src=\"my%20photo.png\">", "my Photo.png", "my photo.png"));
  // what only looks like the start of a comment
  CHECK(hero("a.js", "x.replace(/\\/*$/, '');\nload('Hero.png')") == 2 && hero("a.js", "glob(`img/*`);\nload('Hero.png')") == 2 && hero("a.js", "/* x */ load('Hero.png')"));
  CHECK(!hero("a.js", "/* load('Hero.png') */\n/*\n'Hero.png'\n*/") && !hero("a.html", "<b/><!-- Hero.png\n Hero.png -->") && !hero("a.js", "x(); /* 'Hero.png' */"));
  // documents name pictures without quotes, and TeX without their ending
  CHECK(hero("a.rst", ".. image:: assets/Hero.png") && hero("a.adoc", "image::Hero.png[x]") && hero("a.md", "[x]: assets/Hero.png") && hero("a.tex", "\\includegraphics[a]{Hero}"));
  // a word that a longer name begins with. It only counts when something could add the rest.
  auto neco = [&](const std::string& more, const std::string& file = "b.py") {
    write("named/" + file, more);
    const bool found = stays("a.py", "if kind == 'Neco': load('assets/neco_1.wav')", "assets/Neco_1.wav", "assets/neco_1.wav");
    fs::remove(gRoot / "named" / file);
    return found;
  };
  CHECK(!neco("") && !neco("load(DIR + 'neco_1.wav')") && !neco("# '.wav'") && !neco("Copy *.wav.", "b.md") && !neco("*.wav binary", ".gitattributes") && !neco("load('assets/Tree.png')") && !neco("f'{kind}_x'"));
  for (auto more : {"load(kind + '_1.wav')", "load(kind + '_1' + '.wav')", "EXT = 'wav'", "EXT = '.WAV'", "'%s_%d.wav' % x", "f'{kind}_{n}.{e}'", "f'{kind}_{n}'", "load(kind + '_' + n)", "load(kind + '_1')", "sounds[kind + 1]; x + '1'",
                    "for f in os.listdir('assets'): pass", "glob('*')", "''.join([kind, '_1.wav'])", "say('audio/wav')", "x = '$kind.wav'", "names('*.wav')", "r'\\w+\\.wav'"})
    if (!neco(more)) { CHECK(false); std::printf("%s\n", more); }
  CHECK(neco("cp $1.wav x", "b.sh") && neco("copy %1.wav x", "b.bat") && neco("suffix: _1.wav", "b.yml") && neco("a %s.wav", "b.level") && neco("love.filesystem.getDirectoryItems('x')", "b.lua"));
  CHECK(stays("a.py", "if kind == 'Neco': pass", "assets/Neco_1.wav", "assets/neco_1.wav") && stays("a.py", "'Neco' # 'neco_1.wav'", "assets/Neco_1.wav", "assets/neco_1.wav"));   // nobody has the name in full
  CHECK(stays("a.py", "'neco_1.wav'; load('Neco' + n)", "assets/Neco_1.wav", "assets/neco_1.wav") && stays("a.py", "'neco_1.wav'; load('assets/Neco')", "assets/Neco_1.wav", "assets/neco_1.wav") && stays("a.py", "'neco_1.wav'; load('Neco_1')", "assets/Neco_1.wav", "assets/neco_1.wav"));
  CHECK(!neco("global x; self.walk(); WALK = 'w'; os.walks") && neco("for a, b, c in os.walk('x'): pass") && neco("from os import walk") && neco("Path('x').rglob(p)") && neco("Dir['a']", "b.rb") && neco("files = fs.readdirSync(d)", "b.js"));
  CHECK(stays("a.py", "load('E')", "E.png", "e.png") && !stays("a.py", "load('e')", "E.png", "e.png") && !stays("a.py", "load('E')", "Eel.png", "eel.png"));   // a name of one letter
  auto run = [&](const std::string& more) { return stays("a.py", "'Neco'; load('neco_run_1.wav'); " + more, "Neco_run_1.wav", "neco_run_1.wav"); };
  CHECK(!run("a + 'u' + b") && !run("a + 'ru'") && run("a + 'run' + b") && run("a + '_' + b") && run("a + '_ru' + b") && run("a + '_run_' + b") && run("a + '1'") && run("a + 'un_1'"));
  // the word ends in the middle of one of the name
  auto left = [&](const std::string& more) { return stays("a.py", "'BigDoor'; " + more, "BigDoorleft.png", "bigDoorleft.png"); };
  CHECK(left("kind + 'left.png'") && left("kind + 'left' + e") && left("'%sleft.png' % kind") && left("'%s%s.png' % (kind, 'left')") && !left("'%s%s.png' % (kind, 'right')") && !left("'aleft.png'"));
  // files that are no text
  CHECK(stays("scene.blend", std::string("B\0\0//Hero.png\0", 14), "assets/Hero.png", "assets/hero.png") && stays("game.exe", std::string("\0\0H\0e\0r\0o\0.\0p\0n\0g\0", 18), "assets/Hero.png", "assets/hero.png"));
  CHECK(!stays("scene.blend", std::string("B\0\0//hero.png\0", 14), "assets/Hero.png", "assets/hero.png") && !stays("old.zip", std::string("PK\0Hero.png\0", 12), "assets/Hero.png", "assets/hero.png"));
  fs::remove_all(gRoot / "named");
}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  gRoot = fs::absolute(argv[1]);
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
  namesInLines();
  reading();
  patches();
  namedFiles();
  otherWay();
  commandLines();
  spelling();
#ifndef _WIN32
  linuxSpelling();
#endif
  oldFolder();
  freshFiles();
  rewritten();
  rules();
  exitCodes();
  json();
  everyLine();
  letters();
  github();
  options();
  fs::remove_all(gRoot);
  return done();
}
