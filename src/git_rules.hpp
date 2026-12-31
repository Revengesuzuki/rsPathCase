// What the settings of git make "git apply" do to a file. It reads the settings itself, because --read starts no program.
#pragma once
#include <bitset>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class GitRules {
 public:
  explicit GitRules(const std::string& root);
  // Git runs this file through something before it looks at the patch, so the patch may not fit, and one such file makes git
  // refuse all of it. Says what it is, or nullptr.
  const char* refuses(const std::string& path, const std::string& bytes);
  // What git does to the line ends that the patch does not mention. inPatch says whether a line of the patch has a Windows end.
  enum Ends { Same, Windows, Unix };
  Ends endsOf(const std::string& path, const std::string& bytes, bool inPatch);

  // What .gitattributes say about a file, as "git check-attr" prints it. A name that nothing is said about is missing.
  using Attributes = std::map<std::string, std::string>;
  Attributes attributesOf(const std::string& path);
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

  void readSettings(const std::string& file, int depth = 0);
  bool isOn(const std::string& name) const;
  const Rules& rulesIn(const std::string& file, bool macros, bool followsLink);
  static bool matches(const Line& l, std::string_view path);
  void fill(Attributes& known, const Words& words);

  bool repository_ = false;
  std::string top_;       // the folder with .git
  std::string common_;    // what lies in .git, for all worktrees together
  std::string below_;     // the way from top_ to the root, "" or "sub/"
  std::string always_[2];   // the attributes of the user and of the machine
  std::map<std::string, std::string> settings_;
  std::map<std::string, Rules> read_;
  std::map<std::string, Words> macros_;
};
