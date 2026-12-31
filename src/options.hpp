#pragma once
#include <string>
#include <vector>

#include "watch.hpp"

struct Options {
  WatchOptions watch;
  std::string root = ".";
  std::string json;
  std::string patch;   // with read: where the corrections go
  std::vector<std::string> ignore;
  bool read = false;   // look into the text files and run nothing
  bool strict = false;
  bool github = false;
  bool help = false, version = false;
  std::string error;
};

Options parseOptions(const std::vector<std::string>& args);
extern const char* const kUsage;
