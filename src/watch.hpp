// Runs a program and passes every path it asks for to the recorder.
#pragma once
#include <set>
#include <string>
#include <vector>

#include "recorder.hpp"

struct WatchOptions {
  std::vector<std::string> command;
  int timeLimit = 0;        // seconds, 0 for none
  bool keepGoing = false;   // repeat a mismatched call with the real name
};

struct WatchResult {
  std::string error;              // set when the program could not be watched
  int exitCode = 0;
  int signal = 0;                 // set when a signal killed the program
  bool timedOut = false;
  std::set<std::string> gaps;     // things this run could not see
  std::set<std::string> hints;    // things it may not have seen
};

// Why the run is incomplete when these programs had to be stopped after the main one.
inline std::string leftBehind(const std::set<std::string>& programs) {
  std::string out = "processes still at work in the background were stopped";
  for (auto& p : programs) out += (p == *programs.begin() ? ": " : ", ") + p;
  return out;
}

WatchResult watch(const WatchOptions& options, const Disk& disk, Recorder& recorder);
