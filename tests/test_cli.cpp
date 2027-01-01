// Runs the real tool on a small program: test_cli TOOL ASKER WORKDIR
#include <cctype>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

#include "check.hpp"
#ifndef _WIN32
#include <stdlib.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <cerrno>
#include <cstddef>
#endif
#else
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#endif

namespace fs = std::filesystem;
static std::string gTool, gAsker;
[[maybe_unused]] static bool gOld = false;   // the kernel gives us no notifications

struct Out { int code; std::string text, json, program; };

static std::string slurp(const char* p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

static Out run(const std::string& options, const std::string& command) {
  std::string line = "\"" + gTool + "\" --json ../out.json " + options + " -- " + command + " >../out.txt 2>../err.txt";
#ifdef _WIN32
  line = "\"" + line + "\"";
#endif
  int st = std::system(line.c_str());
#ifndef _WIN32
  st = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
  std::string text = slurp("../err.txt");
  std::erase(text, '\r');
  return {st, text, slurp("../out.json"), slurp("../out.txt")};
}
static Out ask(const std::string& acts, const std::string& options = "") {
  return run(options, "\"" + gAsker + "\" " + acts);
}
// Starts a small server that nobody watches.
static void outside(const std::string& acts) {
#ifdef _WIN32
  std::string line = "start \"\" /b \"" + gAsker + "\" " + acts + " >nul 2>&1";
#else
  std::string line = "(\"" + gAsker + "\" " + acts + "; true) >/dev/null 2>&1 &";   // the shell waits, so the number is free in the end
#endif
  if (std::system(line.c_str())) std::puts("cannot start the server");
}
static int number(const std::string& json, const std::string& name) {
  size_t at = json.find("\"" + name + "\": ");
  return at == std::string::npos ? -1 : std::atoi(json.c_str() + at + name.size() + 4);
}
static bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }
static int count(const std::string& s, const std::string& part) {
  int n = 0;
  for (size_t i = s.find(part); i != std::string::npos; i = s.find(part, i + 1)) ++n;
  return n;
}
static const std::string kBad = "\"kind\": \"mismatch\"", kNote = "\"kind\": \"note\"";

static void touch(const std::string& p) {
  if (fs::path(p).has_parent_path()) fs::create_directories(fs::path(p).parent_path());
  std::ofstream(p) << "x";
}

#ifdef _WIN32
static std::string foldedPath(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
#endif

// Shows what the tool said when a check fails.
#define SEE(o, x) do { bool ok = (x); CHECK(ok && #x); \
  if (!ok) std::printf("%s\nexit %d\n%s%s%s\n", #x, (o).code, (o).program.c_str(), (o).text.c_str(), (o).json.c_str()); } while (0)

#ifdef __linux__
// From here on seccomp hands out no notifications, as on a kernel before 5.5. Every program we start inherits that.
static bool pretendOldKernel() {
  sock_filter f[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_seccomp, 0, 3),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[1])),
      BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, SECCOMP_FILTER_FLAG_NEW_LISTENER, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EINVAL),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
  };
  sock_fprog p{std::size(f), f};
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p)) return false;
  return syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_NEW_LISTENER, nullptr) && errno == EINVAL;
}
#endif

int main(int argc, char** argv) {
#ifdef __linux__
  if (argc == 5 && std::string(argv[4]) == "old") {
    if (!pretendOldKernel()) return 2;
    gOld = true;
    --argc;
  }
#endif
  if (argc != 4) return 2;
#ifdef _WIN32
  _putenv("GITHUB_WORKSPACE=");
  _putenv("GITHUB_STEP_SUMMARY=");   // the page of our own run is not for made-up findings
#else
  unsetenv("GITHUB_WORKSPACE");
  unsetenv("GITHUB_STEP_SUMMARY");
#endif
  gTool = fs::absolute(argv[1]).string();
  gAsker = fs::absolute(argv[2]).string();
  fs::path work = fs::absolute(argv[3]) / "project";
  fs::remove_all(work.parent_path());
  fs::create_directories(work);
  fs::current_path(work);
  touch("Assets/hero.png");
  touch("Assets/tree.png");
  touch("foo/x.js");
  touch("Foo.js");
  touch("inc/config.h");
  touch("inc2/Config.h");

  Out o = ask("open Assets/hero.png");
  SEE(o, o.code == 0);
  SEE(o, has(o.text, "no mismatch in the files this run asked for"));

  o = ask("open Assets/Hero.png");
  SEE(o, o.code == 1);
  SEE(o, has(o.json, "\"asked\": \"Assets/Hero.png\", \"on_disk\": \"Assets/hero.png\""));
  SEE(o, count(o.json, kBad) == 1 && !has(o.json, "\"second_file\": true"));

  o = ask("open assets/hero.png");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"assets/hero.png\""));
  o = ask("cd Assets open ../assets/Tree.png");
#ifdef _WIN32
  // Windows shortens a path that comes back into the current folder, so only the file name is left to judge.
  SEE(o, o.code == 1 && has(o.json, "ssets/Tree.png\", \"on_disk\": \"Assets/tree.png\""));
#else
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"assets/Tree.png\", \"on_disk\": \"Assets/tree.png\""));
#endif
  o = ask("open \"" + work.generic_string() + "/Assets/HERO.png\"");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/HERO.png\""));
  o = ask("stat Assets/Hero.png");
  SEE(o, o.code == 1);
  o = ask("thread Assets/Hero.png");
  SEE(o, o.code == 1);

  o = ask("open Assets/Hero.png", "--github");
  SEE(o, o.code == 1 && has(o.program, "\n::error title=Wrong letter case::"));

  // the page of the run, where an earlier step has written already
  std::ofstream("../page.md", std::ios::binary) << "before\n";
#ifdef _WIN32
  _putenv("GITHUB_STEP_SUMMARY=../page.md");
#else
  setenv("GITHUB_STEP_SUMMARY", "../page.md", 1);
#endif
  o = ask("open Assets/Hero.png", "--github");
  SEE(o, slurp("../page.md").rfind("before\n### rsPathCase\n\n1 file is asked for", 0) == 0);
#ifdef _WIN32
  _putenv("GITHUB_STEP_SUMMARY=");
#else
  unsetenv("GITHUB_STEP_SUMMARY");
#endif

  // the report names the call and the program, and an open says more than a check
  o = ask("open Assets/Hero.png");
#ifdef _WIN32
  const std::string kOpen = "\"call\": \"NtCreateFile\", \"program\": \"asker.exe\"";
#else
  const std::string kOpen = "\"call\": \"openat\", \"program\": \"" + fs::path(gAsker).filename().string() + "\"";
#endif
  SEE(o, has(o.json, kOpen));
  o = ask("stat Assets/Hero.png");
  SEE(o, !has(o.json, kOpen));
  o = ask("stat Assets/Hero.png open Assets/Hero.png");
  SEE(o, has(o.json, kOpen) && has(o.json, "\"times\": 2"));

  // the program left its last line open
  o = ask("open Assets/Hero.png half begun");
  SEE(o, o.code == 1 && has(o.text, "begun\nmismatch  asked for  Assets/Hero.png"));
  o = ask("open Assets/hero.png half begun");
  SEE(o, o.code == 0 && has(o.text, "begun\nrspathcase: no mismatch"));

  // a program that changes only the case of a name, as "git mv" does. It has to hear the truth, with --keep-going too
#ifdef _WIN32
  for (const char* option : {""}) {
#else
  for (const char* option : {"", "--keep-going"}) {
#endif
    touch("Assets/song.ogg");
    o = ask("stat Assets/song.ogg stat Assets/Song.ogg rename Assets/song.ogg:Assets/Song.ogg open Assets/hero.png stat Assets/tree.png stat Assets/song.ogg",
            option);
    if (std::any_of(fs::directory_iterator("Assets"), fs::directory_iterator(), [](auto& f) { return f.path().filename() == "Song.ogg"; }))
      SEE(o, o.code == 0 && count(o.json, kNote) == 2);
    else
      std::puts("this system does not change the case of a name, that test is left out");   // Wine
#ifndef _WIN32
    SEE(o, has(o.program, "stat Assets/Song.ogg no") && has(o.program, "stat Assets/song.ogg no"));
#endif
    fs::remove("Assets/Song.ogg");
  }
#ifndef _WIN32
  // the same for a folder. The old one is opened to see whether anything is left.
  touch("Songs/a.ogg");
  for (const char* option : {"", "--keep-going"}) {
    o = ask("stat Songs stat songs stat songs stat Songs/a.ogg stat songs/a.ogg rename Songs:songs open Assets/hero.png cd Songs open Assets/hero.png "
            "stat Songs/a.ogg", option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0 && count(o.program, " no") == 5);
    fs::rename("songs", "Songs");
  }
  // whoever was helped once is helped again: "shutil.move" asks whether the new name is the same folder
  o = ask("stat songs stat Songs stat songs", "--keep-going");
  SEE(o, count(o.program, " yes") == 3);
  // it says nothing about other names
  o = ask("rename Songs:songs cd assets");
  SEE(o, o.code == 1);
  fs::rename("songs", "Songs");
  o = ask("rename Songs:songs stat Assets/Hero.png");
  SEE(o, o.code == 1);
  fs::rename("songs", "Songs");
  // but the old name of a file is a mistake
  o = ask("rename Songs/a.ogg:Songs/A.ogg open Assets/hero.png open Songs/a.ogg");
  SEE(o, o.code == 1);
  fs::remove_all("Songs");
#endif

  // rake tries "rakefile" first
  touch("Rakefile.rb");
  o = ask("stat rakefile.rb open Assets/hero.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
#ifndef _WIN32
  o = ask("stat rakefile.rb open Assets/hero.png", "--keep-going");
  SEE(o, o.code == 0 && has(o.program, "stat rakefile.rb no"));
#endif
  o = ask("open rakefile.rb");   // gulp opens it as a folder
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("stat RAKEFILE.rb open Assets/hero.png");
  SEE(o, o.code == 1);
  fs::remove("Rakefile.rb");
  // the same for the names that go by the program. TeX and make look on by themselves, so they hear the truth
  fs::create_directories("tools");
  auto as = [](const char* name, const std::string& acts, const std::string& options) {
    std::string copy = std::string("tools/") + name + fs::path(gAsker).extension().string();
    fs::copy_file(gAsker, copy, fs::copy_options::overwrite_existing);
    return run(options, "\"" + fs::absolute(copy).string() + "\" " + acts);
  };
  touch("Test/readme.md");
#ifdef _WIN32
  for (const char* option : {""}) {
#else
  for (const char* option : {"", "--keep-going"}) {
#endif
    for (auto [name, acts] : {std::pair{"make", "stat test"}, {"git", "stat test"}, {"cargo", "stat Test/README.md"}, {"pdflatex", "stat Test/READMe.md open Test/Readme.md"}}) {
      o = as(name, acts, option);
      SEE(o, o.code == 0 && count(o.json, kNote) >= 1);
#ifndef _WIN32
      SEE(o, !has(o.program, " yes"));
#endif
    }
  }
#ifndef _WIN32
  // "git checkout" to a branch where only the letters differ: it looks at the old name first and much later whether the new one is free
  touch("Test/level.txt");
  for (const char* option : {"", "--keep-going"}) {
    o = as("git", "stat Test/level.txt stat Assets/hero.png open Assets/hero.png stat Test/Level.txt rename Test/level.txt:Test/moved "
                  "open Assets/hero.png rename Test/moved:Test/Level.txt", option);
    SEE(o, o.code == 0 && count(o.json, kNote) == 1 && has(o.program, "stat Test/Level.txt no"));
    fs::rename("Test/Level.txt", "Test/level.txt");
    // "git add" must not write down a name that no file has
    o = as("git", "stat Test/LEVEL.txt open Test/LEVEL.txt", option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 1 && count(o.program, " no") == 2);
  }

  const std::string kBusy = "open Assets/hero.png stat Assets/tree.png open Assets/hero.png stat Assets/tree.png open Assets/hero.png ";
  auto again = [] {
    fs::remove_all("Test");
    touch("Test/Old/a.txt");
    touch("Test/level.txt");
  };
  for (const char* option : {"", "--keep-going"}) {
    // "git restore" makes the new folder first and takes the old one away at the end
    const std::string restore = "remove Test/Old/a.txt stat Test/old mkdir Test/old make Test/old/a.txt " + kBusy + "remove Test/Old " + kBusy;
    again();
    o = as("git", restore, option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0 && has(o.json, "took the old one away") && !fs::exists("Test/Old"));
    // the last thing it does
    again();
    o = as("git", "mkdir Test/old remove Test/Old/a.txt remove Test/Old", option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0);
    // something else is in the old folder, so both stay
    again();
    touch("Test/Old/mine.txt");
    o = as("git", restore, option);
    SEE(o, o.code == 1 && count(o.json, "\"second_file\": true") == 1);
    // Windows has one file under both names. Another program would delete there what it just wrote.
    again();
    o = ask("make Test/Level.txt remove Test/level.txt", option);
    SEE(o, o.code == 1 && count(o.json, "\"second_file\": true") == 1);

    // "hg mv File.txt file.txt" copies the file and then deletes the old one
    const std::string move = "stat Test/Level.txt stat Test/level.txt " + kBusy + "stat Test/Level.txt " + kBusy + "make Test/Level.txt remove Test/level.txt ";
    again();
    o = as("hg", move + kBusy, option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0 && has(o.program, "make Test/Level.txt yes"));
    // somebody wanted to read the new name before
    again();
    o = as("hg", "open Test/Level.txt " + kBusy + move, option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);

    // "git checkout" with checkout.workers looks whether the name is free, and another process of Git makes the file
    const std::string looks = "stat Test/Level.txt " + kBusy, child = "remove Test/level.txt " + kBusy + "childmakes Test/Level.txt";
    again();
    o = as("git", looks + child, option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0 && has(o.program, "make Test/Level.txt yes"));
    again();
    o = ask(looks + child, option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    // the first Git heard a wrong name, whatever the next one does
    again();
    as("git", "stat Test", option);   // leaves the program there
    o = run(option, "sh -c 'tools/git " + looks + "; tools/git remove Test/level.txt make Test/Level.txt'");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);

    // "hg qpush" makes a folder in a new one, sees that this is not there yet, and makes both
    const std::string twice = "mkdir Test/old mkdir Test/old/Sub ", old = "remove Test/Old/a.txt remove Test/Old " + kBusy;
    again();
    o = as("hg", "mkdir Test/old/Sub " + twice + old, option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0 && count(o.program, "mkdir Test/old/Sub yes") == 1);
    again();
    o = as("hg", "mkdir Test/old/Sub mkdir Test/old " + old, option);   // and never the first one again
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    again();
    o = as("hg", "open Test/old/a.txt " + kBusy + twice + old, option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);

    again();
    o = as("hg", "open Test/old/a.txt " + kBusy + "remove Test/Old/a.txt mkdir Test/old make Test/old/a.txt " + "remove Test/Old " + kBusy, option);   // to read it
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    again();
    o = ask("mkdir Test/old/Sub " + twice + old, option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 2);
    again();
    as("hg", "stat Test", option);
    o = run(option, "sh -c 'tools/hg mkdir Test/old/Sub; tools/hg " + twice + old + "'");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);

    // Who changes the letters of a folder and then makes the old one again has two.
    again();
    o = ask("rename Test/Old:Test/old " + kBusy + "mkdir Test/Old", option);
    SEE(o, o.code == 1 && count(o.json, "\"second_file\": true") == 1);
    again();
    o = as("git", "remove Test/Old/a.txt remove Test/Old mkdir Test/old " + kBusy + "mkdir Test/Old", option);
    SEE(o, o.code == 1 && count(o.json, "\"second_file\": true") == 1);

    // "hg backout" asks in the end for the names that it deleted itself
    const std::string change = "remove Test/level.txt make Test/Level.txt " + kBusy;
    again();
    o = as("hg", change + "stat Test/level.txt " + kBusy, option);
    SEE(o, o.code == 0 && count(o.json, kBad) == 0);
    again();
    o = as("hg", change + "open Test/level.txt " + kBusy, option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    again();
    o = ask(change + "stat Test/level.txt " + kBusy, option);
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    again();
    as("hg", "stat Test", option);
    o = run(option, "sh -c 'tools/hg " + change + "; tools/hg stat Test/level.txt'");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  }
#endif
  fs::remove_all("Test");
  fs::remove_all("tools");

  // same file twice, written two ways
  o = ask("open Assets/Hero.png open ./Assets/Hero.png");
  SEE(o, count(o.json, kBad) == 1 && has(o.json, "\"times\": 2"));

  // the program gets its arguments as they were
  o = ask("open Assets/hero.png half \"a\\\"b \\\\\\\"c\\\\\"");
  SEE(o, has(o.program, "a\"b \\\"c\\"));

  // really missing, and a program that fails
  o = ask("open Assets/none.png");
  SEE(o, o.code == 0);
  o = ask("open Assets/hero.png exit 4");
  SEE(o, o.code == 3 && has(o.text, "exit code 4"));
  o = ask("open Assets/Hero.png exit 4");
  SEE(o, o.code == 1);

  o = ask("open Assets/Hero.png", "--ignore \"Assets/*\"");
  SEE(o, o.code == 0 && has(o.json, "\"requests_ignored\": 1"));
  o = ask("open Assets/Hero.png", "--ignore \"./Assets/*\"");
  SEE(o, o.code == 0 && has(o.json, "\"requests_ignored\": 1"));
#ifdef _WIN32
  o = ask("open Assets/Hero.png", "--ignore \"Assets\\*\"");   // the way people write it there
  SEE(o, o.code == 0 && number(o.json, "requests_ignored") == 1);
#endif
  o = ask("open Assets/Hero.png", "--root inc");
  SEE(o, o.code == 3 && has(o.text, "asked for no file under"));

  o = run("", "no_such_program_here");
  SEE(o, o.code == 2 && has(o.text, "cannot start no_such_program_here: ") && !has(o.text, "here:  ("));   // and says why
  o = ask("open x", "--root nowhere");
  SEE(o, o.code == 2);
  o = ask("open x", "--root Foo.js");
  SEE(o, o.code == 2 && has(o.text, "not a folder"));
  o = ask("open x", "--nope");
  SEE(o, o.code == 2 && has(o.text, "unknown option --nope") && has(o.text, "usage"));
  // a file of the user is no report, and an older report is
  for (const char* text : {"#!/bin/sh\n", "{\n  \"name\": \"game\"\n}\n", "{", "{\n  \"version\": \"2.0.0\",\n  \"tasks\": []\n}\n", "{\n  \"version\": 2\n}\n", "{\n  \"version\": \""}) {
    std::ofstream("game", std::ios::binary) << text;
    o = ask("open Assets/hero.png", "--json game");
    SEE(o, o.code == 2 && slurp("game") == text && !has(o.program, "yes") && has(o.text, "game is there already"));
  }
  std::ofstream("game", std::ios::binary | std::ios::trunc).close();
  for (int i = 0; i < 2; ++i) {
    o = ask("open Assets/hero.png", "--json game");
    SEE(o, o.code == 0 && has(slurp("game"), "\"exit_code\": 0"));
  }
  fs::remove("game");
  o = ask("open Assets/hero.png", "--json nowhere/x.json");   // said before the program runs
  SEE(o, o.code == 2 && has(o.text, "cannot write nowhere/x.json") && o.program.empty());
#ifdef __linux__
  o = ask("open Assets/hero.png", "--json /dev/full");
  SEE(o, o.code == 2 && has(o.text, "cannot write /dev/full"));
#endif

  // MSBuild would hand the work to a process left from an earlier build, where nobody watches
  o = ask("open Assets/hero.png env MSBUILDDISABLENODEREUSE env UseSharedCompilation");
  SEE(o, has(o.program, "MSBUILDDISABLENODEREUSE=1") && has(o.program, "UseSharedCompilation=false"));
#ifdef _WIN32
  _putenv("UseSharedCompilation=true");
#else
  setenv("UseSharedCompilation", "true", 1);
#endif
  o = ask("env UseSharedCompilation");   // the user knows better
  SEE(o, has(o.program, "UseSharedCompilation=true"));

  // a server that was running before, like a build daemon: its wrong name stays unseen, so the run must say so
  fs::current_path(work.parent_path());
  outside("serve port=project");
  fs::current_path(work);
  o = ask("open Assets/hero.png tell n:../port");   // it was asked, but not for work here
  SEE(o, o.code == 0 && has(o.program, "../port yes") && !has(o.text, "already running") && has(o.json, "\"hints\": []"));
  o = ask("open Assets/hero.png tell w:../port");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work") && count(o.json, kBad) == 0);
  o = ask("open Assets/Hero.png tell w:../port tell q:../port");
  SEE(o, o.code == 1 && has(o.text, "already running and did part of the work"));
  outside("serve ../port2=.");   // lives in the project, so we cannot tell what it does
  o = ask("open Assets/hero.png tell n:../port2 tell q:../port2");
  SEE(o, o.code == 0 && has(o.text, "already running in this project") && !has(o.json, "\"hints\": []"));
  // the same through a named socket, or a named pipe on Windows
  fs::current_path(work.parent_path());
  outside("named socket=project");
  fs::current_path(work);
  o = ask("open Assets/hero.png tell n:../socket");
  SEE(o, o.code == 0 && has(o.program, "../socket yes") && has(o.json, "\"hints\": []"));
  o = ask("open Assets/hero.png tell w:../socket");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  o = ask("open Assets/Hero.png tell w:../socket");
  SEE(o, o.code == 1 && has(o.text, "already running and did part of the work"));
  // the same at this machine's address in its network
  fs::current_path(work.parent_path());
  outside("public port4=project");
  fs::current_path(work);
  o = ask("open Assets/hero.png tell n:../port4");
  SEE(o, o.code == 0 && has(o.program, "../port4 yes"));
  o = ask("open Assets/hero.png tell w:../port4 tell q:../port4");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  // and with IPv6
  fs::current_path(work.parent_path());
  outside("six port7=project");
  fs::current_path(work);
  for (int i = 0; i < 200 && !fs::exists("../port7"); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  if (fs::exists("../port7")) {
    o = ask("open Assets/hero.png tell n:../port7");
    SEE(o, o.code == 0 && has(o.program, "../port7 yes") && has(o.json, "\"hints\": []"));
    o = ask("open Assets/hero.png tell w:../port7 tell q:../port7");
    SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  } else {
    std::puts("no IPv6 here, its test is left out");
  }
#ifdef _WIN32
  o = ask("close bad open Assets/hero.png");   // Java did this in a Gradle daemon, and died
  SEE(o, o.code == 0 && has(o.program, "bad yes") && has(o.program, "Assets/hero.png yes"));
  o = ask("close own open Assets/hero.png");
  SEE(o, o.code == 0 && has(o.program, "own yes"));

  o = ask("open Assets/hero.png tell q:../socket");
  SEE(o, o.code == 0 && has(o.program, "../socket yes"));
  // the daemon ends, and one of our own processes gets its number
  fs::current_path(work.parent_path());
  outside("named socket3=project");
  while (!fs::exists("socket3")) Sleep(1);
  fs::current_path(work);
  o = ask("open Assets/hero.png inherit ../socket3");
  SEE(o, !has(o.text, "already running") && has(o.program, "inherit ../socket3 "));
  if (has(o.program, "inherit ../socket3 no")) std::puts("no process got the number, that test says nothing");
  outside("named ../socket2=.");
  o = ask("open Assets/hero.png tell n:../socket2 tell q:../socket2");
  SEE(o, o.code == 0 && has(o.program, "q:../socket2 yes") && has(o.text, "already running in this project"));
#endif

  o = ask("own ../port3");   // started by the program itself
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && !has(o.text, "already running"));

  // The Windows watcher remembers right names. Asking twice puts them there.
  o = ask("open Assets/hero.png open Assets/hero.png stat Assets/hero.png stat Assets/hero.png");
  SEE(o, o.code == 0 && number(o.json, "requests_under_root") >= 4);
  o = ask("open Assets/hero.png open Assets/hero.png stat Assets/Hero.png open Assets/hero.png");   // the right name still explains the check
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  touch("old/a.txt");
  o = ask("open old/a.txt open old/a.txt remove old/a.txt make old/A.txt open old/a.txt");   // right before, wrong now
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"old/a.txt\", \"on_disk\": \"old/A.txt\""));
  fs::remove_all("old");
  touch("old/a.txt");
  o = ask("open old/a.txt open old/a.txt rename old:tmp rename tmp:Old open old/a.txt");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"old/a.txt\", \"on_disk\": \"Old/a.txt\""));
  fs::remove_all("Old");

  // A game that goes on without a picture, and a check for a name that another part of the program has right
  for (const char* file : {"enemy/2.PNG", "player/1.png", "player/2.png"}) touch(file);
  o = ask("open enemy/2.png open player/1.png open player/2.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("stat enemy/2.png open player/1.png open player/2.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("stat enemy/2.png open player/2.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("thread enemy/2.png open player/1.png open player/2.png");   // the threads may each look for something
#ifdef _WIN32
  SEE(o, o.code == 1);
#else
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
#endif
  o = ask("threadstat enemy/2.png open player/1.png open player/2.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("stat enemy/2.png thread player/1.png open player/2.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("open Assets/hero.png stat Assets/Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);

  // A project folder that is reached by another name, and a program that writes whole paths.
#ifdef _WIN32
  if (DefineDosDeviceA(0, "Q:", work.string().c_str()) && fs::exists("Q:/Assets")) {   // Wine cannot do this
    o = ask("open Q:/Assets/Hero.png", "--root Q:/");
    SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
    o = ask("find Q:/Assets/Hero.png", "--root Q:/");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    o = ask("open \"" + work.generic_string() + "/Assets/Hero.png\" open Q:/Assets/HERO.png", "--root Q:/");
    SEE(o, o.code == 1 && count(o.json, kBad) == 2);
    o = ask("open Q:/Assets/hero.png find Q:/Assets/hero.png", "--root Q:/");
    SEE(o, o.code == 0);
    // A program outside of the project may write paths in small letters. This one lies in it, although Windows names its other folder.
    o = ask("cd Q:/ folded Assets:hero.png", "--root Q:/");
    SEE(o, o.code == 0 && count(o.json, kNote) == 1);
    fs::create_directories("inside");
    fs::copy_file(gAsker, "inside/writer.exe", fs::copy_options::overwrite_existing);
    o = ask("cd Q:/ start \"Q:/inside/writer.exe,folded,Assets:hero.png\"", "--root Q:/");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
    fs::remove_all("inside");
    DefineDosDeviceA(DDD_REMOVE_DEFINITION, "Q:", nullptr);
  } else {
    std::puts("no second name for a folder here, that test is left out");   // Wine
  }
#else
  fs::create_directory_symlink("project", "../link");
  const std::string link = (work.parent_path() / "link").string();
  auto whole = [](const std::string& folder, const std::string& rest) { return "\"" + folder + "/" + rest + "\" "; };
  o = ask("open " + whole(link, "Assets/Hero.png") + "open Assets/tree.png", "--root ../link");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  // a server that was started with the project's name, by either way to it
  fs::current_path(work.parent_path());
  outside("serve \"port5=" + work.string() + "\"");
  outside("serve \"port6=" + link + "\"");
  fs::current_path(work);
  for (const char* port : {"../port5", "../port6"}) {
    o = ask("open Assets/hero.png tell n:" + std::string(port) + " tell q:" + port, "--root ../link");
    SEE(o, o.code == 0 && has(o.text, "already running in this project"));
  }
  fs::current_path(link);
  setenv("PWD", link.c_str(), 1);   // as a shell does
  o = ask("open " + whole(link, "Assets/Hero.png") + "open " + whole(link, "Assets/tree.png") + "open " + whole(work.string(), "assets/hero.png"));
  SEE(o, o.code == 1 && count(o.json, kBad) == 2);
  o = ask("open " + whole(link, "Assets/Hero.png"), "--keep-going");
  SEE(o, o.code == 1 && has(o.program, "Hero.png yes"));
  fs::current_path(work);
  fs::create_symlink(link + "/Assets/Hero.png", "whole.png");   // a link that goes that way
  o = ask("open whole.png");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  fs::remove("whole.png");
  setenv("PWD", (link + "/Assets").c_str(), 1);   // --root has the real folder, and only the shell knows the other way
  fs::current_path(link + "/Assets");
  o = ask("open " + whole(link, "Assets/Hero.png"), "--root \"" + work.string() + "\"");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  fs::current_path(work);
  unsetenv("PWD");

  // LeakSanitizer ends a program that is watched
  o = ask("env LSAN_OPTIONS");
  SEE(o, has(o.program, "LSAN_OPTIONS=detect_leaks=0"));
  setenv("LSAN_OPTIONS", "suppressions=x", 1);
  o = ask("env LSAN_OPTIONS");
  SEE(o, has(o.program, "LSAN_OPTIONS=detect_leaks=0:suppressions=x"));
  unsetenv("LSAN_OPTIONS");
#endif

  o = ask("open Assets/hero.png sleep 20000", "--time-limit 1");
  SEE(o, o.code == 0 && has(o.text, "stopped the program after 1 second"));

  o = ask("stat Foo open Foo.js");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("stat Foo open Foo.js", "--strict");
  SEE(o, o.code == 1);
  // does the disk treat INC and inc alike?
  o = ask("open inc/config.h stat INC");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);

#ifdef _WIN32
  o = ask("find Assets/Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  // a program that is started under a wrong name
  fs::create_directories("tools");
  fs::copy_file(gAsker, "tools/helper.exe");
  o = ask("start tools/helper.exe");
  SEE(o, o.code == 0 && has(o.program, "helper.exe yes") && count(o.json, kNote) == 0);
  o = ask("start tools/Helper.exe");
  SEE(o, o.code == 1 && has(o.program, "Helper.exe yes") && count(o.json, kBad) == 1);
  SEE(o, has(o.json, "\"asked\": \"tools/Helper.exe\", \"on_disk\": \"tools/helper.exe\"") && has(o.json, "\"program\": \"asker.exe\""));
  SEE(o, has(o.json, "\"times\": 1"));
  std::string small32 = std::string(std::getenv("SystemRoot")) + "\\SysWOW64\\cmd.exe";
  if (fs::exists(small32)) {
    o = run("", "\"" + small32 + "\" /c type Assets\\hero.png");
    SEE(o, o.code == 3 && has(o.text, "cmd.exe is a 32-bit program") && has(o.program, "x"));
  } else {
    std::puts("no 32-bit programs here, that test is left out");   // Wine
  }
  // a link that names its target wrongly works here and not on Linux
  std::error_code no;
  fs::create_symlink("Hero.png", "Assets/link.png", no);
  if (no) {
    std::puts("no links here, their tests are left out");   // Wine
  } else {
    fs::create_symlink("tree.png", "Assets/good.png");
    fs::create_directory_symlink("assets", "art");
    fs::create_symlink(work / "Assets" / "TREE.png", "Assets/whole.png");
    o = ask("open Assets/link.png open Assets/link.png");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\", \"on_disk\": \"Assets/hero.png\""));
    SEE(o, has(o.program, "link.png yes") && has(o.json, "\"link\": \"Assets/link.png\"") && has(o.json, "\"times\": 2"));
    o = ask("open Assets/whole.png");
    SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/TREE.png\""));
    o = ask("stat art/tree.png find art/tree.png");
    SEE(o, o.code == 1 && has(o.json, "\"asked\": \"assets/tree.png\", \"on_disk\": \"Assets/tree.png\""));
    if (DefineDosDeviceA(0, "Q:", work.string().c_str())) {   // the link names the folder in the other way
      o = ask("open Assets/whole.png", "--root Q:/");
      SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/TREE.png\""));
      DefineDosDeviceA(DDD_REMOVE_DEFINITION, "Q:", nullptr);
    }
    o = ask("open Assets/good.png open Assets/good.png remove Assets/link.png remove art");   // removing a link does not follow it
    SEE(o, o.code == 0 && count(o.json, kNote) == 0 && has(o.program, "remove art yes"));
  }
  // a command that is a script, such as npm
  fs::create_directories("my tools");
  std::ofstream("my tools/greet.cmd") << "@echo hello %*\r\n@exit /b 5\r\n";
  _putenv(("PATH=" + (work / "my tools").string() + ";" + std::getenv("PATH")).c_str());
  o = run("", "greet \"a b\" c");
  SEE(o, o.code == 3 && has(o.program, "hello \"a b\" c") && has(o.text, "exit code 5"));
  std::ofstream("my tools/greet") << "#!/bin/sh\n";   // npm puts one for other systems next to it
  // the project has files of the same names, and PATH comes first
  std::ofstream("greet.cmd") << "@echo stranger\r\n";
  o = run("", "greet a");
  SEE(o, has(o.program, "hello a") && !has(o.program, "stranger"));
  o = run("", "greet.cmd a");
  SEE(o, has(o.program, "hello a") && !has(o.program, "stranger"));
  fs::copy_file(gAsker, "whoami.exe");
  o = run("", "whoami stat Assets/hero.png");
  SEE(o, !has(o.program, "hero.png yes"));
  o = run("", ".\\whoami.exe stat Assets/hero.png");   // unless the command says which one
  SEE(o, has(o.program, "hero.png yes"));
  fs::rename("whoami.exe", "mygame.exe");
  o = run("", "mygame stat Assets/hero.png");   // nobody else has that name
  SEE(o, has(o.program, "hero.png yes"));
  fs::remove("mygame.exe");
  fs::remove("greet.cmd");
  o = run("", "\"my tools/greet\" x");
  SEE(o, o.code == 3 && has(o.program, "hello x"));
  o = ask("find assets/hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"assets\", \"on_disk\": \"Assets\""));
  o = ask("find Assets/hero.png find Assets/*.PNG find Assets/none.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 0);
  // A name that is missing and is asked for again, until something of that name comes under another case.
  o = ask("stat Assets/New.dat stat Assets/New.dat make Assets/new.dat stat Assets/New.dat");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/New.dat\""));
  fs::remove("Assets/new.dat");
  o = ask("stat Late/in/a.txt stat Late/in/a.txt mkdir late mkdir late/in make late/in/a.txt stat Late/in/a.txt");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Late/in/a.txt\""));
  o = ask("stat Moved/in/a.txt stat Moved/in/a.txt rename late:moved stat Moved/in/a.txt");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Moved/in/a.txt\""));
  fs::remove_all("moved");
  // and that holds for a program that starts later
  fs::remove_all("my tools");
  // cmd.exe runs a script, and to it "&" starts another command
  std::ofstream("greet.cmd") << "@echo hello %*\r\n";
  for (const char* script : {"greet.cmd", "greet", "GREET.CMD"}) {
    o = run("", std::string(script) + " \"a&cd.>pwned.txt\" \"b|c\" d^^e 100%");
    SEE(o, o.code != 2 && has(o.program, "a&cd.>pwned.txt") && has(o.program, "b|c") && has(o.program, "d^e") && has(o.program, "100%") &&
               !fs::exists("pwned.txt"));
    fs::remove("pwned.txt");
  }
  o = run("", "greet.cmd \"{\\\"name\\\": 1}\"");
  SEE(o, o.code != 2 && has(o.program, "name") && has(o.program, "1}"));
  o = run("", "greet.cmd \"x\\\"^&cd.^>pwned.txt^&\\\"y\"");
  SEE(o, o.code != 2 && !fs::exists("pwned.txt") && has(o.program, "&cd.>pwned.txt&"));
  fs::remove("pwned.txt");
  SetEnvironmentVariableA("RSPC_NAME", "%OS%");
  o = run("", "greet.cmd %RSPC_NAME%");
  SEE(o, o.code != 2 && has(o.program, "%OS%"));
  SetEnvironmentVariableA("RSPC_NAME", nullptr);
  o = run("", "\"" + gAsker + "\" stat \"a&b\"");   // no script, so nothing to be careful with
  SEE(o, has(o.program, "stat a&b no"));
  std::ofstream("greet.cmd") << "@\"" << gAsker << "\" %*\r\n";   // and the program behind it gets what was typed
  o = run("", "greet.cmd stat \"a&b\" stat \"c \\\"d\\\" e\\\\\" stat f%g,h=i;j");
  SEE(o, has(o.program, "stat a&b no") && has(o.program, "stat c \"d\" e\\ no") && has(o.program, "stat f%g,h=i;j no"));
  const char* broken[] = {"rspathcase", "--", "greet.cmd", "\"a\nb\"", nullptr};   // no shell can hand this over
  CHECK(_spawnv(_P_WAIT, gTool.c_str(), broken) == 2);
  fs::remove("greet.cmd");
  o = run("", "nothere.cmd");
  SEE(o, o.code == 2 && has(o.text, "cannot start nothere.cmd"));

  std::ofstream("later.cmd") << "@\"" << gAsker << "\" stat Assets/New.dat stat Assets/New.dat\r\n@\"" << gAsker
                             << "\" make Assets/new.dat\r\n@\"" << gAsker << "\" stat Assets/hero.png stat Assets/New.dat\r\n";
  o = run("", "later.cmd");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/New.dat\""));
  fs::remove("Assets/new.dat");
  for (int i = 0; i < 5; ++i) {
    o = ask("await Assets/Slow.dat:Assets/slow.dat");
    SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Slow.dat\""));
    fs::remove("Assets/slow.dat");
  }

  // Windows gives the number of a process that ended to a new one. The end of that one says nothing about the command.
  std::ofstream("linger.cmd") << "@for /L %%i in (1,1,400) do @\"" << gAsker << "\" exit 7\r\n";
  o = run("", "cmd /c start /b linger.cmd");
  SEE(o, has(o.text, "in the background were stopped: ") && has(o.text, "cmd.exe") && !has(o.text, "exit code"));
  // The shell may be gone before Windows tells us about the program that it started.
  std::ofstream("quick.cmd") << "@\"" << gAsker << "\" open Assets/Hero.png\r\n";
  int missed = 0;
  for (int i = 0; i < 40; ++i) missed += run("", "cmd /c start /b quick.cmd").code != 1;
  CHECK(missed == 0);
  // One stays and does nothing. The other one works, and comes to its end by itself.
  std::ofstream("brief.cmd") << "@start /b \"\" \"" << gAsker << "\" sleep 9000\r\n@\"" << gAsker << "\" sleep 500\r\n@start /b \"\" \""
                             << gAsker << "\" sleep 500 open Assets/hero.png\r\n";
  o = run("", "brief.cmd");
  SEE(o, o.code == 0 && has(o.program, "hero.png yes"));

  // A search opens the folder first. When the file is missing under any name, the folder's name does not matter.
  o = ask("find assets/none.png");
  SEE(o, o.code == 0 && count(o.json, kBad) == 0 && count(o.json, kNote) == 0);
  o = ask("find assets/none.png find assets/hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("find assets/*.png");   // lists the folder, so Linux has to find it
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"assets\""));
  o = ask("find Assets/Hero.png open Assets/hero.png");   // looked up the real name, then used it
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  // An open under the wrong name got the file, so the right name after it is no second try. Linux would have stopped here.
  o = ask("open Assets/Hero.png open Assets/hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  std::string capitals = work.string();
  for (char& c : capitals) c = (char)std::toupper((unsigned char)c);
  o = ask("find \"" + capitals + "\\ASSETS\\HERO.PNG\"");
  SEE(o, o.code == 0 && count(o.json, kBad) == 0);
  // Windows loads a library under the name written in the program that needs it. Linux never loads a .dll.
  fs::copy_file(fs::path(std::getenv("SystemRoot")) / "System32" / "version.dll", "Assets/helper.dll");
  o = ask("load Assets/Helper.dll");
  SEE(o, has(o.program, "Helper.dll yes") && o.code == 0 && count(o.json, kNote) == 1);
  o = ask("load Assets/Helper.dll open Assets/Helper.dll");   // reading it is another matter
  SEE(o, o.code == 1);
  o = ask("remove Assets/Helper.dll");
  SEE(o, o.code == 1);
  // Python does this to the way to a package, and adds the package's own name
  touch("Lib/PyYAML/x.py");
  o = ask("folded Lib:PyYAML/x.py");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("folded Lib:pyyaml/x.py");   // here the program's own part is wrong
  SEE(o, has(o.json, "\"asked\": \"lib/pyyaml/x.py\""));
  o = ask("folded Lib:PyYaml/x.py");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  // but a folder that was handed to the program in small letters explains nothing
  std::string small = foldedPath(work.string());
  o = ask("cd \"" + small + "\" open lib/PyYAML/x.py");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("open \"" + small + "/lib/PyYAML/x.py\"");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  // A program outside of the project may change whole paths, as Python does. When the game does it, or the user typed the folder like
  // that, the open fails on Linux.
  o = ask("folded Assets:hero.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("start \"" + (work / "tools/helper.exe").string() + ",folded,Assets:hero.png\"");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"assets/hero.png\""));
  o = ask("cd \"" + small + "\" folded Assets:hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  // nor does one where only the current folder has them
  o = ask("cd \"" + small + "\" start \"" + (work / "tools/helper.exe").string() + ",open,lib/PyYAML/x.py\"");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  // a search in a folder that some other search named in small letters
  touch("Assets/Big.png");
  o = ask("find Assets/hero.png find Assets/hero.png foldedfind Assets/tree.png find Assets/big.png");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/big.png\""));
  fs::current_path(small);   // the tool starts the program in the folder's real name
  o = ask("folded Lib:PyYAML/x.py");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("open Lib/pyyaml/x.py");
  SEE(o, o.code == 1);
  fs::current_path(work);
  touch("out/log.txt");
  o = ask("make out/tmp1 rename out/tmp1:out/LOG.txt");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"second_file\": true"));
  SEE(o, has(o.program, "LOG.txt yes") && has(o.json, "\"asked\": \"out/LOG.txt\", \"on_disk\": \"out/log.txt\""));
  fs::remove_all("out");   // the last step renamed log.txt too
  touch("out/log.txt");
  o = ask("rename out/log.txt:out/Log.txt make out/a rename out/a:out/b");
  SEE(o, o.code == 0 && count(o.json, kNote) == 0);
  o = ask("make out/a rename out/a:OUT/c");
  SEE(o, o.code == 1 && has(o.json, "\"on_disk\": \"out/c\""));
  o = ask("remove out/B");
  SEE(o, o.code == 1);
  touch("old/a.txt");
  o = ask("find old/a.txt find old/a.txt find old/a.txt remove old/a.txt make old/A.txt find old/a.txt");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("open Assets/hero.png guard x guard x");
  SEE(o, o.code == 0 && count(o.program, "guard x yes") == 2);
  o = ask("below Assets/hero.png null x open Assets/hero.png");
  SEE(o, o.code == 0 && has(o.program, "null x yes"));
  // Relative paths the way Windows hands them on: an open folder and a name.
  o = ask("speed Assets/hero.png");
  SEE(o, o.code == 0 && has(o.program, "speed Assets/hero.png yes") && number(o.json, "requests_under_root") >= 4000);
  o = ask("cd .. speed out.txt open project/Assets/hero.png");
  SEE(o, o.code == 0 && has(o.program, "speed out.txt yes"));
  o = ask("below Assets/hero.png below Assets/hero.png below Assets/Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  o = ask("cd Assets below hero.png below hero.png below Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  o = ask("cd .. below project/Assets/hero.png below project/Assets/hero.png below project/Assets/Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  o = ask("cd inc below config.h below config.h cd ../inc2 below config.h");   // the same words, another folder
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"on_disk\": \"inc2/Config.h\""));
  o = ask("at inc:config.h at inc:config.h at inc2:config.h");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"on_disk\": \"inc2/Config.h\""));
  if (!std::system("mklink /J ..\\way . >nul 2>nul") && fs::exists("../way/Assets")) {   // Wine cannot do this
    o = ask("cd ../way below Assets/hero.png below Assets/hero.png below Assets/Hero.png");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
    RemoveDirectoryA("..\\way");   // the link, not what it leads to
  }
  o = ask("open Assets/hero.png exit -1073741819");   // how Windows says "access violation"
  SEE(o, o.code == 3 && has(o.text, "exit code 0xc0000005"));
  // a way to a folder of more than 2,048 letters
  fs::path deep = L"\\\\?\\" + work.wstring();
  for (int i = 0; i < 12; ++i) CreateDirectoryW((deep /= std::wstring(200, L'd')).c_str(), nullptr);
  std::ofstream(deep / "hero.png") << "x";
  o = ask("find deep");
  SEE(o, o.code == 1 && has(o.json, "Hero.png\", \"on_disk\""));
  DeleteFileW((deep / "hero.png").c_str());
  for (int i = 0; i < 12; ++i, deep = deep.parent_path()) RemoveDirectoryW(deep.c_str());
  o = ask("byname Assets/Hero.png");
  SEE(o, has(o.program, "byname unknown") || o.code == 1);
#else
  o = ask("open inc/Config.h open inc2/Config.h");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = ask("open Assets/Hero.png");
  SEE(o, has(o.program, "open Assets/Hero.png no"));
  o = ask("fork Assets/Hero.png");
  SEE(o, o.code == 1);
  o = ask("at Assets:Hero.png");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  o = ask("make assets/new.dat");
  SEE(o, o.code == 1 && has(o.json, "\"on_disk\": \"Assets/new.dat\""));
  CHECK(!fs::exists("Assets/new.dat"));

  // a link that names its target wrongly: the link is there, and nothing behind it
  fs::create_symlink("Hero.png", "Assets/link.png");
  fs::create_directory_symlink("assets", "art");
  fs::create_symlink("nothing.png", "Assets/broken.png");
  o = ask("open Assets/link.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\", \"on_disk\": \"Assets/hero.png\""));
  SEE(o, has(o.text, "through a link, as Assets/link.png\n") && has(o.json, "\"link\": \"Assets/link.png\""));
  o = ask("stat art/tree.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"assets/tree.png\", \"on_disk\": \"Assets/tree.png\""));
  o = ask("open Assets/link.png", "--keep-going");   // no letter in the asked name would help
  SEE(o, o.code == 1 && has(o.program, "link.png no"));
  o = ask("tree Assets/link.png attr Assets/link.png");   // both follow links
  SEE(o, o.code == 1 && has(o.json, "\"times\": 2"));
  o = ask("open Assets/hero.png handle Assets/link.png");   // this one does not
  SEE(o, o.code == 0);
  o = ask("owner Assets/link.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("second Assets/link.png:Assets/other.png");   // as "ln -L" does
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  o = ask("open Assets/hero.png nofollow Assets/link.png");   // it wants the link or nothing
  SEE(o, o.code == 0 && has(o.program, "link.png no"));
  fs::create_symlink("link.png", "Assets/first.png");   // one link after the other
  o = ask("open Assets/first.png");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\"") && has(o.json, "\"link\": \"Assets/first.png\""));
  fs::remove("Assets/first.png");
  o = ask("open Assets/broken.png open Assets/hero.png");
  SEE(o, o.code == 0 && count(o.json, kNote) == 0);
  o = run("", "sh -c 'ls -l Assets art; readlink Assets/link.png; rm Assets/link.png art Assets/broken.png'");   // about the links themselves
  SEE(o, o.code == 0 && count(o.json, kNote) == 0);

  // carry on with the real file
  o = ask("open Assets/Hero.png open assets/TREE.png literal x open Assets/Hero.png", "--keep-going");
  SEE(o, o.code == 1 && count(o.json, kBad) == 2);
  SEE(o, has(o.program, "open Assets/Hero.png yes") && has(o.program, "open assets/TREE.png yes"));
  SEE(o, has(o.program, "literal x yes"));
  // the real name must not get into a file of the user
  std::ofstream("names.txt") << "Assets/Hero.png" << std::string(4081, '\0');
  o = ask("mapped names.txt", "--keep-going");
  SEE(o, o.code == 1 && has(o.program, "mapped names.txt no") && count(o.json, kBad) == 1);
  fs::remove("names.txt");
  o = ask("thread .//Assets/./Hero.png at ./Assets/:.//Hero.png", "--keep-going");
  SEE(o, has(o.program, "at ./Assets/:.//Hero.png yes"));
  o = ask("open assets/./Hero.png open foo/../assets/Hero.png", "--keep-going");
  SEE(o, count(o.program, " yes") == 2 && !has(o.text, "--keep-going shows more"));

  // folders by the names that /proc has for them, and a folder that stands in for "/"
  o = ask("open /proc/self/cwd/Assets/Hero.png");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));
  o = ask("descriptor Assets:Tree.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Tree.png\"") && has(o.json, "\"times\": 4"));
  o = ask("open /proc/self/cwd/assets/Hero.png descriptor Assets:Tree.png inside Assets:/HERO.png open " +
              whole("/proc/self/root" + work.string(), "Assets/TREE.png"), "--keep-going");
  SEE(o, o.code == 1 && count(o.json, kBad) == 4 && count(o.program, " yes") == 4);

  o = run("--keep-going", "sh -c 'mkdir -p ../elsewhere; cd ../elsewhere && exec \"$0\" open ../project/Assets/Hero.png' \"" + gAsker + "\"");   // back in from outside
  SEE(o, o.code == 1 && has(o.program, "Hero.png yes"));

  // which way we watch: the kernel's notifications, or ptrace for every call
  o = ask("notified x");
  SEE(o, has(o.program, gOld ? "notified x no" : "notified x yes"));

  // a path longer than what we read at once
  std::string dots;
  for (int i = 0; i < 700; ++i) dots += "./";
  o = ask("open Assets/" + dots + "Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"Assets/Hero.png\""));

  // threads look for a file together, and a program is known by what it is now
  o = ask("thread Foo open Foo.js");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  o = run("", "sh -c 'exec cat Assets/Hero.png'");
  SEE(o, o.code == 1 && has(o.json, "\"program\": \"cat\""));
  o = ask("threadexec Assets/Hero.png");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);

  // what we cannot see, we say
  o = ask("open Assets/hero.png elsewhere Assets/Hero.png");
  if (has(o.program, "elsewhere Assets/Hero.png yes")) {
    SEE(o, o.code == 3 && has(o.text, "ran in its own file tree") && count(o.json, kBad) == 0);
  } else {
    std::puts("no file tree of its own for a program here, that test is left out");
  }
  o = ask("open Assets/hero.png secret x open Assets/Hero.png");
  SEE(o, geteuid() ? o.code == 3 && has(o.text, "could not be read") : o.code == 1);
  o = ask("open Assets/hero.png nofolder x");   // its own mistake
  SEE(o, o.code == 0);
  {
    // a 32-bit program that only ends: exit(0) by int 0x80, or by svc 0 on ARM
#ifdef __x86_64__
    const std::string run32 = "\x31\xdb\x31\xc0\x40\xcd\x80";
    constexpr std::uint32_t kMachine = 3, kFlags = 0;
#else
    const std::string run32("\x00\x00\xa0\xe3\x01\x70\xa0\xe3\x00\x00\x00\xef", 12);
    constexpr std::uint32_t kMachine = 40, kFlags = 0x5000000;
#endif
    std::string elf(84, '\0');
    auto put = [&elf](size_t at, std::uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) elf[at + i] = (char)(v >> 8 * i); };
    elf.replace(0, 7, "\x7f" "ELF\1\1\1");
    put(16, 2, 2), put(18, kMachine, 2), put(20, 1, 4), put(24, 0x8048054, 4), put(28, 52, 4), put(36, kFlags, 4), put(40, 52, 2), put(42, 32, 2), put(44, 1, 2);
    put(52, 1, 4), put(60, 0x8048000, 4), put(64, 0x8048000, 4), put(68, 84 + (std::uint32_t)run32.size(), 4), put(72, 84 + (std::uint32_t)run32.size(), 4), put(76, 5, 4), put(80, 4096, 4);
    std::ofstream("small", std::ios::binary) << elf << run32;
    fs::permissions("small", fs::perms::owner_all);
  }
  o = run("", "sh -c './small && cat Assets/hero.png'");
  if (o.program.empty()) std::puts("no 32-bit programs here, that test is left out");
  else SEE(o, o.code == 3 && has(o.text, "small is a 32-bit program"));
  o = run("", "\"" + gTool + "\" -- \"" + gAsker + "\" open Assets/hero.png");   // only one can watch
  SEE(o, has(o.text, "this system does not allow watching a program") && has(o.text, "exit code 2"));

  // signals: Ctrl+C is for the program, and whoever stops us still gets the report
  o = ask("parent 2 parent 3 open Assets/Hero.png");
  SEE(o, o.code == 1 && has(o.program, "Hero.png no"));
  o = ask("open Assets/hero.png parent 15 sleep 20000");
  SEE(o, o.code == 3 && has(o.text, "killed by signal 15") && has(o.json, "\"time_limit_reached\": false"));
  o = run("--time-limit 1", "sh -c 'trap \"echo bye; exit 0\" TERM; cat Assets/hero.png; sleep 20 & wait'");   // time to clean up
  SEE(o, o.code == 0 && has(o.program, "bye"));
  o = ask("open Assets/hero.png pause x");
  SEE(o, o.code == 0 && has(o.program, "pause x yes"));

  // the right name in one place does not excuse the wrong one in another
  o = ask("open Assets/Hero.png open Assets/hero.png", "--keep-going");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);

  // a second file next to one that differs only in case
  const std::string kSecond = "\"second_file\": true";
  touch("out/log.txt");
  o = ask("stat out/Log.txt make out/Log.txt open out/log.txt open out/Log.txt");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, kSecond) && has(o.json, "\"times\": 2"));
  SEE(o, has(o.text, "makes a second file"));
  o = ask("make out/Log.txt make out/log.txt");   // both are there now
  SEE(o, o.code == 0);
  fs::remove("out/Log.txt");
  o = ask("make out/tmp1 rename out/tmp1:out/LOG.txt mkdir Out");
  SEE(o, o.code == 1 && count(o.json, kSecond) == 2 && has(o.json, "\"asked\": \"Out\", \"on_disk\": \"out\""));
  fs::remove("out/LOG.txt");
  fs::remove("Out");
  o = ask("rename out/log.txt:out/Log.txt open out/Log.txt");   // still one file
  SEE(o, o.code == 0 && count(o.json, kNote) == 0);
  o = ask("rename out/log.txt:out/x.txt");
  SEE(o, o.code == 1 && !has(o.json, kSecond));
  o = ask("make OUT/new.txt", "--keep-going");
  SEE(o, o.code == 1 && !has(o.json, kSecond) && fs::exists("out/new.txt"));
  o = ask("rename OUT/new.txt:OUT/two.txt open out/two.txt", "--keep-going");
  SEE(o, o.code == 1 && count(o.json, kBad) == 2 && has(o.program, "rename OUT/new.txt:OUT/two.txt yes"));

  // deleting, and changing the rights
  fs::remove_all("out");
  touch("out/log.txt");
  o = ask("remove out/Log.txt remove Out/log.txt mode out/LOG.txt");
  SEE(o, o.code == 1 && count(o.json, kBad) == 3);
  o = ask("remove out/Log.txt", "--keep-going");
  SEE(o, o.code == 1 && fs::exists("out/log.txt"));
  o = ask("remove out/Log.txt remove out/log.txt");   // cleans up both spellings
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);

  // the corrected name must not stay behind
  o = ask("same Assets/Hero.png same Assets/Hero.png thread Assets/HERO.png fork Assets/HERO.png", "--keep-going");
  SEE(o, count(o.program, "yes") == 6 && has(o.json, "\"times\": 2"));

  o = ask("storm Assets/Hero.png", "--keep-going");
  SEE(o, has(o.program, "png yes") && has(o.json, "\"times\": 1600"));

  // a bad pointer is the program's own business
  o = ask("open Assets/hero.png null x long x");
  SEE(o, o.code == 0);
  o = ask("open Assets/hero.png uring x");
  SEE(o, o.code == 0 && has(o.program, "uring x no"));
  o = ask("open Assets/hero.png notify assets");   // watching a folder that is not there fails on Linux
  SEE(o, o.code == 1 && has(o.program, "notify assets no") && has(o.json, "\"asked\": \"assets\""));
  o = ask("statfs Assets/Hero.png xattr Assets/TREE.png label assets");
  SEE(o, o.code == 1 && count(o.json, kBad) == 3);
  o = ask("statfs Assets/hero.png xattr Assets/tree.png label Assets xattr Assets/none.png");
  SEE(o, o.code == 0 && number(o.json, "requests_under_root") >= 4);
  o = ask("statfs Assets/Hero.png xattr Assets/TREE.png label Assets/HERO.png", "--keep-going");
  SEE(o, o.code == 1 && count(o.program, " yes") == 3);
  o = ask("handle Assets/Hero.png tree Assets/TREE.png attr assets");
  SEE(o, o.code == 1 && count(o.json, kBad) == 3);
  o = ask("handle Assets/hero.png tree Assets/tree.png attr Assets handle Assets/none.png");
  SEE(o, o.code == 0 && number(o.json, "requests_under_root") >= 4);
  o = ask("handle Assets/Hero.png tree Assets/TREE.png attr Assets/HERO.png", "--keep-going");
  SEE(o, o.code == 1 && count(o.program, " yes") == 3);

  // the name of a socket is a file too
  o = ask("bind Assets/s connect Assets/s");
  SEE(o, o.code == 0 && count(o.program, " yes") == 2 && number(o.json, "requests_under_root") == 2);
  o = ask("connect Assets/S connect assets/s bind assets/t");
  SEE(o, o.code == 1 && count(o.json, kBad) == 3 && count(o.program, " no") == 3);
  SEE(o, count(o.json, "\"call\": \"connect\"") == 2 && count(o.json, "\"call\": \"bind\"") == 1);
  fs::create_symlink("S", "Assets/way.s");
  o = ask("connect Assets/way.s");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/S\"") && has(o.json, "\"link\": \"Assets/way.s\""));
  fs::remove("Assets/way.s");
  o = ask("bind Assets/S");
  SEE(o, o.code == 1 && has(o.json, kSecond));
  fs::remove("Assets/S");
  o = ask("bind assets/t connect Assets/T", "--keep-going");
  SEE(o, o.code == 1 && count(o.json, kBad) == 2 && count(o.program, " yes") == 2);
  fs::remove("Assets/s");
  fs::remove("Assets/t");
  // and single messages
  fs::current_path(work.parent_path());
  outside("mail project/Assets/box=project");
  while (!fs::exists("project/Assets/box")) usleep(1000);
  fs::current_path(work);
  o = ask("send Assets/Box");
  SEE(o, o.code == 1 && has(o.json, "\"asked\": \"Assets/Box\"") && has(o.json, "\"call\": \"sendto\"") && !has(o.text, "already running"));
  o = ask("send Assets/box send Assets/box sleep 300");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  o = ask("connect Assets/Box send Assets/Box sleep 300", "--keep-going");   // the daemon is behind the corrected name
  SEE(o, o.code == 1 && has(o.text, "already running and did part of the work"));
  if (std::system(("\"" + gAsker + "\" stop Assets/box >/dev/null").c_str())) std::puts("cannot stop the server");
  fs::remove("Assets/box");

  // a daemon at work while we look for the one behind another socket, on a machine with many open files
  fs::current_path(work.parent_path());
  outside("mail box=project");
  outside("named socket5=/tmp");
  outside("crowd crowd");
  while (!fs::exists("box") || !fs::exists("socket5") || !fs::exists("crowd.up")) usleep(1000);
  fs::current_path(work);
  for (int i = 0; i < 3; ++i) {
    o = ask("open Assets/hero.png send ../box tell n:../socket5");
    SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  }
  fs::remove("../crowd");
  ask("stop ../box tell q:../socket5");

  // the first line of a script, which only the kernel reads
  fs::create_directories("tools");
  fs::create_symlink("/bin/sh", "tools/shell");
  auto script = [&](const std::string& name, const std::string& first) {
    std::ofstream(name) << first << "\nexit 0\n";
    fs::permissions(name, fs::perms::owner_all);
  };
  const std::string front = has(work.string(), " ") ? "" : work.string() + "/";   // that line ends at a space
  script("tools/right", "#!" + front + "tools/shell -e");
  script("tools/wrong", "#! " + front + "tools/Shell -e");
  script("tools/near", "#!tools/Shell");
  script("tools/twice", "#!tools/wrong");
  script("tools/none", "#!tools/nothing");
  fs::create_symlink("Shell", "tools/by");
  script("tools/linked", "#!tools/by");
  o = run("", "tools/right");
  SEE(o, o.code == 0 && number(o.json, "requests_under_root") >= 2);
  for (const char* name : {"wrong", "near", "twice", "linked"}) {
    o = run("", "sh -c 'tools/" + std::string(name) + "; true'");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1 && has(o.json, "\"asked\": \"tools/Shell\", \"on_disk\": \"tools/shell\", \"call\": \"execve\""));
  }
  o = run("", "sh -c 'cat tools/wrong; tools/none; true'");
  SEE(o, o.code == 0 && count(o.json, kNote) == 0);

  o = ask("open Assets/hero.png crash x");
  SEE(o, o.code == 3 && has(o.text, "signal 11"));
  o = ask("open Assets/hero.png daemon busy");
  SEE(o, o.code == 3 && has(o.text, "in the background were stopped: asker"));
  for (const char* first : {"", "sleep 0.1; "}) {   // the shell is gone before the one it started asks for anything
    o = run("", "sh -c '(" + std::string(first) + "cat Assets/Hero.png; true) &'");
    SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  }
  o = ask("open Assets/hero.png daemon idle");
  SEE(o, o.code == 0);
  o = ask("open Assets/hero.png daemon early sleep 300");   // it worked before, not now
  SEE(o, o.code == 0);
  o = ask("open Assets/hero.png daemon idle daemon brief");   // the one that worked came to its end
  SEE(o, o.code == 0);
  o = ask("open Assets/hero.png tell d:../socket");   // "tmux ls" does this
  SEE(o, o.code == 0 && has(o.program, "../socket yes") && !has(o.text, "already running"));
  o = ask("open Assets/hero.png tell o:../socket");
  SEE(o, o.code == 0 && has(o.program, "../socket yes") && !has(o.text, "already running"));
  o = ask("open Assets/hero.png tell c:../socket sleep 300");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  o = ask("open Assets/hero.png tell i:../socket");
  SEE(o, o.code == 3);
  o = ask("open Assets/hero.png tell n:../socket tell q:../socket");   // it still watches the folder
  SEE(o, o.code == 0 && has(o.text, "already running in this project"));

  // a file that it keeps open, a socket that has no file, and a neighbor that nobody asked
  outside("named ../socket4=.");
  while (!fs::exists("../socket4")) usleep(1000);
  fs::current_path(work.parent_path());
  outside("named @hidden=project");
  fs::current_path(work);
  o = ask("open Assets/hero.png tell n:../@hidden");
  SEE(o, o.code == 0 && has(o.program, "../@hidden yes") && has(o.json, "\"hints\": []"));
  o = ask("open Assets/hero.png tell f:../@hidden sleep 300 tell q:../@hidden");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  ask("tell q:../socket4");
  outside("serve ../port8=.");
  while (!fs::exists("../port8")) usleep(1000);
  o = ask("open Assets/hero.png faraway ../port8");   // the same number, but on another machine
  SEE(o, o.code == 0 && has(o.json, "\"hints\": []"));
  ask("tell q:../port8");

  // the client's way to the socket need not be the server's, and folders have spaces
  fs::create_directory("../a daemon");
  fs::create_directory_symlink("a daemon", "../var");
  fs::current_path(work.parent_path());
  outside("named \"a daemon/socket=project\"");
  fs::current_path(work);
  o = ask("open Assets/hero.png tell \"w:../a daemon/socket\"");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  for (const char* way : {"../a daemon/socket.s", "../var/socket.s"}) {
    std::ofstream("../way") << fs::absolute(way).lexically_normal().string();
    o = ask("open Assets/hero.png tell w:../way");
    SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
    std::ofstream("../way") << way;
    o = ask("open Assets/hero.png tell w:../way");
    SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  }
  ask("tell q:../way");

  // the daemon ends, and one of our own processes gets its number
  fs::current_path(work.parent_path());
  outside("named socket3=project");
  while (!fs::exists("socket3")) usleep(1000);
  fs::current_path(work);
  o = ask("open Assets/hero.png inherit ../socket3.s");
  SEE(o, !has(o.text, "already running"));
  if (has(o.program, "inherit ../socket3.s no")) std::puts("only root can choose the number of a process, that test is left out");

  // a process that is killed while it asks is no gap
  o = ask("mortal Assets/hero.png");
  SEE(o, o.code == 0 && number(o.json, "requests_under_root") >= 300);

  // a pipe made with mkfifo leads to a daemon as well
  fs::current_path(work.parent_path());
  outside("fifo pipe=project");
  fs::current_path(work);
  o = ask("open Assets/hero.png tell n:../pipe");
  SEE(o, o.code == 0 && has(o.program, "../pipe yes") && has(o.json, "\"hints\": []"));
  for (int i = 0; i < 3; ++i) {
    o = ask("open Assets/hero.png tell w:../pipe");
    SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  }
  o = ask("open Assets/hero.png drop w:../pipe.in sleep 400");   // no second pipe that could give it away
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  if (std::system("cat ../pipe.out >/dev/null")) std::puts("no answer from the server");
  ask("tell q:../pipe");
  // one that never closes its end
  fs::current_path(work.parent_path());
  outside("keptfifo pipe2=project");
  fs::current_path(work);
  while (!fs::exists("../pipe2")) usleep(1000);
  o = ask("open Assets/hero.png drop w:../pipe2.in sleep 400");
  SEE(o, o.code == 3 && has(o.text, "already running and did part of the work"));
  if (std::system("cat ../pipe2.out >/dev/null")) std::puts("no answer from the server");
  ask("tell q:../pipe2");
  // but not to those that wait for us, such as make with its jobs
  CHECK(!std::system("mkfifo ../jobs"));
  o = run("", "sh -c 'cat Assets/hero.png; (sleep 0.2; echo x > ../jobs) & cat ../jobs; wait'");
  SEE(o, o.code == 0 && has(o.json, "\"hints\": []"));
  // nor to the one that started us with such a pipe in its hand, as make does
  int began = std::system(("exec 5<>../jobs; \"" + gTool + "\" --json ../out.json -- sh -c 'cat Assets/hero.png; echo x > ../jobs' >../out.txt 2>../err.txt").c_str());
  o = {WEXITSTATUS(began), slurp("../err.txt"), slurp("../out.json"), slurp("../out.txt")};
  SEE(o, o.code == 0 && has(o.json, "\"hints\": []"));

  // "unshare -pf" without --mount-proc: every number in /proc is another process there. We found nothing and called it clean.
  if (std::system("unshare -rpf true 2>/dev/null")) std::puts("no process namespaces here, their test is left out");
  else for (const char* options : {"", "--keep-going "}) {
    began = std::system(("unshare -rpf \"" + gTool + "\" " + options + "-- cat Assets/Hero.png >../out.txt 2>../err.txt").c_str());
    o = {WEXITSTATUS(began), slurp("../err.txt"), "", slurp("../out.txt")};
    SEE(o, o.code == 2 && has(o.text, "/proc"));
  }

  // Whoever started us may have blocked the signals that we live on. A shell would open them again, so there is none here.
  auto blocked = std::chrono::steady_clock::now();
  pid_t closed = fork();
  if (!closed) {
    sigset_t ours;
    sigemptyset(&ours);
    sigaddset(&ours, SIGALRM);
    sigaddset(&ours, SIGTERM);
    sigprocmask(SIG_BLOCK, &ours, nullptr);
    if (!freopen("../err.txt", "w", stderr)) _exit(9);
    execl(gTool.c_str(), gTool.c_str(), "--json", "../out.json", "--time-limit", "1", "--", gAsker.c_str(), "open", "Assets/hero.png", "sleep", "9000", nullptr);
    _exit(9);
  }
  waitpid(closed, &began, 0);
  o = {WEXITSTATUS(began), slurp("../err.txt"), slurp("../out.json"), ""};
  SEE(o, o.code == 0 && std::chrono::steady_clock::now() - blocked < std::chrono::seconds(6));

  // "server & exec rspathcase -- ..." makes the server our child. Nobody asked us to wait for it, or to stop it.
  for (const char* limit : {"", "--time-limit 1 "}) {
    auto begin = std::chrono::steady_clock::now();
    began = std::system(("sleep 9 & echo $! >../sleeper; exec \"" + gTool + "\" --json ../out.json " + limit + "-- sh -c 'cat Assets/hero.png; " +
                         (*limit ? "sleep 20" : "true") + "' >../out.txt 2>../err.txt").c_str());
    o = {WEXITSTATUS(began), slurp("../err.txt"), slurp("../out.json"), slurp("../out.txt")};
    SEE(o, o.code == 0 && std::chrono::steady_clock::now() - begin < std::chrono::seconds(6));
    CHECK(!std::system("kill $(cat ../sleeper)"));
  }

  // a process that starts while the others are stopped has to go as well
  for (int i = 0; i < 4; ++i) {
    auto begin = std::chrono::steady_clock::now();
    o = ask("open Assets/hero.png hop 2900:9000", "--time-limit 1");
    SEE(o, std::chrono::steady_clock::now() - begin < std::chrono::seconds(6));
  }

  // reading a folder again for each new file in it took nine seconds here
  auto filling = std::chrono::steady_clock::now();
  o = ask("mkdir many fill many:6000 open many/F7");
  SEE(o, o.code == 1 && std::chrono::steady_clock::now() - filling < std::chrono::seconds(4));
  fs::remove_all("many");

  o = run("", "sh -c 'touch conftest.cif; test -f CONFTEST.CIF; rm conftest.cif'");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  // it has to learn the truth
  o = run("--keep-going", "sh -c 'touch conftest.cif; test -f CONFTEST.CIF && echo blind; rm conftest.cif'");
  SEE(o, o.code == 0 && count(o.json, kNote) == 1 && !has(o.program, "blind"));
  o = run("", "sh -c 'touch conftest.cif; cat CONFTEST.CIF; rm conftest.cif'");
  SEE(o, o.code == 1);
  // a file gets other letters by another program, and then the old name is wrong
  touch("Assets/song.ogg");
  o = run("--keep-going", "sh -c 'mv Assets/song.ogg Assets/Song.ogg; cat Assets/song.ogg'");
  SEE(o, o.code == 1 && has(o.program, "x"));
  // a check that has nothing to do with the name before it is helped as always
  o = ask("open Assets/Song.ogg open Assets/hero.png stat Assets/song.ogg", "--keep-going");
  SEE(o, has(o.program, "stat Assets/song.ogg yes"));
  fs::remove("Assets/Song.ogg");
  o = run("", "sh -c 'cat Assets/hero.png; cat Assets/Hero.png; true'");
  SEE(o, o.code == 1);

  // what the user typed must not start a line that GitHub obeys
  for (const char* wrong : {"--root 'x\n::warning::y' -- true", "--json 'no/x\n::warning::y' -- true", "'--x\n::warning::y' -- true", "-- 'x\n::warning::y'"}) {
    int code = std::system(("\"" + gTool + "\" --github " + wrong + " >../out.txt 2>../err.txt").c_str());
    o = {WIFEXITED(code) ? WEXITSTATUS(code) : -1, slurp("../err.txt"), "", slurp("../out.txt")};
    SEE(o, o.code == 2 && has(o.text, "warning") && !has(o.text + o.program, "\n::"));
  }

  // NuGet asks for the folder it stands in, in small letters. The way to the project may be in small letters already.
  auto small = [](std::string path) {
    for (char& c : path) c = (char)std::tolower((unsigned char)c);
    return "\"" + path + "\"";
  };
  const std::string sub = (work / "Assets").string();
  for (const char* options : {"", "--keep-going"}) {
    o = ask("cd Assets stat \"" + sub + "\" stat " + small(sub), options);
    SEE(o, o.code == 0 && count(o.json, kNote) == 1 && has(o.program, "assets no"));
  }
  fs::create_directories("../MyApp");
  fs::current_path("../MyApp");
  o = ask("stat " + small(fs::current_path().string()));   // the project folder itself
  SEE(o, o.code == 0 && count(o.json, kNote) == 1);
  fs::current_path(work);
  o = ask("stat \"" + sub + "\" stat \"" + (work / "assets").string() + "\"");   // it stands somewhere else
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
  o = ask("cd Assets stat ../assets");
  SEE(o, o.code == 1 && count(o.json, kBad) == 1);
#endif

  // --read runs nothing
  auto plain = [](const std::string& options) {
    fs::remove("../out.json");
    std::string line = "\"" + gTool + "\" " + options + " >../out.txt 2>../err.txt";
#ifdef _WIN32
    line = "\"" + line + "\"";
#endif
    int st = std::system(line.c_str());
#ifndef _WIN32
    st = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
    std::string text = slurp("../err.txt");
    std::erase(text, '\r');
    return Out{st, text, slurp("../out.json"), slurp("../out.txt")};
  };
  fs::create_directories("../texts/sub/Assets");
  fs::current_path("../texts");
  touch("sub/Assets/hero.png");
  std::ofstream("sub/game.py") << "\nload('Assets/Hero.png')\n";
  o = plain("--read --json ../out.json");
  SEE(o, o.code == 1 && has(o.text, "mismatch  written    Assets/Hero.png\n") && has(o.text, "in         sub/game.py:2\n") && has(o.json, "\"on_disk\": \"sub/Assets/hero.png\""));
  SEE(o, o.program.empty());
  o = plain("--read --root sub --github");
  SEE(o, o.code == 1 && has(o.program, "::error file=game.py,line=2,"));
#ifndef _WIN32
  const std::string top = "GITHUB_WORKSPACE=\"$PWD\" ";
  o.code = std::system((top + "\"" + gTool + "\" --read --root sub --github >../out.txt 2>../err.txt").c_str());
  o.program = slurp("../out.txt");
  SEE(o, has(o.program, "::error file=sub/game.py,line=2,"));
  if (geteuid()) {
    touch("sub/locked/x.txt");
    fs::permissions("sub/locked", fs::perms::none);
    o = plain("--read --root sub --ignore \"Assets/*\"");
    SEE(o, o.code == 3 && has(o.text, "could not read locked"));
    fs::permissions("sub/locked", fs::perms::owner_all);
  }
  fs::create_directory_symlink("..", "sub/up");   // a link is not followed, so this ends
  fs::create_symlink("game.py", "sub/other.py");
  CHECK(mkfifo("sub/pipe.txt", 0600) == 0);       // opening it would wait forever
  o = plain("--read");
  SEE(o, o.code == 1 && has(o.text, "in         sub/game.py:2\n"));
#endif
  // --patch writes one new file and nothing else
  std::ofstream("sub/lines.py", std::ios::binary) << "1\r\nload('Assets/Hero.png')\r\nend";
  o = plain("--read --root sub --patch \"../the names.patch\"");
  SEE(o, o.code == 1 && has(o.text, "corrections of 2 names in 2 files") && slurp("sub/lines.py") == "1\r\nload('Assets/Hero.png')\r\nend");
  o = plain("--read --root sub --patch \"../the names.patch\"");   // an older one may go
  SEE(o, o.code == 1);
  if (std::system("git --version") == 0) {
    fs::current_path("sub");
    CHECK(std::system("git apply -p1 --whitespace=nowarn \"../../the names.patch\"") == 0);
    fs::current_path("..");
    CHECK(slurp("sub/lines.py") == "1\r\nload('Assets/hero.png')\r\nend" && has(slurp("sub/game.py"), "load('Assets/hero.png')"));
    o = plain("--read --root sub");
    SEE(o, o.code == 0);
  } else std::puts("no git here, so git apply was left out");
  std::ofstream("sub/game.py") << "\nload('Assets/Hero.png')\n";
  fs::remove("sub/lines.py");
  std::ofstream("empty.txt").close();
  for (const char* file : {"sub/game.py", "empty.txt", "sub"}) {
    const std::string before = fs::is_directory(file) ? "" : slurp(file);
    o = plain(std::string("--read --patch ") + file);
    SEE(o, o.code == 2 && (fs::is_directory(file) || slurp(file) == before));
  }
  fs::remove("empty.txt");
  o = plain("--read --patch none/x.patch");
  SEE(o, o.code == 2 && has(o.text, "cannot write"));
  o = plain("--read --json ../same.txt --patch ../same.txt");
  SEE(o, o.code == 2 && has(o.text, "two different files") && !fs::exists("../same.txt"));
  // an older report stays when the command is refused
  o = plain("--read --json ../old.json");
  const std::string old = slurp("../old.json");
  o = plain("--read --json ../old.json --patch sub/game.py");
  SEE(o, o.code == 2 && has(old, "\"mode\": \"read\"") && slurp("../old.json") == old);
#ifndef _WIN32
  for (auto [name, shown] : {std::pair{"'o$(x) 1.patch'", "'o$(x) 1.patch'"}, {"./-o.patch", " ./-o.patch"}, {"=-o.patch", " ./-o.patch"}, {"\"it's.patch\"", "'it'\\''s.patch'"}}) {
    o = plain(std::string("--read --patch") + (*name == '=' ? "" : " ") + name);
    SEE(o, o.code == 1 && has(o.text, std::string("--whitespace=nowarn ") + (*shown == ' ' ? shown + 1 : shown) + "\n"));
  }
  for (const char* f : {"o$(x) 1.patch", "-o.patch", "it's.patch"}) fs::remove(f);
  fs::create_symlink("nowhere.py", "sub/link.patch");
  o = plain("--read --patch sub/link.patch");
  SEE(o, o.code == 2 && !fs::exists("sub/nowhere.py"));
  fs::remove("sub/link.patch");
#endif
  o = plain("--read --ignore *.py");
  SEE(o, o.code == 0 && has(o.text, "no mismatch in the names we could read"));
  o = plain("--read --root sub/Assets");
  SEE(o, o.code == 0);
  o = plain("--read -- true");
  SEE(o, o.code == 2 && has(o.text, "--read runs no command"));
  o = plain("--read --keep-going");
  SEE(o, o.code == 2 && has(o.text, "need a command"));
  o = plain("--read --root none");
  SEE(o, o.code == 2);
  fs::create_directories("empty");
  o = plain("--read --root empty");
  SEE(o, o.code == 3 && has(o.text, "there is no text file"));
  for (int i = 0; i < 2; ++i) {   // our own report is none
    o = plain("--read --root empty --json empty/report.json");
    SEE(o, o.code == 3 && has(o.text, "there is no text file"));
  }

  // --patch after a run gives files the name that the program asked for
  const bool git = std::system("git --version") == 0;
  fs::create_directories("ren/sub/Low");
  fs::current_path("ren");
  if (git) CHECK(std::system("git init -q .") == 0);
  fs::current_path("sub");
  for (const char* f : {"Door_1.ogg", "Hero.png", "Tree.png", "Fish.png", "Fish.png.meta", "Up.txt", "Two.ogg", "Low/x.csv", "Drop 9.wav"}) std::ofstream(f) << "content of " << f;
  std::ofstream("levels.json") << "{\n\"pictures\": [\"Hero\"]}";
  std::ofstream("play.py") << "f('drop 9.wav') # Drop 9.wav\n";
  std::ofstream("Up.txt") << "x";
  o = ask("open door_1.ogg open hero.png open Tree.png open tree.png open fish.png open two.ogg open TWO.ogg open up.txt open low/x.csv open \"drop 9.wav\" make New.txt open new.txt", "--patch ../../new.patch");
  auto stays = [&](const std::string& name, const std::string& why) {
    const size_t at = o.json.find("\"asked\": \"" + name + "\"");
    return at != std::string::npos && has(o.json.substr(at, o.json.find('\n', at) - at), "\"in_patch\": false, \"left_out\": \"because " + why);
  };
  SEE(o, o.code == 1 && has(o.text, "rspathcase: 3 files get their new name in ") && count(o.json, "\"in_patch\": true") == 3);
  SEE(o, stays("hero.png", "levels.json:2 may need") && stays("tree.png", "the run also used") && stays("fish.png", "Fish.png.meta belongs"));
  SEE(o, stays("two.ogg", "the run asked for it under more") && stays("low/x.csv", "the name of a folder"));
  SEE(o, stays("new.txt", "the run makes this file itself"));
  if (git) {
    // The root is only a part of the repository, and the program lies next to it.
    std::ofstream("Bell.wav") << "x";
    std::ofstream("../ring.py") << "\nplay('sub/Bell.wav')\n";
    o = ask("open bell.wav", "--patch ../../other.patch");
    SEE(o, stays("bell.wav", "../ring.py:2 may need"));
    // Some keep their whole home folder in a repository, which knows nothing of the project in there.
    CHECK(std::system("git add ../ring.py") == 0);
    o = ask("open bell.wav", "--patch ../../other.patch");
    SEE(o, count(o.json, "\"in_patch\": true") == 1);
    CHECK(std::system("git add Hero.png") == 0);
    o = ask("open bell.wav", "--patch ../../other.patch");
    SEE(o, stays("bell.wav", "../ring.py:2 may need"));
    CHECK(std::system("git rm -q --cached Hero.png ../ring.py") == 0);
    fs::remove("../ring.py");
    o = ask("open bell.wav", "--patch ../../other.patch");
    SEE(o, count(o.json, "\"in_patch\": true") == 1);
    fs::remove("Bell.wav");
    CHECK(std::system("git config core.ignorecase true") == 0);   // as on Windows. The next machine with Linux tells the letters apart
    // Git LFS would take the picture under its old name and write its own small text under the new one. And what a new name brings under
    // .gitignore is missing from the next commit.
    for (const char* f : {"Big.PNG", "Pic.JPG", "Odd.JPG", "Map.TGA", "Low/Key.TGA", "Low/Lid.TGA"}) std::ofstream(f) << "content of " << f;
    std::ofstream(".gitattributes") << "*.PNG filter=lfs\n";
    std::ofstream(".gitignore") << "# *.tga\n*.jpg\n!Odd.jpg\n*.JPG\n/map.tga\nLow/k*.tga\nlid.tga/\n";
    o = ask("open Big.png open Pic.jpg open map.tga open Low/key.tga open Low/lid.TGA", "--patch ../../other.patch");
    SEE(o, stays("Big.png", "Git LFS looks after only one") && !stays("Pic.jpg", ".gitignore") && stays("map.tga", ".gitignore leaves out") && stays("Low/key.tga", ".gitignore leaves out") && count(o.json, "\"in_patch\": true") == 2);
    std::ofstream(".gitignore") << "*.jpg\n!Odd.jpg\nLow/key.*\nmy pic.*   \n";
    std::ofstream("My pic.gif") << "x";
    o = ask("open Pic.jpg open Odd.jpg open Low/key.TGA open \"my pic.gif\"", "--patch ../../other.patch");
    SEE(o, stays("Pic.jpg", ".gitignore leaves out") && stays("Low/key.TGA", ".gitignore leaves out") && stays("my pic.gif", ".gitignore leaves out") && count(o.json, "\"in_patch\": true") == 1);
    for (const char* f : {"Big.PNG", "Pic.JPG", "Odd.JPG", "Map.TGA", "Low/Key.TGA", "Low/Lid.TGA", ".gitattributes", ".gitignore", "My pic.gif"}) fs::remove(f);
#ifndef _WIN32
    CHECK(std::system("git config core.ignorecase false") == 0);
#endif
  }
  // Code is named in ways that no list of names shows, and so are files without an ending.
  std::ofstream("Tool.h") << "x";
  std::ofstream("License") << "x";
  o = ask("open tool.h open license", "--patch ../../other.patch");
  SEE(o, stays("tool.h", "it is program code") && stays("license", "it has no ending") && has(o.text, "there is no new name for a file"));
#ifndef _WIN32   // where "low" is "Low", and nobody looks in a second folder
  // Git refuses a whole patch with a name behind a link, and the same file may have been asked for by both ways.
  fs::create_directory_symlink("Low", "way");
  for (const char* f : {"Low/One.ogg", "Low/Six.ogg", "Low/Ten.ogg"}) std::ofstream(f) << "x";
  o = ask("open way/one.ogg open Low/six.ogg open way/Six.ogg open Low/ten.ogg open way/TEN.ogg", "--patch ../../other.patch");
  SEE(o, stays("way/one.ogg", "the way there goes through a link") && stays("Low/six.ogg", "the run also used") && stays("Low/ten.ogg", "the run asked for it under more"));
  o = ask("open way/one.ogg open Low/one.ogg", "--patch ../../other.patch");
  SEE(o, stays("way/one.ogg", "the way there goes through a link") && count(o.json, "\"in_patch\": true") == 1);
  fs::create_symlink("Low/One.ogg", "icon.ogg");
  o = ask("open Low/one.ogg", "--patch ../../other.patch");
  SEE(o, stays("Low/one.ogg", "icon.ogg may need the name"));
  fs::remove("icon.ogg");
  fs::remove("way");
  // What is a note without --strict stays a doubt.
  fs::create_directories("low");
  std::ofstream("low/Conf.csv") << "x";
  std::ofstream("conf.csv") << "x";
  o = ask("open low/conf.csv open conf.csv", "--strict --patch ../../other.patch");
  SEE(o, stays("low/conf.csv", "without --strict this is a note"));
  fs::remove("conf.csv");
#endif
  CHECK(fs::exists("Door_1.ogg") && slurp("Hero.png") == "content of Hero.png");
  const std::string patch = slurp("../../new.patch"), below = git ? "sub/" : "";
  if (git) CHECK(has(patch, "\nrename from sub/Door_1.ogg\nrename to sub/door_1.ogg\n") && has(patch, "\nrename from sub/Drop 9.wav\nrename to sub/drop 9.wav\n") && has(patch, "\nrename to sub/up.txt\n"));
  if (git) {
#ifdef _WIN32
    CHECK(std::system("git add -A") == 0 && std::system("git apply --cached -p1 ../../new.patch") == 0 && std::system("git ls-files > ../../list.txt") == 0);
    CHECK(has(slurp("../../list.txt"), "door_1.ogg") && has(slurp("../../list.txt"), "drop 9.wav") && has(slurp("../../list.txt"), "Hero.png"));
#else
    CHECK(std::system("git apply -p1 --whitespace=nowarn ../../new.patch") == 0);
    CHECK(slurp("door_1.ogg") == "content of Door_1.ogg" && slurp("drop 9.wav") == "content of Drop 9.wav" && !fs::exists("Door_1.ogg") && fs::exists("Hero.png"));
    o = ask("open door_1.ogg open up.txt open \"drop 9.wav\"", "--patch ../../new.patch");
    SEE(o, o.code == 0 && has(o.text, "there is no new name for a file in"));
#endif
  }
  o = ask("open levels.json", "--patch levels.json");
  SEE(o, o.code == 2 && has(slurp("levels.json"), "Hero"));
  fs::current_path("../..");

  fs::current_path(work.parent_path().parent_path());
  fs::remove_all(work.parent_path());
  return done();
}
