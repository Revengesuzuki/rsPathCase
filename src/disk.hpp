// Finds out how a path is really spelled on disk.
#pragma once
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>

// All paths inside the tool are UTF-8 with forward slashes.
std::filesystem::path toNative(const std::string& utf8);
std::string toUtf8(const std::filesystem::path& p);

#ifdef _WIN32
// The same path in the letters the disk uses. Stays as it is when a link or a network name leads elsewhere.
std::filesystem::path spelledOnDisk(const std::filesystem::path& p);
#endif

// True for a .NET assembly, which Linux opens under the same name. Any other .dll means nothing there.
bool isAssembly(const std::filesystem::path& p);

std::string foldCase(std::string s);   // A to Z only
// True when asked is all capitals or all small letters and even the way to the
// project was changed. A wrong name in the project's own code cannot do that.
bool wholePathRewritten(const std::string& asked, const std::string& root);
// The same for the start of a path, since programs add names of their own to a folder they changed.
// Returns the root as asked, or nothing. Here the drive letter counts, so the caller has to make sure
// that the program did not get this spelling from outside.
std::string changedRoot(const std::string& start, const std::string& root);

struct Spelling {
  enum Kind { Exact, CaseOnly, Missing } kind = Missing;
  std::string real;    // on-disk path, set for CaseOnly
  std::string tail;    // the asked path from the first wrong part on
  bool rewritten = false;   // the program turned the whole path into one case
  std::string changedRoot;  // it may have done so with the path up to the last wrong part
};

class Disk {
 public:
  explicit Disk(std::string root);   // absolute, no trailing slash

  const std::string& root() const { return root_; }
  // True when the path is under the root, whatever its case.
  bool covers(const std::string& path) const;
  // Path relative to the root, "." and ".." folded away.
  std::string shorten(const std::string& path) const;
  Spelling look(const std::string& path);

  // Some disks open Hero.png and hero.png as the same file.
  // Returns false when the answer could not be worked out.
  bool ignoresCase(bool& answer) const;

 private:
  struct Listing {
    std::filesystem::file_time_type stamp;
    std::unordered_set<std::string> names;
    std::unordered_map<std::string, std::string> folded;
  };
  enum Match { None, Same, OtherCase };
  // Looks for one name in a folder. Sets real for OtherCase.
  Match find(const std::string& dir, const std::string& name, std::string& real);

  std::string root_, foldedRoot_;
  std::unordered_map<std::string, Listing> cache_;
};
