// Finds out how a path is really spelled on disk.
#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>

// All paths inside the tool are UTF-8 with forward slashes.
std::filesystem::path toNative(const std::string& utf8);
std::string toUtf8(const std::filesystem::path& p);
// For calls to the system: Windows needs a mark in front of a long path, and "C:" alone is the current folder of that drive.
std::filesystem::path forSystem(const std::string& utf8);

#ifdef _WIN32
// The same path in the letters the disk uses. Stays as it is when a link or a network name leads elsewhere.
std::filesystem::path spelledOnDisk(const std::filesystem::path& p);
// Where it leads in the end. Empty when that cannot be found out.
std::filesystem::path finalPath(const std::filesystem::path& p);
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
  std::string behindLink;   // Windows: the same path with its first link replaced by what the link names
};

class Disk {
 public:
  // Both absolute. The second is another way to the same folder, through a link or a drive letter, or empty.
  explicit Disk(std::string root, std::string otherWay = "");

  const std::string& root() const { return root_; }
  bool hasOtherWay() const { return !otherWay_.empty(); }
  // A path that goes the other way, as if it had gone through the root. Any other path stays as it is.
  std::string throughRoot(const std::string& path) const;
  // And back again.
  std::string theOtherWay(const std::string& path) const { return otherWay_ + path.substr(root_.size()); }
  // True when the path is under the root, whatever its case.
  bool covers(const std::string& path) const;
  // Path relative to the root, "." and ".." folded away.
  std::string shorten(const std::string& path) const;
  // Say so when the program is about to make this file, so the listing of its folder can go on without being read again.
  // On Windows follow says whether a link at the end counts. On Linux the caller takes care of links.
  Spelling look(const std::string& path, bool creates = false, bool follow = false);

  // Some disks open Hero.png and hero.png as the same file.
  // Returns false when the answer could not be worked out.
  bool ignoresCase(bool& answer) const;

 private:
  struct Listing {
    std::int64_t stamp;   // when it last changed, in the units of the system
    bool settled;         // and that was long enough ago
    std::chrono::steady_clock::time_point until;   // a large one may be used this long, whatever changed
    std::unordered_set<std::string> names;
    std::unordered_map<std::string, std::string> folded;
    std::unordered_set<std::string> links;   // Windows only
  };
  enum Match { None, Same, OtherCase };
  // Looks for one name in a folder. Sets real for OtherCase, and link on Windows.
  Match find(const std::string& dir, const std::string& name, std::string& real, bool creates, bool& link);

  std::string root_, foldedRoot_, otherWay_;
  std::unordered_map<std::string, Listing> cache_;
  std::map<std::string, std::string> right_;   // folders that are spelled right, by their name in small letters
};
