#include "git_rules.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "disk.hpp"
#include "recorder.hpp"

namespace fs = std::filesystem;

static std::vector<std::string> linesOf(const std::string& file) {
  std::vector<std::string> lines;
  std::error_code ec;
  if (!fs::is_regular_file(forSystem(file), ec) || fs::file_size(forSystem(file), ec) > (1u << 20)) return lines;
  std::ifstream f(forSystem(file), std::ios::binary);
  for (std::string line; std::getline(f, line);) lines.push_back(std::move(line));
  return lines;
}

// core.autocrlf and core.eol of one file. We do not follow [include].
static void readConfig(const std::string& file, bool& autocrlf, bool& crlf) {
  bool core = false;
  for (auto& line : linesOf(file)) {
    std::string s;
    for (char c : foldCase(line)) {
      if (c == '#' || c == ';') break;
      if (c != ' ' && c != '\t' && c != '\r' && c != '"') s += c;
    }
    if (s.starts_with("[")) { core = s.starts_with("[core]"); s.erase(0, s.find(']') + 1); }
    if (!core) continue;
    if (s == "autocrlf") autocrlf = true;
    else if (s.starts_with("autocrlf=")) { s.erase(0, 9); autocrlf = s == "true" || s == "yes" || s == "on" || s == "1"; }
    else if (s.starts_with("eol=")) crlf = s == "eol=crlf";
  }
}

GitRules::GitRules(const std::string& root) {
  std::error_code ec;
  for (std::string at = root;;) {
    if (fs::exists(forSystem(at + "/.git"), ec)) {
      top_ = at;
      if (at.size() < root.size()) below_ = root.substr(at.size() + 1) + "/";
      break;
    }
    const size_t slash = at.find_last_of("/\\");
    if (slash == std::string::npos || slash == 0) break;
    at.resize(slash);
  }
  auto from = [&](const char* variable, const char* rest) {
    if (const char* folder = std::getenv(variable); folder && *folder) readConfig(toUtf8(fs::path(folder)) + rest, autocrlf_, crlf_);
  };
  // The later ones win, as in git.
#ifdef _WIN32
  from("ProgramFiles", "/Git/etc/gitconfig");
  if (!std::getenv("HOME")) from("USERPROFILE", "/.gitconfig");
#else
  readConfig("/etc/gitconfig", autocrlf_, crlf_);
#endif
  if (std::getenv("XDG_CONFIG_HOME")) from("XDG_CONFIG_HOME", "/git/config");
  else from("HOME", "/.config/git/config");
  from("HOME", "/.gitconfig");
  if (!top_.empty()) readConfig(top_ + "/.git/config", autocrlf_, crlf_);
}

const std::vector<GitRules::Line>& GitRules::attributesIn(const std::string& file) {
  auto [it, isNew] = read_.try_emplace(file);
  if (!isNew) return it->second;
  for (auto& line : linesOf(file)) {
    std::istringstream s(line);
    Line l;
    s >> l.pattern;
    if (l.pattern.empty() || l.pattern[0] == '#' || l.pattern[0] == '[') continue;
    for (std::string word; s >> word;) l.words.push_back(word);
    it->second.push_back(std::move(l));
  }
  return it->second;
}

GitRules::Rules GitRules::of(const std::string& path) {
  Rules r;
  if (top_.empty()) return r;   // without a repository git knows no attributes
  const std::string whole = below_ + path;
  auto apply = [&](const std::string& folder, const std::string& file) {
    const std::string way = whole.substr(folder.size());
    for (auto& l : attributesIn(file)) {
      std::string p = l.pattern;
      const bool anywhere = p.find('/') == std::string::npos;
      if (p[0] == '/') p.erase(0, 1);
      // "**/" may also stand for no folder at all
      if (!globMatch(p, anywhere ? way.substr(way.rfind('/') + 1) : way) && !(p.starts_with("**/") && globMatch(p.substr(3), way))) continue;
      for (auto& w : l.words) {
        if (w == "binary" || w == "-text") r.binary = true, r.text = false;
        else if (w == "text") r.text = true, r.binary = r.guess = false;
        else if (w == "text=auto" || w == "!text") r.text = r.binary = false, r.guess = w == "text=auto";
        else if (w == "-crlf") r.binary = true;
        else if (w.starts_with("eol=")) r.eol = w.substr(4);
        else if (w == "-eol" || w == "!eol") r.eol.clear();
        else if (w.starts_with("working-tree-encoding=")) r.encoding = foldCase(w.substr(22));
        else if (w == "-working-tree-encoding" || w == "!working-tree-encoding") r.encoding.clear();
      }
    }
  };
  for (size_t i = 0;; ++i) {
    const std::string folder = whole.substr(0, i);
    apply(folder, top_ + "/" + folder + ".gitattributes");
    i = whole.find('/', i);
    if (i == std::string::npos) break;
  }
  apply("", top_ + "/.git/info/attributes");
  if (r.encoding == "utf-8") r.encoding.clear();
  return r;
}

bool GitRules::changesEnds(const std::string& path, const std::string& bytes) {
  bool unixEnd = false, windowsEnd = false;
  for (size_t i = 0; (i = bytes.find('\n', i)) != std::string::npos; ++i) (i && bytes[i - 1] == '\r' ? windowsEnd : unixEnd) = true;
  if (!unixEnd) return false;
  const Rules r = of(path);
  if (r.binary || r.eol == "lf") return false;
  if (r.eol == "crlf" && !r.guess) return true;
  if (r.eol != "crlf" && !autocrlf_ && !(crlf_ && (r.text || r.guess))) return false;
  // Without "text" git looks for itself, and leaves files alone that hold a zero or a Windows end already.
  return r.text || (!windowsEnd && bytes.find('\0') == std::string::npos);
}
