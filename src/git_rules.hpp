// What the settings of git make "git apply" do to a file. It reads the settings itself, because --read starts no program.
#pragma once
#include <bitset>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class GitRules {
 public:
  explicit GitRules(const std::string& root);
  // Git runs this file through something before it looks at the patch, so the patch may not fit, and one such file makes git
  // refuse all of it. Says what it is, or nullptr.
  // For a new name alone Git LFS does no harm: what it takes away it puts back.
  const char* refuses(const std::string& path, const std::string& bytes, bool onlyName = false);
  // Why this file must not get that name, or nullptr. Git LFS puts back what it took away only when it knows both names.
  // Looks at letters exactly, whatever core.ignorecase says here, because the next machine may have Linux.
  const char* refusesName(const std::string& path, const std::string& newPath);
  bool ignores(const std::string& path);
  // What git does to the line ends that the patch does not mention. inPatch says whether a line of the patch has a Windows end.
  enum Ends { Same, Windows, Unix };
  // A file that gets a new name is read as the old one and written as the new one, and attributes may tell them apart.
  Ends endsOf(const std::string& path, const std::string& bytes, bool inPatch, const std::string& newPath = "");

  // What .gitattributes say about a file, as "git check-attr" prints it. A name that nothing is said about is missing.
  using Attributes = std::map<std::string, std::string>;
  Attributes attributesOf(const std::string& path);
  bool repository() const { return repository_; }
  // Where the project begins to which the root belongs. That is the root itself when the repository around it has no file of it,
  // such as one for the settings in a home folder.
  std::string projectTop() const;
  const std::string& below() const { return below_; }   // the way from the top of the repository to the root, "" or "sub/"
  // One setting, "core.eol". Empty when there is none.
  std::string setting(const std::string& name) const;

 private:
  using Words = std::vector<std::pair<std::string, std::string>>;
  // A pattern, taken apart.
  struct Step {
    // Folders is "**" between slashes. "**/" may also stand for nothing, so Skip leads to it and past it.
    enum Kind { One, Star, Folders, Skip } kind = One;
    std::bitset<256> letters;   // of One
  };
  struct Line {
    std::vector<Step> steps;
    bool nameOnly = false;      // no slash in the pattern, so it looks at the last name
    Words words;
  };
  struct Rules { std::vector<Line> lines; std::map<std::string, Words> macros; };

  // What git does with the line ends of a file. looks: only when it takes it for a text.
  struct Handling { bool any = false, looks = false, windows = false; };
  Handling handlingOf(const std::string& path);
  void readSettings(const std::string& file, int depth = 0);
  bool isOn(const std::string& name) const;
  std::shared_ptr<GitRules> exact_;   // the same with core.ignorecase off
  const Rules& rulesIn(const std::string& file, bool macros, bool followsLink);
  static bool takeApart(std::string pattern, bool anyCase, Line& l);
  static bool matches(const Line& l, std::string_view path);
  void fill(Attributes& known, const Words& words);

  bool repository_ = false;
  std::string top_;       // the folder with .git
  std::string own_;       // what lies in .git, for this worktree alone
  std::string common_;    // what lies in .git, for all worktrees together
  std::string below_;     // the way from top_ to the root, "" or "sub/"
  std::string always_[3];   // the attributes of the user and of the machine, and what the user ignores
  std::map<std::string, std::string> settings_;
  std::map<std::string, Rules> read_;
  std::map<std::string, Words> macros_;
  std::map<std::string, std::vector<std::pair<Line, bool>>> ignores_;   // what each .gitignore says, false for a "!"
};
