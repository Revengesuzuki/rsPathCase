#pragma once
#include <string>

#include "options.hpp"
#include "read.hpp"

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
  bool patch = false;                    // --patch was given
  std::uint64_t renamed = 0;             // files with a new name in there
  std::vector<std::string> gitNotes;     // what git would do to the patch besides applying it
  ExitCode code = kClean;
};

std::string endsNote(bool windows, std::uint64_t files);   // git changes line ends

ExitCode codeOf(const ReadResult& r, bool strict);

Report makeReport(const Options& o, const Disk& disk, Recorder& rec, const WatchResult& run);
// Without control characters, so a name can neither steer the terminal nor start a line that GitHub obeys.
std::string printable(const std::string& s);
std::string asText(const Report& r, const std::string& patchFile = "");
std::string asText(const ReadResult& r, bool strict, const std::string& patchFile = "");
std::string asJson(const Report& r);
std::string asJson(const ReadResult& r, bool strict, bool patch = false);
std::string asAnnotations(const Report& r);   // GitHub workflow commands
std::string asAnnotations(const ReadResult& r, bool strict);
std::string asSummary(const Report& r);       // Markdown for the run page
std::string asSummary(const ReadResult& r, bool strict, bool patch = false);
