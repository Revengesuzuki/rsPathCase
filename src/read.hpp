// Looks for wrong names in the text files of a project, without running anything. It only reads.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Place {
  std::string file;         // relative to the root
  std::uint64_t line = 0;
  const char* why = nullptr;   // why nothing opens a file under that name here
};

struct Written {
  std::string name, real;   // as the file has it, and what the disk has instead
  std::uint64_t others = 0; // more files that would fit as well as real
  std::vector<Place> places;
  bool note() const {
    for (auto& p : places) if (!p.why) return false;
    return true;
  }
};

struct ReadResult {
  std::string root;
  std::vector<Written> findings;   // mismatches first, then notes
  std::uint64_t files = 0;         // text files that were read
  std::uint64_t names = 0;         // written names that fit a file of the project, right or wrong
  std::uint64_t ignored = 0;
  std::uint64_t large = 0;         // text files over the limit
  std::vector<std::string> failed; // could not be read
};

// root is absolute and UTF-8.
ReadResult readProject(const std::string& root, const std::vector<std::string>& ignore);

struct Name { std::string text; const char* why = nullptr; bool include = false; };
// The strings of one line that may be paths. inBlock says whether a comment of several lines is open, and is kept up to date.
std::vector<Name> namesIn(const std::string& line, const std::string& file, bool& inBlock);
