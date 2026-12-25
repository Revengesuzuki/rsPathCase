#pragma once
#include <string>

#include "options.hpp"

enum ExitCode { kClean = 0, kMismatch = 1, kCannotRun = 2, kIncomplete = 3 };

struct Report {
  std::string root;
  std::vector<Finding> findings;
  std::uint64_t requests = 0, inRoot = 0, ignored = 0;
  std::vector<std::string> incomplete;   // why a clean result cannot be trusted
  std::vector<std::string> hints;        // worth a look, but no reason to doubt the result
  bool timedOut = false;
  int timeLimit = 0;
  bool keepGoing = false;
  ExitCode code = kClean;
};

Report makeReport(const Options& o, const Disk& disk, const Recorder& rec, const WatchResult& run);
std::string asText(const Report& r);
std::string asJson(const Report& r);
std::string asAnnotations(const Report& r);   // GitHub workflow commands
std::string asSummary(const Report& r);       // Markdown for the run page
