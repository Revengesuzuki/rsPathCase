#include "git_rules.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>

#include "disk.hpp"

namespace fs = std::filesystem;

#ifdef _WIN32
static constexpr bool kNativeCrlf = true;   // Git for Windows, when core.eol is not set
#else
static constexpr bool kNativeCrlf = false;
#endif

static std::string contentOf(const std::string& file) {
  std::error_code ec;
  if (!fs::is_regular_file(forSystem(file), ec) || fs::file_size(forSystem(file), ec) > (8u << 20)) return "";
  std::ifstream f(forSystem(file), std::ios::binary);
  std::string s(std::istreambuf_iterator<char>(f), {});
  if (s.starts_with("\xef\xbb\xbf")) s.erase(0, 3);
  return s;
}

static std::string environment(const char* name) {
#ifdef _WIN32
  const std::wstring wide(name, name + std::strlen(name));
  const wchar_t* value = _wgetenv(wide.c_str());
  return value ? toUtf8(fs::path(value)) : "";
#else
  const char* value = std::getenv(name);
  return value ? value : "";
#endif
}

static std::string home() {
  std::string folder = environment("HOME");
#ifdef _WIN32
  if (folder.empty()) folder = environment("USERPROFILE");
#endif
  return folder;
}

static std::string folderOf(const std::string& file) {
  const size_t slash = file.find_last_of("/\\");
  return slash == std::string::npos ? "" : file.substr(0, slash);
}

static bool absolute(const std::string& path) {
  return path.starts_with("/") || (path.size() > 1 && path[1] == ':') || path.starts_with("\\\\");
}

// "~/x" and what is relative to a folder
static std::string resolved(const std::string& path, const std::string& folder) {
  if (path.starts_with("~/")) return home() + path.substr(1);
  return path.empty() || absolute(path) ? path : folder + "/" + path;
}

static bool blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static bool wordLetter(char c) { return std::isalnum((unsigned char)c) || c == '-'; }

// Where git finds a mistake it refuses to do anything. Then it does not matter what we think of the rest.
void GitRules::readSettings(const std::string& file, int depth) {
  const std::string s = contentOf(file);
  std::string section;
  size_t i = 0;
  // Git takes a Windows line end for a line end, and nothing else about it.
  auto at = [&](size_t k) { return k >= s.size() ? '\n' : s[k] == '\r' && k + 1 < s.size() && s[k + 1] == '\n' ? '\n' : s[k]; };
  auto step = [&] { i += i + 1 < s.size() && s[i] == '\r' && s[i + 1] == '\n' ? 2 : 1; };
  while (i < s.size()) {
    if (blank(s[i])) { ++i; continue; }
    if (s[i] == '#' || s[i] == ';') { i = std::min(s.find('\n', i), s.size()); continue; }
    if (s[i] == '[') {
      section.clear();
      for (++i; i < s.size() && (wordLetter(s[i]) || s[i] == '.'); ++i) section += s[i];
      section = foldCase(section);
      if (at(i) == ' ' || at(i) == '\t') {   // [filter "lfs"]
        while (at(i) == ' ' || at(i) == '\t') ++i;
        if (at(i) != '"') return;
        section += '.';
        for (++i; at(i) != '"'; ++i) {
          if (at(i) == '\\') ++i;
          if (at(i) == '\n') return;
          section += s[i];
        }
        ++i;
      }
      if (at(i) != ']') return;
      ++i;
      continue;
    }
    if (!std::isalpha((unsigned char)s[i])) return;
    std::string name;
    for (; i < s.size() && wordLetter(s[i]); ++i) name += s[i];
    while (at(i) == ' ' || at(i) == '\t') ++i;
    std::string value;
    if (at(i) == '\n') {
      value = "true";   // the name alone
    } else {
      if (s[i] != '=') return;
      ++i;
      bool quoted = false;
      size_t keep = 0;   // blanks at the end go away, unless they are quoted
      for (;; step()) {
        char c = at(i);
        if (c == '\n') {
          if (quoted) return;
          break;
        }
        if (!quoted && (c == ' ' || c == '\t' || c == '\r')) { if (!value.empty()) value += c; continue; }
        if (!quoted && (c == '#' || c == ';')) { i = std::min(s.find('\n', i), s.size()); break; }
        if (c == '"') { quoted = !quoted; keep = value.size(); continue; }
        if (c == '\\') {
          step();
          c = at(i);
          if (c == '\n') { if (i >= s.size()) break; continue; }
          if (c == 't') c = '\t';
          else if (c == 'n') c = '\n';
          else if (c == 'b') c = '\b';
          else if (c != '\\' && c != '"') return;
        }
        value += c;
        keep = value.size();
      }
      value.resize(keep);
    }
    const std::string whole = section + "." + foldCase(name);
    if (whole == "include.path") { if (depth < 10) readSettings(resolved(value, folderOf(file)), depth + 1); }
    else settings_[whole] = value;
  }
}

std::string GitRules::setting(const std::string& name) const {
  auto it = settings_.find(name);
  return it == settings_.end() ? "" : it->second;
}

bool GitRules::isOn(const std::string& name) const {
  const std::string s = foldCase(setting(name));
  if (s == "true" || s == "yes" || s == "on") return true;
  return std::strtol(s.c_str(), nullptr, 0) != 0;
}

GitRules::GitRules(const std::string& root) {
  std::error_code ec;
  for (std::string at = root;;) {
    const std::string git = at + "/.git";
    std::string own;   // of this worktree
    if (fs::is_directory(forSystem(git), ec)) own = git;
    else if (std::string link = contentOf(git); link.starts_with("gitdir: ")) {   // in a worktree and in a submodule .git is a file
      while (!link.empty() && (link.back() == '\n' || link.back() == '\r')) link.pop_back();
      own = resolved(link.substr(8), at);
    }
    if (!own.empty() && fs::exists(fs::symlink_status(forSystem(own + "/HEAD"), ec))) {   // git walks on past an empty ".git"
      repository_ = true;
      top_ = at;
      own_ = own;
      if (at.size() < root.size()) below_ = root.substr(at.size() + 1) + "/";
      std::string common = contentOf(own + "/commondir");
      while (!common.empty() && blank(common.back())) common.pop_back();
      common_ = common.empty() ? own : resolved(common, own);
      break;
    }
    const size_t slash = at.rfind('/');   // a name on Linux may have a "\" in it
    if (slash == std::string::npos) break;
    at.resize(slash);
  }
  // The later ones win, as in git.
#ifdef _WIN32
  const std::string machine = environment("ProgramFiles") + "/Git/etc/";
#else
  const std::string machine = "/etc/";
#endif
  std::string user = environment("XDG_CONFIG_HOME");
  if (user.empty()) user = home() + "/.config";
  const std::string instead = environment("GIT_CONFIG_SYSTEM"), own = environment("GIT_CONFIG_GLOBAL");
  settings_["skip"] = environment("GIT_CONFIG_NOSYSTEM");
  if (!isOn("skip")) readSettings(instead.empty() ? machine + "gitconfig" : instead);
  if (!own.empty()) readSettings(own);
  else for (auto& file : {user + "/git/config", home() + "/.gitconfig"}) readSettings(file);
  if (!repository_) return;
  readSettings(common_ + "/config");
  always_[0] = settings_.count("core.attributesfile") ? resolved(setting("core.attributesfile"), top_) : user + "/git/attributes";
  always_[1] = machine + "gitattributes";
  always_[2] = settings_.count("core.excludesfile") ? resolved(setting("core.excludesfile"), top_) : user + "/git/ignore";
  // The first one that explains a word is right.
  macros_ = rulesIn(common_ + "/info/attributes", true, true).macros;
  macros_.merge(std::map(rulesIn(top_ + "/.gitattributes", true, false).macros));
  for (auto& file : {always_[0], always_[1]}) macros_.merge(std::map(rulesIn(file, true, true).macros));
  macros_.insert({"binary", {{"diff", "unset"}, {"merge", "unset"}, {"text", "unset"}}});
}

std::string GitRules::projectTop() const {
  const std::string root = below_.empty() ? top_ : top_ + "/" + below_.substr(0, below_.size() - 1);
  if (below_.empty() || top_.empty()) return root;
  std::ifstream f(forSystem(own_ + "/index"), std::ios::binary);
  if (!f) return top_;   // nothing was added yet
  const std::string index(std::istreambuf_iterator<char>(f), {});
  // The names stand there as they are, but version 4 shortens them.
  return (index.size() > 7 && index[7] == 4) || index.find(below_) != std::string::npos ? top_ : root;
}

// Letters between "[" and "]", from i on. Leaves i on the "]". False when it does not end.
static bool lettersIn(const std::string& p, size_t& i, bool anyCase, std::bitset<256>& letters) {
  const size_t start = i;
  auto has = [&](unsigned char t, size_t& k) -> std::optional<bool> {
    // As in git's wildmatch.c, step by step, because its corners are its own.
    auto at = [&](size_t n) { return n < p.size() ? (unsigned char)p[n] : (unsigned char)0; };
    k = start + 1;
    unsigned char c = at(k), before = 0;
    const bool negated = c == '!' || c == '^';
    if (negated) c = at(++k);
    bool found = false;
    do {
      if (!c) return std::nullopt;
      if (c == '\\') {
        c = at(++k);
        if (!c) return std::nullopt;
        found |= t == c;
      } else if (c == '-' && before && at(k + 1) && at(k + 1) != ']') {
        c = at(++k);
        if (c == '\\' && !(c = at(++k))) return std::nullopt;
        found |= t >= before && t <= c;
        if (anyCase && std::islower(t)) found |= std::toupper(t) >= before && std::toupper(t) <= c;
        c = 0;
      } else if (c == '[' && at(k + 1) == ':') {
        const size_t name = k + 2;
        for (k = name; (c = at(k)) && c != ']';) ++k;
        if (!c) return std::nullopt;
        if (k == name || at(k - 1) != ':') {   // no ":]" follows, so it is a letter like any other
          k = name - 2;
          c = '[';
          found |= t == c;
        } else {
          static const std::map<std::string, int (*)(int)> kinds{
              {"alnum", std::isalnum}, {"alpha", std::isalpha}, {"cntrl", std::iscntrl}, {"digit", std::isdigit}, {"graph", std::isgraph}, {"lower", std::islower},
              {"print", std::isprint}, {"punct", std::ispunct}, {"space", std::isspace}, {"upper", std::isupper}, {"xdigit", std::isxdigit}};
          const std::string kind = p.substr(name, k - 1 - name);
          if (kind == "blank") found |= t == ' ' || t == '\t';
          else if (auto it = kinds.find(kind); it != kinds.end()) found |= t < 128 && (it->second(t) || (anyCase && kind == "upper" && std::islower(t)));
          else return std::nullopt;
          c = 0;
        }
      } else {
        found |= t == c;
      }
      before = c;
      c = at(++k);
    } while (c != ']');
    return found != negated && t != '/';
  };
  for (unsigned t = 1; t < 256; ++t) {
    const unsigned char lower = anyCase ? (unsigned char)foldCase(std::string(1, (char)t))[0] : (unsigned char)t;
    auto in = has(lower, i);
    if (!in) return false;
    letters[t] = *in;
  }
  return true;
}

// A pattern of .gitattributes or .gitignore. False when git would not take it.
bool GitRules::takeApart(std::string pattern, bool anyCase, Line& l) {
  bool good = true;
  l.nameOnly = pattern.find('/') == std::string::npos;
  if (pattern[0] == '/') pattern.erase(0, 1);
  const size_t plain = std::min(pattern.find_first_of("*?[\\"), pattern.size());   // git compares this part first, and begins anew behind it
  for (size_t k = 0; good && k < pattern.size(); ++k) {
    Step s;
    auto letter = [&](char c, bool both) {
      s.letters.set((unsigned char)c);
      if (anyCase && both) { s.letters.set((unsigned char)std::tolower((unsigned char)c)); s.letters.set((unsigned char)std::toupper((unsigned char)c)); }
    };
    if (pattern[k] == '*') {
      s.kind = Step::Star;
      const size_t from = k;
      while (k + 1 < pattern.size() && pattern[k + 1] == '*') ++k;
      const std::string_view rest = std::string_view(pattern).substr(k + 1);
      if (k > from && (from == plain || pattern[from - 1] == '/') && (rest.empty() || rest[0] == '/' || rest.starts_with("\\/"))) {
        if (rest.starts_with("/")) l.steps.push_back({Step::Skip, {}});
        s.kind = Step::Folders;
      }
    } else if (pattern[k] == '?') {
      s.letters.set();
      s.letters.reset('/');
    } else if (pattern[k] == '[') {
      good = lettersIn(pattern, k, anyCase, s.letters);
    } else if (pattern[k] == '\\') {
      if (++k == pattern.size()) good = false;
      else {
        letter(pattern[k], false);
        if (anyCase && std::isupper((unsigned char)pattern[k])) s.letters.reset();   // git compares it with a small letter
        else if (anyCase) letter((char)std::toupper((unsigned char)pattern[k]), false);
      }
    } else {
      letter(pattern[k], true);
    }
    l.steps.push_back(s);
  }
  return good;
}

// Would git pass by a new file of this name? Folders are the same for the old name and the new one, so patterns for them do not matter.
bool GitRules::ignores(const std::string& path) {
  if (!repository_) return false;
  const std::string whole = below_ + path;
  const bool anyCase = isOn("core.ignorecase");
  std::vector<std::pair<std::string, size_t>> files{{always_[2], 0}, {common_ + "/info/exclude", 0}, {top_ + "/.gitignore", 0}};
  for (size_t slash = whole.find('/'); slash != std::string::npos; slash = whole.find('/', slash + 1)) files.push_back({top_ + "/" + whole.substr(0, slash) + "/.gitignore", slash + 1});
  bool ignored = false;   // the last pattern that fits is right
  for (auto& [file, from] : files) {
    auto [it, isNew] = ignores_.try_emplace(file);
    const std::string content = isNew ? contentOf(file) : "";
    for (size_t next = 0; next < content.size();) {
      const size_t end = std::min(content.find('\n', next), content.size());
      std::string line = content.substr(next, end - next);
      next = end + 1;
      if (line.ends_with("\r")) line.pop_back();
      while (line.ends_with(" ") && !line.ends_with("\\ ")) line.pop_back();
      if (line.starts_with("#")) continue;
      const bool taken = line.starts_with("!");
      if (taken) line.erase(0, 1);
      Line l;
      if (!line.empty() && !line.ends_with("/") && takeApart(line, anyCase, l)) it->second.push_back({std::move(l), !taken});
    }
    for (auto& [l, ignore] : it->second) if (matches(l, std::string_view(whole).substr(from))) ignored = ignore;
  }
  return ignored;
}

const GitRules::Rules& GitRules::rulesIn(const std::string& file, bool macros, bool followsLink) {
  auto [it, isNew] = read_.try_emplace(file);
  Rules& rules = it->second;
  std::error_code ec;
  if (!isNew || (!followsLink && fs::is_symlink(fs::symlink_status(forSystem(file), ec)))) return rules;
  const std::string content = contentOf(file);
  const bool anyCase = isOn("core.ignorecase");
  for (size_t next = 0; next < content.size();) {
    const size_t end = std::min(content.find('\n', next), content.size());
    std::string line = content.substr(next, end - next);
    next = end + 1;
    line.resize(std::strlen(line.c_str()));
    if (line.size() >= 2048) continue;   // git leaves them out as well
    size_t i = 0;
    auto skip = [&] { while (i < line.size() && blank(line[i])) ++i; };
    auto word = [&] { const size_t from = i; while (i < line.size() && !blank(line[i])) ++i; return line.substr(from, i - from); };
    skip();
    if (i == line.size() || line[i] == '#') continue;
    std::string pattern;
    bool quoted = false;
    if (line[i] == '"') {   // "a b.txt"
      size_t k = i + 1;
      bool good = true;
      for (; good && k < line.size() && line[k] != '"'; ++k) {
        if (line[k] != '\\') { pattern += line[k]; continue; }
        static const std::string_view from = "abfnrtv\\\"", to = "\a\b\f\n\r\t\v\\\"";
        const char c = ++k < line.size() ? line[k] : 0;
        if (size_t which = from.find(c); c && which != std::string_view::npos) pattern += to[which];
        else if (c >= '0' && c <= '3' && k + 2 < line.size() && line[k + 1] >= '0' && line[k + 1] <= '7' && line[k + 2] >= '0' && line[k + 2] <= '7') {
          pattern += (char)((c - '0') << 6 | (line[k + 1] - '0') << 3 | (line[k + 2] - '0'));
          k += 2;
        } else good = false;
      }
      quoted = good && k < line.size();
      if (quoted) i = k + 1;
    }
    if (!quoted) pattern = word();
    pattern.resize(std::strlen(pattern.c_str()));
    auto valid = [](const std::string& name) {
      return !name.empty() && name[0] != '-' && std::all_of(name.begin(), name.end(), [](char c) { return wordLetter(c) || c == '.' || c == '_'; });
    };
    const bool macro = pattern.size() > 6 && pattern.starts_with("[attr]");
    if (macro && (!macros || !valid(pattern.substr(6)))) continue;

    Words words;
    bool good = true;
    for (skip(); good && i < line.size(); skip()) {
      std::string w = word(), value = "set";
      if (size_t equals = w.find('='); equals != std::string::npos) { value = w.substr(equals + 1); w.resize(equals); }
      if (!w.empty() && (w[0] == '-' || w[0] == '!')) { value = w[0] == '-' ? "unset" : "unspecified"; w.erase(0, 1); }
      good = valid(w);
      words.push_back({w, value});
    }
    if (!good) continue;
    if (macro) { rules.macros[pattern.substr(6)] = std::move(words); continue; }
    if (pattern[0] == '!' || pattern.ends_with("/")) continue;   // the one is forbidden, the other never fits a file

    Line l;
    l.words = std::move(words);
    if (takeApart(pattern, anyCase, l)) rules.lines.push_back(std::move(l));
  }
  return rules;
}

// All ways through the pattern at once, so no pattern takes longer than its length times that of the path.
bool GitRules::matches(const Line& l, std::string_view path) {
  if (l.nameOnly) path = path.substr(path.rfind('/') + 1);
  const size_t n = l.steps.size();
  // Most patterns are "*.txt", so look at the end first.
  for (size_t i = n, at = path.size(); i && l.steps[i - 1].kind == Step::One && !(i > 1 && l.steps[i - 2].kind == Step::Folders); --i, --at)
    if (!at || !l.steps[i - 1].letters[(unsigned char)path[at - 1]]) return false;
  std::vector<char> here(n + 4), then(n + 4);
  here[0] = 1;
  auto spread = [&](std::vector<char>& at) {   // a star may stand for nothing
    bool any = at[n];
    for (size_t i = 0; i < n; ++i) {
      if (!at[i]) continue;
      any = true;
      if (l.steps[i].kind != Step::One) at[i + 1] = 1;
      if (l.steps[i].kind == Step::Skip) at[i + 3] = 1;
    }
    return any;
  };
  spread(here);
  for (char c : path) {
    std::fill(then.begin(), then.end(), 0);
    for (size_t i = 0; i < n; ++i) {
      if (!here[i]) continue;
      const Step& s = l.steps[i];
      if (s.kind == Step::One) { if (s.letters[(unsigned char)c]) then[i + 1] = 1; }
      else if (s.kind == Step::Folders || (s.kind == Step::Star && c != '/')) then[i] = 1;
    }
    std::swap(here, then);
    if (!spread(here)) return false;
  }
  return here[n];
}

// Goes from the last word to the first, and what is known already stays.
void GitRules::fill(Attributes& known, const Words& words) {
  std::vector<std::pair<const Words*, size_t>> open{{&words, words.size()}};
  while (!open.empty()) {
    auto& [all, left] = open.back();
    if (!left) { open.pop_back(); continue; }
    const auto& [name, value] = (*all)[--left];
    if (known.emplace(name, value).second && value == "set")
      if (auto macro = macros_.find(name); macro != macros_.end()) open.push_back({&macro->second, macro->second.size()});
  }
}

GitRules::Attributes GitRules::attributesOf(const std::string& path) {
  Attributes known;
  if (!repository_) return known;   // without a repository git knows no attributes
  const std::string whole = below_ + path;
  auto apply = [&](const std::string& file, size_t from, bool macros, bool followsLink) {
    const Rules& rules = rulesIn(file, macros, followsLink);
    for (auto l = rules.lines.rbegin(); l != rules.lines.rend(); ++l)
      if (matches(*l, std::string_view(whole).substr(from))) fill(known, l->words);
  };
  apply(common_ + "/info/attributes", 0, true, true);
  for (size_t slash = whole.rfind('/'); slash != std::string::npos; slash = slash ? whole.rfind('/', slash - 1) : std::string::npos)
    apply(top_ + "/" + whole.substr(0, slash) + "/.gitattributes", slash + 1, false, false);
  apply(top_ + "/.gitattributes", 0, true, false);
  for (auto& file : {always_[0], always_[1]}) apply(file, 0, true, true);
  std::erase_if(known, [](auto& a) { return a.second == "unspecified"; });
  return known;
}

static std::string valueOf(const GitRules::Attributes& a, const char* name) {
  auto it = a.find(name);
  return it == a.end() ? "" : it->second;
}

const char* GitRules::refuses(const std::string& path, const std::string& bytes, bool onlyName) {
  const Attributes a = attributesOf(path);
  const std::string encoding = foldCase(valueOf(a, "working-tree-encoding")), filter = valueOf(a, "filter");
  if (!encoding.empty() && encoding != "unset" && encoding != "utf-8" && encoding != "utf8") return "working-tree-encoding";
  if (!filter.empty() && filter != "set" && filter != "unset" && !(onlyName && filter == "lfs")) {
    const std::string start = "filter." + filter + ".";
    if (!setting(start + "clean").empty() || !setting(start + "process").empty() || isOn(start + "required")) return "a filter in .gitattributes";
  }
  if (valueOf(a, "ident") == "set" && bytes.find("$Id") != std::string::npos) return "the attribute ident";
  return nullptr;
}

const char* GitRules::refusesName(const std::string& path, const std::string& newPath) {
  if (isOn("core.ignorecase")) {
    if (!exact_) {
      exact_ = std::make_shared<GitRules>(*this);
      exact_->settings_["core.ignorecase"] = "false";
      exact_->read_.clear();
      exact_->ignores_.clear();
    }
    return exact_->refusesName(path, newPath);
  }
  if (valueOf(attributesOf(path), "filter") != valueOf(attributesOf(newPath), "filter")) return "Git LFS looks after only one of the two names, or another filter does";
  if (ignores(newPath) && !ignores(path)) return ".gitignore leaves out files with the new name";
  return nullptr;
}

GitRules::Handling GitRules::handlingOf(const std::string& path) {
  const Attributes a = attributesOf(path);
  const std::string autocrlf = foldCase(setting("core.autocrlf")), coreEol = foldCase(setting("core.eol")), eol = valueOf(a, "eol");
  const bool input = autocrlf == "input", on = !input && isOn("core.autocrlf");
  Handling h;
  h.windows = on || (!input && (coreEol == "crlf" || (kNativeCrlf && coreEol != "lf")));   // the end that a text gets
  std::string text = valueOf(a, "text");
  if (text != "set" && text != "unset" && text != "auto" && text != "input") text = valueOf(a, "crlf");
  h.looks = text == "auto";
  h.any = text != "unset";
  if (!h.any) return h;
  if (eol == "lf" || eol == "crlf") h.windows = eol == "crlf";
  else if (text == "input") h.windows = false;
  else if (text != "set" && !h.looks) h.any = h.looks = on || input;
  return h;
}

// The same steps as in git's apply.c and convert.c.
GitRules::Ends GitRules::endsOf(const std::string& path, const std::string& bytes, bool inPatch, const std::string& newPath) {
  size_t pairs = 0, lines = 0, returns = 0, odd = 0, plain = 0;
  bool zero = false;
  for (size_t i = 0; i < bytes.size(); ++i) {
    const unsigned char c = bytes[i];
    if (c == '\r') { if (i + 1 < bytes.size() && bytes[i + 1] == '\n') { ++pairs; ++i; } else ++returns; }
    else if (c == '\n') ++lines;
    else if (c == 127) ++odd;
    else if (c < 32) { zero |= !c; ++(c == '\b' || c == '\t' || c == 27 || c == 12 ? plain : odd); }
    else ++plain;
  }
  if (!lines && !pairs) return Same;
  if (bytes.back() == 26) --odd;
  const bool binary = returns || zero || (plain >> 7) < odd;

  // Windows ends that the patch does not show are taken away before git compares.
  const Handling before = handlingOf(path), after = newPath.empty() ? before : handlingOf(newPath);
  const bool taken = pairs && !inPatch && before.any && !(before.looks && binary);
  const bool given = after.any && after.windows && !(after.looks && (binary || (pairs && !taken)));
  if (given) return lines ? Windows : Same;
  return taken ? Unix : Same;
}
