// Programs that were running before the watch and may do work for the watched one, such as a Gradle daemon.
// The system does not show us what they open. We only see that the watched program reached one of them
// and that this one then came to the project.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>

#include "disk.hpp"

// What ties a process to the project right now: its current folder and, unless quick, its open files and child processes.
std::set<std::string> tiesOf(int pid, const Disk& disk, bool quick);
std::uint64_t bornAt(int pid);   // two processes with the same number differ in this, 0 when there is none
std::string nameOf(int pid);
bool startedWith(int pid, const std::string& folder);   // does its command line name this folder
bool names(const std::string& text, const std::string& folder);

class Outside {
 public:
  explicit Outside(const Disk& disk) : disk_(disk) {}
  // Remember how a process stood before it could get any work.
  void known(int pid);
  void reached(int pid);
  void check();
  bool waiting() const { return !open_.empty(); }

  std::set<std::string> gaps() const;    // did work in the project
  std::set<std::string> hints() const;   // was in the project all the time, so we cannot tell

 private:
  struct Before { std::uint64_t born; std::set<std::string> ties; };
  struct Peer { std::string name; std::uint64_t born = 0; bool near = false, worked = false; };
  const Disk& disk_;
  std::map<int, Before> before_;
  std::map<int, Peer> peers_;
  std::set<int> open_;      // reached and not seen at work yet
  unsigned round_ = 0;
};
