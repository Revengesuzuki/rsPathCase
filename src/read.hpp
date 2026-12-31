// Looks for wrong names in the text files of a project, without running anything. It only reads.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct Place {
  std::string file;         // relative to the root
  std::uint64_t line = 0;
  const char* why = nullptr;   // why nothing opens a file under that name here
  bool patched = false;        // the patch corrects it
  const char* refused = nullptr;   // or cannot, because git does this to the file first
};

struct Written {
  std::string name, real;   // as the file has it, and what the disk has instead
  std::uint64_t others = 0; // more files that would fit as well as real
  std::vector<Place> places;
  bool unclear = false;     // one of the others is spelled differently, so nobody can say which spelling is meant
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
  std::string patch;               // for git apply, empty when there is nothing to correct
  std::uint64_t patchedNames = 0, patchedFiles = 0;
  std::vector<std::string> gitNotes; // what git would do to the patch besides applying it
};

// Folders that other programs look after.
bool skippedFolder(const std::string& name);
// A name as git writes it in a patch.
std::string quotedPath(const std::string& path);

// Where a text names one of these files as it is on the disk now, or may do so. The files are given with the name that they would
// get. Comments and running text do not count, tests do. A link that leads to a file and a file that is no text count as well, with line 0.
struct NamedFiles {
  std::map<std::string, Place> places;   // the first place for each file
  std::uint64_t large = 0;
  std::vector<std::string> failed;
};
NamedFiles namedInTexts(const std::string& root, const std::map<std::string, std::string>& files);

// The first line of every patch we write. We know our own files by it.
extern const std::string kPatchStart;

// root is absolute and UTF-8. With patch it also works out how to correct the names. It writes nothing.
ReadResult readProject(const std::string& root, const std::vector<std::string>& ignore, bool patch = false);

struct Name {
  std::string text;
  const char* why = nullptr;
  bool include = false;
  // Where the pieces of text stand in the line: from this place of text on, the letters start at that place of the line.
  std::vector<std::pair<size_t, size_t>> from;
  static constexpr size_t kNowhere = (size_t)-1;   // we added these letters ourselves
};
// The strings of one line that may be paths. inBlock says whether a comment of several lines is open, and is kept up to date.
// With careful a doubtful comment is none.
std::vector<Name> namesIn(const std::string& line, const std::string& file, bool& inBlock, bool careful = false);
