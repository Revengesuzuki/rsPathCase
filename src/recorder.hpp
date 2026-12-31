// Collects path requests and decides which of them are case mismatches.
#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "disk.hpp"

struct Request {
  int process = 0;          // unique per process, never reused
  int parent = 0;           // Linux: the watched process that started it, 0 when there is none
  std::string program;
  std::string path;         // absolute, spelled as the program asked
  const char* call = "";
  bool checkOnly = false;   // stat, access and friends
  bool creates = false;     // would make the file if its folder were there
  bool removes = false;     // Linux: deletes the file or the folder
  bool loads = false;       // Windows itself opens a library for the program
  bool starts = false;      // Windows itself opens a program to run it, so a right name here explains nothing
  std::string link;         // what the program asked for, when a link led from there to path
  std::string from;         // the old name when this is the new name of a rename
  bool follows = true;      // Windows: a link at the end of the path counts as well
  bool found = false;       // the system found something under that name
  bool mainThread = false;  // others may look for several files at once
  bool own = false;         // Windows: the program lies in the project itself
  std::function<std::string()> standsIn;   // Linux: the current folder of the program
  std::function<bool(const std::string&)> given;   // did the program get this spelling of a folder from outside
};

struct Finding {
  std::string asked, real;  // relative to the root when possible
  std::string call, program;
  std::uint64_t times = 0;
  std::string note;         // empty for a mismatch, otherwise why it is harmless
  std::string link;         // the path that led there through a link
  bool second = false;      // made a new file next to one that differs only in case
  bool renamed = false;     // the patch gives the file the asked name
  std::string stays;        // or why it does not
  std::string doubt;        // the note that --strict made a mismatch of
};

class Recorder {
 public:
  Recorder(Disk& disk, std::vector<std::string> ignore, bool strict);

  // Returns the on-disk path when the request was wrong only in case and --keep-going may correct it.
  std::string add(Request r);
  // The program just got the real file for its last wrong open, so nothing it does later explains that open.
  void served(int process) {
    if (waits_) processes_[process].recent.pop_back();
    waits_ = false;
  }
  // Shortcut for requests that cannot matter: outside the root, nothing left to explain.
  // The second number is for requests under the root whose names were found right before.
  void pass(int process, std::uint64_t outside = 1, std::uint64_t inside = 0) {
    requests_ += outside + inside;
    inRoot_ += inside;
    processes_[process].requests += outside + inside;
  }
  // About the last request that add() saw. Missing means that no letter case would have helped.
  bool wasRight() const { return right_; }
  bool wasMissing() const { return missing_; }
  bool waiting(int process) const {
    auto it = processes_.find(process);
    return it != processes_.end() && !it->second.recent.empty();
  }
  // For what goes on after the main program has ended.
  void mark() { for (auto& [id, p] : processes_) p.marked = p.requests; }
  bool askedSinceMark(int process) const {
    auto it = processes_.find(process);
    return it != processes_.end() && it->second.requests > it->second.marked;
  }
  std::vector<Finding> findings();   // mismatches first, then notes
  // The files that programs reached under their right names, and those that the run made. Relative to the root, and a folder on the
  // way may be a link.
  std::unordered_set<std::string> used() const {
    std::unordered_set<std::string> all = started_;
    for (auto& [id, p] : processes_) all.insert(p.used.begin(), p.used.end());
    return all;
  }
  const std::unordered_set<std::string>& made() const { return new_; }

  std::uint64_t requests() const { return requests_; }
  std::uint64_t inRoot() const { return inRoot_; }
  std::uint64_t ignored() const { return ignored_; }

 private:
  struct Entry {
    Finding f;
    bool onlyChecks = true;
    std::uint64_t explained = 0, loads = 0, checks = 0, opens = 0;
    std::string why;
    std::set<int> processes, makers;   // who asked for it, and who made it after that
    std::set<int> twins;               // who made it next to the old one and left that there
  };
  struct Miss {               // a recent mismatch that may still be explained
    Entry* entry;
    std::string asked, real, tail;
    std::uint64_t at;
    bool got;                 // the program has the file already, so it had no reason to try another name
    bool lone;                // nobody else searches meanwhile, so it ends when the program reads another file
  };
  struct Process {
    std::uint64_t requests = 0, marked = 0;
    std::deque<Miss> recent;
    std::unordered_set<std::string> used;      // files under the root it reached
    std::unordered_set<std::string> folders;   // those that they are in, and those that it made new files in
    std::unordered_set<std::string> recased;   // the old names of what it gave other letters itself, or deleted
    std::unordered_map<std::string, bool> told;   // names it checked, and whether it heard that they are missing
    std::string last;                          // the right name it asked for last, and at which request
    std::uint64_t lastAt = 0;
    int parent = 0;
    bool keepsNames = false;                   // Git and its kind
    std::string removing;                      // what it wanted to delete just now
    void use(const std::string& path);
    void useFolder(std::string path);
  };

  std::string judge(Request& r);   // the same for every program
  void explain(Process& p, const std::string& path);
  bool rewritesPaths(const Request& r, const Spelling& s) const;
  void wasFree(int process, const std::string& made);
  void tookAway(int process, Process& p);
  static bool branchName(const Process& p, const std::string& program, const std::string& asked, const std::string& real);
  static bool changedItself(const Process& p, const std::string& asked, const std::string& real, bool checkOnly);

  Disk& disk_;
  std::vector<std::string> ignore_;
  bool strict_;
  std::map<std::string, Entry> entries_;
  std::multimap<std::string, Entry*> twins_;   // by the old name
  std::unordered_map<int, Process> processes_;
  std::deque<std::pair<std::string, std::uint64_t>> made_;   // files the run made lately, and at which request
  std::unordered_set<std::string> new_;   // every file that was not there before
  std::unordered_set<std::string> started_;   // Windows: programs under the root that ran under their right names
  std::uint64_t requests_ = 0, inRoot_ = 0, ignored_ = 0;
  bool right_ = false, missing_ = false, waits_ = false;   // about the last request; the third: a later one may explain it
};

bool picture(const std::string& path);   // or a sound, a font, a model or a shader
bool globMatch(const std::string& pattern, const std::string& text);   // * and ?
