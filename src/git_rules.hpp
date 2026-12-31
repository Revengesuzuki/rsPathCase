// What the settings of git make "git apply" do to a file. It reads the settings itself, because --read starts no program.
#pragma once
#include <map>
#include <string>
#include <vector>

class GitRules {
 public:
  explicit GitRules(const std::string& root);
  // git turns this file into UTF-8 before it looks at the patch, so the patch cannot fit.
  bool recodes(const std::string& path) { return !of(path).encoding.empty(); }
  // git gives the lines of this file Windows ends, and some have none.
  bool changesEnds(const std::string& path, const std::string& bytes);

 private:
  struct Line { std::string pattern; std::vector<std::string> words; };
  struct Rules { std::string encoding, eol; bool text = false, binary = false, guess = false; };
  Rules of(const std::string& path);
  const std::vector<Line>& attributesIn(const std::string& folder);

  std::string top_;     // the folder with .git, or empty
  std::string below_;   // the way from there to the root, "" or "sub/"
  bool autocrlf_ = false, crlf_ = false;   // core.eol=crlf
  std::map<std::string, std::vector<Line>> read_;
};
