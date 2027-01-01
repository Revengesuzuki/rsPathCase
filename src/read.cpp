#include "read.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "disk.hpp"
#include "git_rules.hpp"
#include "recorder.hpp"
#include "report.hpp"

namespace fs = std::filesystem;

static constexpr std::uint64_t kLargest = 8u << 20;
static constexpr size_t kLongest = 300;   // a written name

static std::string endingOf(const std::string& path) {
  size_t slash = path.rfind('/'), dot = path.rfind('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash + 2) || dot == 0) return "";
  return foldCase(path.substr(dot + 1));
}

static std::string lastPart(const std::string& path) { return path.substr(path.rfind('/') + 1); }

static bool oneOf(const std::string& s, std::initializer_list<const char*> list) {
  return std::any_of(list.begin(), list.end(), [&](const char* x) { return s == x; });
}

// How a language marks what nobody runs.
struct Comments { const char* line = ""; const char* line2 = ""; const char* open = ""; const char* close = ""; };

static Comments commentsOf(const std::string& file) {
  const std::string e = endingOf(file), name = foldCase(lastPart(file));
  if (oneOf(e, {"py", "pyw", "rb", "sh", "bash", "yml", "yaml", "toml", "cmake", "mk", "pl", "r", "gd", "tcl", "ps1", "conf", "properties", "gitignore"}) ||
      oneOf(name, {"cmakelists.txt", "makefile", "gnumakefile", "dockerfile", "rakefile", "gemfile", "meson.build"}))
    return {"#"};
  if (oneOf(e, {"lua"})) return {"--", "", "--[[", "]]"};
  if (oneOf(e, {"sql", "hs", "elm"})) return {"--"};
  if (oneOf(e, {"ini", "cfg", "inf", "reg"})) return {";", "#"};
  if (oneOf(e, {"bat", "cmd"})) return {"rem ", "::"};
  if (oneOf(e, {"html", "htm", "xml", "xaml", "svg", "vue", "md", "markdown", "tmx", "tsx", "csproj", "vcxproj", "props", "targets", "plist", "resx", "manifest", "config",
                "xsd", "xsl", "xslt", "qrc", "ui", "svelte", "nuspec", "wxs", "glade"}))
    return {e == "tsx" || e == "vue" ? "//" : "", "", "<!--", "-->"};
  if (oneOf(e, {"css"})) return {"", "", "/*", "*/"};
  if (oneOf(e, {"php"})) return {"//", "#", "/*", "*/"};
  if (oneOf(e, {"c", "h", "cc", "cpp", "cxx", "hh", "hpp", "hxx", "inl", "m", "mm", "cs", "java", "kt", "kts", "gradle", "groovy", "js", "jsx", "mjs", "cjs", "ts",
                "mts", "cts", "go", "rs", "swift", "scala", "dart", "scss", "less", "glsl", "vert", "frag", "hlsl", "shader", "zig", "d", "rc", "qml", "as", "hx",
                "gml", "nut", "json5", "jsonc", "proto"}))
    return {"//", "", "/*", "*/"};
  return {};
}

// Files that write names without quotes.
enum Bare { No, Fields, Words };
static Bare bareNames(const std::string& file) {
  const std::string e = endingOf(file), name = foldCase(lastPart(file));
  if (oneOf(e, {"mtl", "atlas", "cmake", "mk", "m3u", "m3u8", "cue", "rc", "skin", "bat", "cmd", "sfz", "sh", "bash", "ps1"}) || oneOf(name, {"cmakelists.txt", "makefile", "gnumakefile"}))
    return Words;
  if (oneOf(e, {"ini", "cfg", "conf", "csv", "tsv", "yml", "yaml", "toml", "properties", "txt", "xml", "qrc", "plist", "vcxproj", "csproj", "props", "targets", "sln",
                "fnt", "lst", "tscn", "tres", "import", "desktop", "inf", "iss", "nsi", "reg", "resx", "fgd", "json"}))
    return Fields;
  return No;
}

static bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

static std::string_view trimmed(std::string_view s) {
  while (!s.empty() && blank(s.front())) s.remove_prefix(1);
  while (!s.empty() && blank(s.back())) s.remove_suffix(1);
  return s;
}

// Marks which parts of the line are a comment. A mark inside quotes does not count. The start of a pattern such as "img/*" looks like
// a comment too. Whoever must not miss a name asks to be careful, and then a comment only begins where one is likely.
static std::vector<std::pair<size_t, size_t>> commentParts(const std::string& line, const Comments& c, bool& inBlock, bool careful = false) {
  std::vector<std::pair<size_t, size_t>> parts;
  const std::string_view open = c.open, close = c.close, first = c.line, second = c.line2;
  size_t from = 0;
  char quoted = 0;
  auto at = [&](size_t i, std::string_view mark) { return !mark.empty() && line.compare(i, mark.size(), mark) == 0; };
  const bool windows = first == "rem ";
  bool start = true;   // nothing but blanks so far
  for (size_t i = 0; i < line.size(); start = start && blank(line[i]), ++i) {
    if (inBlock) {
      if (at(i, close)) { inBlock = false; i += close.size() - 1; parts.push_back({from, i + 1}); }
      continue;
    }
    if (quoted) {
      if (line[i] == '\\') ++i;
      else if (line[i] == quoted) quoted = 0;
      continue;
    }
    // The "/\/*$/" of JavaScript opens none.
    const bool likely = !careful || open.substr(0, 1) != "/" || start || blank(line[i ? i - 1 : 0]) || std::string_view(";,{}()=:").find(line[i ? i - 1 : 0]) != std::string_view::npos;
    if (likely && at(i, open) && (i == 0 || line[i - 1] != '\\')) { inBlock = true; from = i; i += open.size() - 1; continue; }
    if (windows ? start && (foldCase(line.substr(i, 4)) == first || at(i, second)) : at(i, first) || at(i, second)) {
      // "a#b" and "http://x" are no comments, and neither is the "--x" of a decrement.
      if (start || blank(line[i - 1]) || oneOf(std::string(1, line[i - 1]), {";", "{", "}", ")", ","})) {
        parts.push_back({i, line.size()});
        return parts;
      }
    }
    if (line[i] == '"' || (careful && line[i] == '`') || (line[i] == '\'' && (i == 0 || !std::isalnum((unsigned char)line[i - 1])))) quoted = line[i];
  }
  if (inBlock) parts.push_back({from, line.size()});
  return parts;
}

// Does the line call something that makes all letters small or large, or that does not look at them? "draw_flower(" is none of these.
static bool anyCase(const std::string& line) {
  const std::string folded = foldCase(line);
  for (std::string_view x : {"casefold(", "ignorecase", "stricmp", "strcasecmp", "nocase", "lowercase(", "uppercase(", "lowercased(", "uppercased(", "lowerinvariant(", "upperinvariant("})
    if (folded.find(x) != std::string::npos) return true;
  for (std::string_view x : {"lower(", "upper("})
    for (size_t at = 0; (at = folded.find(x, at)) != std::string::npos; ++at) {
      const std::string_view before = std::string_view(folded).substr(0, at);
      if (!at || !std::isalpha((unsigned char)line[at - 1]) || (std::isupper((unsigned char)line[at]) && std::islower((unsigned char)line[at - 1])) ||
          before.ends_with("to") || before.ends_with("str") || before.ends_with("is"))
        return true;
    }
  return false;
}

std::vector<Name> namesIn(const std::string& line, const std::string& file, bool& inBlock, bool careful) {
  const auto parts = commentParts(line, commentsOf(file), inBlock, careful);
  const std::string e = endingOf(file);
  const bool document = oneOf(e, {"md", "markdown", "mdx", "mkd", "rst", "adoc"});
  const bool turned = anyCase(line);
  auto why = [&](size_t i, bool link) -> const char* {
    auto next = std::partition_point(parts.begin(), parts.end(), [&](auto& p) { return p.second <= i; });
    if (next != parts.end() && next->first <= i) return "only in a comment";
    if (document && !link && !(i > 1 && line[i - 2] == '=')) return "only in the text of a document";   // src="Hero.png" is a link
    return turned ? "the line turns letters or compares without them" : nullptr;
  };
  const std::string_view code = trimmed(line);
  const bool include = !code.empty() && code[0] == '#' && trimmed(code.substr(1)).substr(0, 7) == "include";
  std::vector<Name> found;
  // s is a piece of the line. What follows it is an ending that we put there.
  auto add = [&](std::string_view s, size_t at, bool link = false) {
    s = trimmed(s);
    if (s.size() > (careful ? 0 : 1) && s.size() <= kLongest) found.push_back({std::string(s), why(at, link), include, {{0, (size_t)(s.data() - line.data())}}});
  };

  // Two strings with a comma between them are a path only in a call like os.path.join() or Path.Combine().
  // A file may be one line of 8 MB, so nobody looks further than a name is long.
  auto joins = [&](size_t quote) {
    const size_t begin = quote > kLongest ? quote - kLongest : 0;
    size_t open = std::string_view(line).substr(begin, quote - begin).rfind('(');
    if (open == std::string::npos) return false;
    open += begin;
    size_t from = open;
    while (from > begin && (std::isalnum((unsigned char)line[from - 1]) || line[from - 1] == '_')) --from;
    const std::string call = foldCase(line.substr(from, open - from));
    return call.find("join") != std::string::npos || oneOf(call, {"path", "purepath", "combine", "resolve", "file", "of", "get"});
  };

  // Every stretch between two quotes of the same kind, whichever of them opens. What lies between two strings fits no file anyway.
  for (char q : {'"', '\'', '`'}) {
    struct Quoted { size_t from, to; std::string_view text; };
    std::vector<Quoted> strings;
    size_t last = std::string::npos;
    for (size_t i = 0; i < line.size(); ++i) {
      if (line[i] != q) continue;
      if (last != std::string::npos && i > last + 1 && i - last - 1 <= kLongest) {
        const std::string_view text = std::string_view(line).substr(last + 1, i - last - 1);
        add(text, last + 1);
        if (size_t colon = text.rfind(':'); colon != std::string::npos && colon > 1 && text.compare(colon, 3, "://") != 0)
          add(text.substr(colon + 1), last + 1);   // "image:Hero.png"
        strings.push_back({last, i, text});
      }
      last = i;
    }
    // join("Assets", "Hero.png"), Path("Assets") / "Hero.png" and "Assets/" + "Hero.png"
    for (size_t i = 0; i < strings.size(); ++i) {
      std::string joined(strings[i].text);
      std::vector<std::pair<size_t, size_t>> from{{0, strings[i].from + 1}};
      size_t end = strings[i].to;
      for (size_t k = i + 1; k < strings.size() && k < i + 12; ++k) {
        if (strings[k].from <= end) continue;
        std::string between;
        for (char c : line.substr(end + 1, strings[k].from - end - 1)) if (!blank(c) && c != ')') between += c;
        if ((between == "," && joins(strings[i].from)) || between == "/") joined += "/";
        else if (between != "+" && between != "..") break;
        from.push_back({joined.size(), strings[k].from + 1});
        joined += strings[k].text;
        end = strings[k].to;
        // Without the blanks around it, like the others.
        const std::string_view s = trimmed(joined);
        const size_t skipped = (size_t)(s.data() - joined.data());
        if (s.size() < 2 || s.size() > kLongest) continue;
        std::vector<std::pair<size_t, size_t>> pieces;
        for (auto [at, place] : from) {
          if (at <= skipped) pieces.assign(1, {0, place + skipped - at});
          else pieces.push_back({at - skipped, place});
        }
        found.push_back({std::string(s), why(strings[i].from + 1, false), include, std::move(pieces)});
      }
    }
  }

  auto closing = [&](char c, size_t from) {
    size_t at = std::string_view(line).substr(from, kLongest).find(c);
    return at == std::string::npos ? at : at + from;
  };
  // require("Lib.Player") opens Lib/Player.lua or Lib/Player/init.lua
  if (e == "lua")
    for (size_t i = 0; (i = line.find("require", i)) != std::string::npos; i += 7) {
      size_t from = i + 7;
      while (from < line.size() && (blank(line[from]) || line[from] == '(')) ++from;
      size_t to = from < line.size() && (line[from] == '"' || line[from] == '\'') ? closing(line[from], from + 1) : std::string::npos;
      if (to == std::string::npos) continue;
      std::string module = line.substr(from + 1, to - from - 1);
      std::replace(module.begin(), module.end(), '.', '/');
      if (module.empty()) continue;
      for (const char* end : {".lua", "/init.lua"})
        if (module.size() + 9 <= kLongest) found.push_back({module + end, why(from, false), include, {{0, from + 1}, {module.size(), Name::kNowhere}}});
    }
  // [text](Hero.png), url(Hero.png), src=Hero.png
  if (oneOf(e, {"md", "markdown", "mdx", "css", "scss", "less", "html", "htm", "vue", "svelte", "svg"}))
    for (size_t i = 0; (i = line.find('(', i)) != std::string::npos; ++i) {
      if (!(i && line[i - 1] == ']') && !(i > 2 && foldCase(line.substr(i - 3, 3)) == "url")) continue;
      size_t to = closing(')', i);
      if (to == std::string::npos) continue;
      std::string_view s = trimmed(std::string_view(line).substr(i + 1, to - i - 1));
      if (s.size() > 1 && s.front() == '<') s = s.substr(1, s.find('>') - 1);
      else s = s.substr(0, s.find(' '));   // a title may follow
      add(s, i, true);
    }
  // [text]: Hero.png and <img src=Hero.png>
  if (document && code.starts_with("["))
    if (const size_t colon = line.find("]: "); colon != std::string::npos) {
      std::string_view s = trimmed(std::string_view(line).substr(colon + 3));
      s = s.starts_with("<") ? s.substr(1, s.find('>') - 1) : s.substr(0, s.find(' '));
      add(s, colon + 3, true);
    }
  if (oneOf(e, {"html", "htm", "vue", "svelte", "md", "markdown"}))
    for (std::string_view mark : {" src=", " href="})
      for (size_t i = 0; (i = line.find(mark, i)) != std::string::npos; ++i) {
        const size_t from = i + mark.size(), to = std::min(line.find_first_of(" \t>", from), line.size());
        if (from < line.size() && line[from] != '"' && line[from] != '\'') add(std::string_view(line).substr(from, to - from), from, true);
      }

  // "-r base.txt" in a list for pip
  if (oneOf(e, {"txt", "in"}))
    for (std::string_view option : {"-r ", "-c ", "--requirement ", "--constraint ", "--requirement=", "--constraint="})
      if (code.starts_with(option)) add(code.substr(option.size(), std::min(code.find(" #"), code.size()) - option.size()), 0);

  // qw(Hero Tree) of Perl and %w[Hero Tree] of Ruby, also over several lines
  if (careful && oneOf(e, {"pl", "pm", "rb", "cr", "ex", "exs"})) {
    size_t from = line.size(), to = line.size();
    for (std::string_view mark : {"qw", "%w", "%W", "%i", "~w"})
      if (size_t at = line.find(mark); at != std::string::npos && at + 2 < line.size()) from = std::min(from, line.find_first_not_of(' ', at + 2));
    if (from < line.size()) ++from;
    else if (line.find_first_of("\"'`=({[,;") == std::string::npos) from = 0;
    for (size_t i = from; i < line.size(); i = to + 1) {
      to = std::min(line.find_first_of(" \t)]}>|/", i), line.size());
      add(std::string_view(line).substr(i, to - i), i);
    }
  }

  Bare kind = bareNames(file);
  if (careful && kind == No &&
      (oneOf(e, {"in", "am", "ac", "pro", "pri", "spec", "install", "bb", "ninja", "nsh"}) || oneOf(foldCase(lastPart(file)), {"dockerfile", "containerfile", "justfile", "pkgbuild", "manifest", "install", ".dockerignore", ".npmignore"})))
    kind = Words;
  if (kind != No) {
    // A .txt file is a list of names or running text. Running text has a stretch of four words and more that is no name.
    bool prose = false;
    if (e == "txt")
      for (size_t i = 0; i < line.size() && line.size() < 10000 && !prose;) {
        size_t to = std::min(line.find_first_of(",;:\t", i), line.size());
        const std::string_view part = trimmed(std::string_view(line).substr(i, to - i));
        prose = std::count(part.begin(), part.end(), ' ') > 2 && endingOf(std::string(part)).empty();
        i = to + 1;
      }
    const size_t before = found.size();
    static const std::string_view kEnds = "\t,;=<>|\"'`()[]{}";
    for (size_t i = 0; i <= line.size();) {
      size_t to = i;
      while (to < line.size() && kEnds.find(line[to]) == std::string_view::npos && !(kind == Words && line[to] == ' ')) ++to;
      std::string_view field = std::string_view(line).substr(i, to - i);
      if (kind == Fields && oneOf(e, {"yml", "yaml", "toml", "properties", "conf"}))   // "image: Hero.png # a picture"
        if (size_t mark = field.find(" #"); mark != std::string_view::npos) field = field.substr(0, mark);
      add(field, i);
      // "image: Hero.png" and "- Hero.png"
      if (size_t colon = field.find(": "); colon != std::string_view::npos) add(field.substr(colon + 2), i);
      std::string_view item = trimmed(field);
      if (item.substr(0, 2) == "- ") add(item.substr(2), i);
      i = to + 1;
    }
    if (careful)   // "Hero_@(1|2).png"
      for (size_t i = 0; i < line.size();) {
        const size_t to = std::min(line.find_first_of(" \t\"'", i), line.size());
        const std::string_view token = std::string_view(line).substr(i, to - i);
        if (token.find_first_of("([{") != std::string_view::npos) add(token, i);
        i = to + 1;
      }
    if (prose) for (size_t i = before; i < found.size(); ++i) if (!found[i].why) found[i].why = "only in the text of a document";
  }
  return found;
}

namespace {

class Project {
 public:
  void add(std::string path, bool folder) {
    paths_.push_back({std::move(path), folder});
    const std::string& p = paths_.back().first;
    byName_[foldCase(lastPart(p))].push_back(paths_.size() - 1);
  }
  // 0: fits nothing, 1: right, 2: wrong. A picture may lie anywhere, because programs put folders in front of its name. Source code
  // has to be where the name leads from the folder of the text, or from one above it. Names like "test.xml" are too common.
  int look(const std::string& name, const std::string& text, bool relative, bool include, bool anywhere, std::string& real, std::uint64_t& others, bool& unclear) const {
    auto it = byName_.find(foldCase(lastPart(name)));
    if (it == byName_.end()) return 0;
    const std::string folded = foldCase(name);
    const std::string* best = nullptr;
    others = 0;
    unclear = false;
    std::string spelled;
    for (size_t i : it->second) {
      const auto& [p, folder] = paths_[i];
      if (folder && name.find('/') == std::string::npos) continue;   // "Company.Tool" is more often a name than a folder
      if (p.size() < name.size() || (p.size() > name.size() && p[p.size() - name.size() - 1] != '/')) continue;
      std::string end = p.substr(p.size() - name.size());
      if (end == name) return 1;
      if (foldCase(end) != folded || !(anywhere || leadsTo(name, text, p, relative) || (include && header(text, p)))) continue;
      if (best) ++others;
      if (best && end != spelled) unclear = true;
      spelled = std::move(end);
      if (!best || p.size() < best->size() || (p.size() == best->size() && p < *best)) best = &p;
    }
    if (!best) return 0;
    real = *best;
    return 2;
  }

  // A file or folder of exactly this name, or with folders in front of it.
  bool has(const std::string& name) const {
    auto it = byName_.find(foldCase(lastPart(name)));
    return it != byName_.end() && std::any_of(it->second.begin(), it->second.end(), [&](size_t i) { return paths_[i].first == name || paths_[i].first.ends_with("/" + name); });
  }

  // A file or folder of this name in any letters, wherever it lies.
  bool knows(const std::string& last) const { return byName_.count(foldCase(last)) > 0; }

 private:
  // From the folder of the text or one above it. A single word has to be in the same folder or in the root.
  static bool leadsTo(const std::string& name, const std::string& text, const std::string& p, bool relative) {
    const std::string folder = p.substr(0, p.size() - name.size());
    return relative || name.find('/') != std::string::npos ? onTheWay(text, folder) : folder.empty() || folder == text.substr(0, text.rfind('/') + 1);
  }
  static bool onTheWay(const std::string& text, const std::string& folder) { return text.compare(0, folder.size(), folder) == 0; }
  // Compilers get a list of folders. Those of another part of the project are hardly in it, unless they are there for that.
  static bool header(const std::string& text, const std::string& file) {
    const std::string part = file.substr(0, file.find('/') + 1);
    return onTheWay(text, part) || foldCase("/" + file).find("/inc") != std::string::npos || part == "src/";
  }

  std::vector<std::pair<std::string, bool>> paths_;   // true for a folder
  std::unordered_map<std::string, std::vector<size_t>> byName_;
};

}  // namespace

// What a written name says about a file here, or nothing: "./Hero.png?v=2" is "Hero.png".
// relative says that the name tells where to start. source says for every letter that is left where it was in s.
static std::string cleaned(std::string s, bool& relative, std::vector<size_t>& source) {
  source.clear();
  relative = s.rfind("./", 0) == 0 || s.rfind("../", 0) == 0 || s.rfind(".\\", 0) == 0 || s.rfind("..\\", 0) == 0;
  size_t cut = s.rfind("res://", 0) == 0 ? 6 : 0;
  if (s.rfind("avares://", 0) == 0) cut = std::min(s.find('/', 9), s.size());   // Avalonia, with the name of a library in front
  s.erase(0, cut);
  if (s.find("://") != std::string::npos) return "";
  if (s.rfind("//", 0) == 0 || s.rfind("\\\\", 0) == 0 || s[0] == '~' || (s.size() > 1 && s[1] == ':')) return "";
  std::string out;
  std::vector<size_t> was;
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if ((unsigned char)c < 0x20 || c == '*' || c == '"' || c == '<' || c == '>' || c == '|' || c == '\n') return "";
    if (c == '?' || (c == '#' && i && s.compare(i, 2, "#{") != 0)) break;
    if (c == '%' && s.compare(i, 3, "%20") == 0) { c = ' '; i += 2; }
    if (c == '\\') c = '/';
    if (c == '/' && !out.empty() && out.back() == '/') continue;
    out += c;
    was.push_back(i + cut);
  }
  // "." and ".." say where to start, and that we do not know for sure.
  std::vector<std::pair<size_t, std::string>> parts;
  for (size_t i = 0; i < out.size();) {
    size_t j = std::min(out.find('/', i), out.size());
    std::string part = out.substr(i, j - i);
    const size_t from = i;
    i = j + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") { if (!parts.empty()) parts.pop_back(); }
    else if (part.find_first_of("${}%") != std::string::npos || (part[0] == '@' && !from && j < out.size())) parts.clear();   // "$ROOT/", "{folder}/", "@/" and "@assets/" stand for a folder
    else parts.push_back({from, part});
  }
  if (!out.empty() && out.back() != '/' && parts.empty()) return "";
  std::string joined;
  for (auto& [from, part] : parts) {
    if (!joined.empty()) { joined += "/"; source.push_back(Name::kNowhere); }
    for (size_t i = 0; i < part.size(); ++i) source.push_back(was[from + i]);
    joined += part;
  }
  return joined;
}

bool skippedFolder(const std::string& name) {
  return oneOf(name, {".git", ".hg", ".svn", "node_modules", ".venv", "venv", "__pycache__", "site-packages"});
}

// Programs put folders in front of the names of their data. We found nobody who does that for source code.
static bool mayLieAnywhere(const std::string& name) {
  return picture(name) || (name.find('/') != std::string::npos && oneOf(endingOf(name), {"csv", "tsv", "json", "txt", "ini", "dat", "lvl", "map"}));
}

// "Node.js" is a program and "Docs" may be a headline.
static bool telling(const std::string& name) {
  const std::string e = endingOf(name);
  if (e.empty()) return false;
  return name.find('/') != std::string::npos || !oneOf(e, {"js", "io", "net", "md"});
}

// Reads a whole text file as UTF-8. Returns false when it is no text.
// bytes gets the file as it is, but only when that is something else.
static bool textOf(std::ifstream& f, std::string& text, std::string& bytes) {
  text.assign(std::istreambuf_iterator<char>(f), {});
  bytes.clear();
  const auto byte = [&](size_t i) { return (unsigned char)text[i]; };
  if (text.size() > 1 && ((byte(0) == 0xff && byte(1) == 0xfe) || (byte(0) == 0xfe && byte(1) == 0xff))) {   // UTF-16, as Visual Studio writes it
    const bool little = byte(0) == 0xff;
    std::string out;
    for (size_t i = 2; i + 1 < text.size(); i += 2) {
      unsigned c = little ? byte(i) | byte(i + 1) << 8 : byte(i + 1) | byte(i) << 8;
      if (c < 0x80) out += (char)c;
      else if (c < 0x800) { out += (char)(0xc0 | c >> 6); out += (char)(0x80 | (c & 63)); }
      else { out += (char)(0xe0 | c >> 12); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
    }
    bytes = std::exchange(text, std::move(out));
    return true;
  }
  return text.find('\0') == std::string::npos;
}

// Tests make their own files, and write names wrong on purpose. Those that open a wrong one fail when they run.
static bool inTests(const std::string& path) {
  // "latest/" and "testimonials.html" only have the letters.
  auto any = [](std::string_view s, std::initializer_list<std::string_view> words, bool begins) {
    return std::any_of(words.begin(), words.end(), [&](auto w) { return begins ? s.starts_with(w) : s.ends_with(w); });
  };
  const std::string p = foldCase(path);
  for (size_t i = 0; i < p.size();) {
    const size_t to = std::min(p.find('/', i), p.size());
    const std::string_view part = std::string_view(p).substr(i, to - i);
    if (part.starts_with("test") && !any(part, {"testament", "testif", "testimon", "testosteron"}, true)) return true;
    if (to < p.size()) {
      const std::string_view one = part.ends_with("s") ? part.substr(0, part.size() - 1) : part;
      if (part == "spec" || (one.ends_with("test") && !any(one, {"latest", "contest", "protest", "greatest", "fastest", "shortest", "lightest", "brightest", "smartest", "softest", "hottest", "cutest"}, false))) return true;
    }
    i = to + 1;
  }
  return p.find(".test.") != std::string::npos || p.find("_test.") != std::string::npos || p.find(".spec.") != std::string::npos;
}

// "lib/box" for lib/box.lua and lib/box/init.lua
static std::string moduleOf(const std::string& name) {
  for (std::string_view end : {"/init.lua", ".lua"}) if (name.ends_with(end)) return name.substr(0, name.size() - end.size());
  return name;
}

const std::string kPatchStart = "rsPathCase corrects wrong letters in file names.";
static const std::string kReportStart = "{\n  \"version\": \"";

// What --json and --patch wrote earlier repeats the wrong names, and is no part of the project.
static bool ours(const std::string& text) {
  return text.starts_with(kPatchStart) || (text.starts_with(kReportStart) && (text.find("\n  \"names_ignored\": ") != std::string::npos || text.find("\n  \"requests_under_root\": ") != std::string::npos));
}

// Letters of one line that are to change, and what they become.
using Letters = std::map<size_t, char>;

// The letters to change so that n names real. False when one of them stands nowhere in the line.
static bool correct(const Name& n, const std::string& name, const std::vector<size_t>& source, const std::string& real, const std::string& line, Letters& to) {
  const std::string_view right = std::string_view(real).substr(real.size() - name.size());
  for (size_t i = 0; i < name.size(); ++i) {
    if (name[i] == right[i]) continue;
    if (source[i] == Name::kNowhere) return false;
    auto piece = std::prev(std::partition_point(n.from.begin(), n.from.end(), [&](auto& p) { return p.first <= source[i]; }));
    if (piece->second == Name::kNowhere) return false;
    const size_t at = piece->second + source[i] - piece->first;
    if (at >= line.size() || line[at] != name[i]) return false;
    to[at] = right[i];
  }
  return !to.empty();
}

std::string quotedPath(const std::string& path) {
  if (!path.ends_with(" ") && std::none_of(path.begin(), path.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f || c == '"' || c == '\\'; })) return path;
  std::string s = "\"";
  for (unsigned char c : path) {
    if (c == '"' || c == '\\') { s += '\\'; s += (char)c; }
    else if (c < 0x20 || c == 0x7f) { s += '\\'; s += (char)('0' + (c >> 6)); s += (char)('0' + (c >> 3 & 7)); s += (char)('0' + (c & 7)); }
    else s += (char)c;
  }
  return s + "\"";
}

// The same behind "---" and "+++", where a name with a blank needs an end.
static std::string patchPath(const std::string& path) {
  const std::string s = quotedPath(path);
  return s[0] == '"' || s.find(' ') == std::string::npos ? s : s + "\t";
}

// The difference between bytes and bytes with these letters changed. A change never adds or removes a byte.
// There is no "diff --git" line: git would then take the names from the top of the repository and skip in silence what it does not find there.
static std::string difference(const std::string& path, const std::string& bytes, const Letters& letters) {
  constexpr size_t kAround = 3;
  std::vector<size_t> starts{0};
  for (size_t i = 0; (i = bytes.find('\n', i)) != std::string::npos;) if (++i < bytes.size()) starts.push_back(i);
  auto text = [&](size_t n, char mark, bool changed) {
    const size_t from = starts[n], to = n + 1 < starts.size() ? starts[n + 1] : bytes.size();
    std::string s = mark + bytes.substr(from, to - from);
    if (changed) for (auto it = letters.lower_bound(from); it != letters.end() && it->first < to; ++it) s[1 + it->first - from] = it->second;
    if (s.back() != '\n') s += "\n\\ No newline at end of file\n";
    return s;
  };
  std::vector<size_t> lines;   // with a change
  for (auto& [at, letter] : letters) {
    size_t n = (size_t)(std::upper_bound(starts.begin(), starts.end(), at) - starts.begin()) - 1;
    if (lines.empty() || lines.back() != n) lines.push_back(n);
  }
  std::string s = "--- " + patchPath("a/" + path) + "\n+++ " + patchPath("b/" + path) + "\n";
  for (size_t i = 0; i < lines.size();) {
    size_t last = i;
    while (last + 1 < lines.size() && lines[last + 1] - lines[last] <= 2 * kAround) ++last;
    const size_t from = lines[i] - std::min(lines[i], kAround), to = std::min(lines[last] + kAround + 1, starts.size());
    const std::string range = std::to_string(from + 1) + "," + std::to_string(to - from);
    s += "@@ -" + range + " +" + range + " @@\n";
    for (size_t n = from; n < to;) {
      if (i > last || n != lines[i]) { s += text(n++, ' ', false); continue; }
      size_t end = i;   // lines in a row go together
      while (end < last && lines[end + 1] == lines[end] + 1) ++end;
      for (size_t k = i; k <= end; ++k) s += text(lines[k], '-', false);
      for (size_t k = i; k <= end; ++k) s += text(lines[k], '+', true);
      n = lines[end] + 1;
      i = end + 1;
    }
  }
  return s;
}

// From places in the text that textOf() made out of UTF-16 to places in the file.
static Letters inUtf16(const Letters& letters, const std::string& bytes) {
  const size_t low = (unsigned char)bytes[0] == 0xff ? 0 : 1;
  Letters out;
  auto next = letters.begin();
  for (size_t i = 2, at = 0; i + 1 < bytes.size() && next != letters.end(); i += 2) {
    if (at == next->first) { out[i + low] = next->second; ++next; }
    const unsigned c = (unsigned char)bytes[i + low] | (unsigned char)bytes[i + 1 - low] << 8;
    at += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
  }
  return out;
}

// Everything under the root, and its files with their sizes in the order of their names.
static std::vector<std::pair<std::string, std::uint64_t>> walk(const std::string& root, Project& project, std::vector<std::string>& failed, std::vector<std::string>* links = nullptr) {
  std::vector<std::pair<std::string, std::uint64_t>> files;
  // Folders one by one, because a folder that we may not open must not end the walk.
  std::vector<std::string> folders{""};
  while (!folders.empty()) {
    const std::string folder = std::move(folders.back());
    folders.pop_back();
    std::error_code ec;
    fs::directory_iterator it(forSystem(folder.empty() ? root : root + "/" + folder), ec), end;
    if (ec) { failed.push_back(folder.empty() ? "." : folder); continue; }
    while (it != end) {
      const std::string name = toUtf8(it->path().filename());
      const std::string path = folder.empty() ? name : folder + "/" + name;
      std::error_code no;
      const auto status = it->symlink_status(no);
      if (!skippedFolder(name)) {
        project.add(path, fs::is_directory(status));
        if (fs::is_directory(status)) folders.push_back(path);
        else if (fs::is_regular_file(status)) files.push_back({path, it->file_size(no)});
        else if (links && fs::is_symlink(status)) links->push_back(path);
      }
      it.increment(ec);
      if (ec) { failed.push_back(folder.empty() ? "." : folder); break; }
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

ReadResult readProject(const std::string& root, const std::vector<std::string>& ignore, bool patch) {
  ReadResult r;
  r.root = root;
  Project project;
  const auto texts = walk(root, project, r.failed);
  auto ignored = [&](const std::string& path) { return std::any_of(ignore.begin(), ignore.end(), [&](auto& g) { return globMatch(g, path); }); };

  std::map<std::string, Written> wrong;
  std::string text, bytes;
  std::vector<size_t> source;
  std::optional<GitRules> git;
  if (patch) git.emplace(root);
  std::map<GitRules::Ends, std::uint64_t> newEnds;
  std::map<std::string, std::vector<std::string>> refusedFiles;   // by the reason
  for (auto& [path, size] : texts) {
    if (ignored(path)) continue;
    std::ifstream f(forSystem(root + "/" + path), std::ios::binary);
    if (!f) { r.failed.push_back(path); continue; }
    if (size > kLargest) {
      std::array<char, 4096> start{};
      f.read(start.data(), start.size());
      r.large += std::find(start.begin(), start.begin() + f.gcount(), '\0') == start.begin() + f.gcount();
      continue;
    }
    if (!textOf(f, text, bytes) || ours(text)) continue;
    Letters letters;   // to change in this file
    const char* refused = patch ? git->refuses(path, bytes.empty() ? text : bytes) : nullptr;
    ++r.files;
    bool inBlock = false, skippedHere = false;
    const bool test = inTests(path);
    std::uint64_t number = 0;
    for (size_t i = 0; i < text.size();) {
      size_t to = std::min(text.find('\n', i), text.size());
      ++number;
      std::set<std::string> here;
      std::map<std::string, Written> wrongHere;
      std::set<std::string> right;     // in small letters
      std::set<std::string> modules;   // require() found their file
      std::map<std::string, std::vector<std::pair<bool, Letters>>> fixes;   // for every place of a wrong name in this line
      const std::string line = text.substr(i, to - i);
      auto fix = [&](const Name& n, const std::string& name) {
        auto w = wrongHere.find(name);
        if (!patch || w == wrongHere.end() || n.why || test) return;
        Letters change;
        if (refused) skippedHere = true, w->second.places[0].refused = refused;
        const bool can = !refused && !w->second.unclear && correct(n, name, source, w->second.real, line, change);
        fixes[name].push_back({can, std::move(change)});
      };
      for (auto& n : namesIn(line, path, inBlock)) {
        bool relative = false;
        const std::string name = cleaned(n.text, relative, source);
        if (name.empty() || !telling(name)) continue;
        if (!here.insert(name).second) { fix(n, name); continue; }
        std::string real;
        std::uint64_t others = 0;
        bool unclear = false;
        int kind = project.look(name, path, relative, n.include, mayLieAnywhere(name), real, others, unclear);
        if (!kind) continue;
        ++r.names;
        if (kind == 1) { right.insert(foldCase(name)); modules.insert(moduleOf(name)); continue; }
        if (ignored(name)) { ++r.ignored; continue; }
        const char* why = n.why ? n.why : test ? "only in a test" : real == path ? "a file that names itself" : nullptr;
        wrongHere[name] = {name, real, others, {{path, number, why}}, unclear};
        fix(n, name);
      }
      Letters lineLetters;
      for (auto& [name, w] : wrongHere) {
        if (modules.count(moduleOf(name))) continue;
        // <file name="SYSTEM.CNF" source="system.cnf"/>
        if (!w.places[0].why && right.count(foldCase(name))) w.places[0].why = "the right name is on the same line";
        if (auto all = fixes.find(name); all != fixes.end() && !w.places[0].why) {
          // Two names may share a letter and want it differently. Then neither gets it.
          w.places[0].patched = std::all_of(all->second.begin(), all->second.end(), [&](auto& f) {
            return f.first && std::all_of(f.second.begin(), f.second.end(), [&](auto& l) { auto had = lineLetters.find(l.first); return had == lineLetters.end() || had->second == l.second; });
          });
          if (w.places[0].patched) for (auto& f : all->second) lineLetters.insert(f.second.begin(), f.second.end());
        }
        // join("assets", "Hero.png") says it twice, once with the folder
        bool twice = false;
        for (size_t at = name.find('/'); at != std::string::npos && !twice; at = name.find('/', at + 1)) {
          auto shorter = wrongHere.find(name.substr(at + 1));
          twice = shorter != wrongHere.end() && shorter->second.real == w.real;
        }
        if (twice) continue;
        r.patchedNames += w.places[0].patched;
        Written& all = wrong[name];
        if (all.places.empty()) all = w;
        else all.places.push_back(w.places[0]);
      }
      for (auto& [at, letter] : lineLetters) letters.emplace_hint(letters.end(), i + at, letter);
      i = to + 1;
    }
    if (skippedHere) refusedFiles[refused].push_back(path);
    if (letters.empty()) continue;
    const std::string change = difference(path, bytes.empty() ? text : bytes, bytes.empty() ? letters : inUtf16(letters, bytes));
    ++newEnds[git->endsOf(path, bytes.empty() ? text : bytes, change.find("\r\n") != std::string::npos)];
    r.patch += change;
    ++r.patchedFiles;
  }
  for (auto& [ends, n] : newEnds)
    if (ends != GitRules::Same)
      r.gitNotes.push_back(endsNote(ends == GitRules::Windows, n));
  for (auto& [why, files] : refusedFiles) {
    std::string which;
    for (size_t i = 0; i < files.size() && i < 3; ++i) which += (i ? ", " : "") + files[i];
    if (files.size() > 3) which += " and " + std::to_string(files.size() - 3) + " more";
    r.gitNotes.push_back("not in the patch because of " + why + ", git might refuse all of it: " + which);
  }
  for (int notes : {0, 1})
    for (auto& [name, w] : wrong) if (w.note() == (bool)notes) r.findings.push_back(w);
  return r;
}

static bool letterOrDigit(char c) { return std::isalnum((unsigned char)c); }

// A new word may start between these two: "Drop_1", "Level1", "heroBig".
static bool wordEnds(char before, char after) {
  if (!letterOrDigit(before) || !letterOrDigit(after)) return true;
  const bool digit = std::isdigit((unsigned char)before), next = std::isdigit((unsigned char)after);
  return digit != next || (std::islower((unsigned char)before) && std::isupper((unsigned char)after));
}

// What a program fills in or searches for becomes a "*": "Drop_{n}", "Drop_%02d", "$dir", "Drop_[0-9]", "Drop_\d+", "Drop_(.*)".
static std::string withHoles(const std::string& s, bool windows) {
  auto closing = [&](size_t from, char open, char close) {
    size_t deep = 0;
    for (size_t i = from; i < s.size(); ++i)
      if (s[i] == open) ++deep;
      else if (s[i] == close && !--deep) return i;
    return s.size() - 1;
  };
  auto word = [&](size_t i) {
    while (i < s.size() && (letterOrDigit(s[i]) || s[i] == '_')) ++i;
    return i;
  };
  std::string out;
  auto hole = [&] { if (out.empty() || out.back() != '*') out += '*'; };
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i], next = i + 1 < s.size() ? s[i + 1] : '\0';
    if (c == '{') { hole(); i = closing(i, '{', '}'); }
    else if (c == '[') { hole(); i = closing(i, '[', ']'); }
    else if (c == '(') { hole(); i = closing(i, '(', ')'); }
    else if (c == '<') { hole(); i = closing(i, '<', '>'); }
    else if (c == '*' || c == '?' || c == '#') hole();
    else if (c == '$') {
      hole();
      if (next != '{' && next != '(') i = word(i + 1) - 1;
    } else if (c == '%') {   // "%02d", or "%DIR%" of Windows
      hole();
      size_t to = i + 1;
      while (to < s.size() && (std::isdigit((unsigned char)s[to]) || std::string_view("-+ .#l").find(s[to]) != std::string_view::npos)) ++to;
      const size_t end = word(i + 1);
      if (windows && end > i + 1 && end < s.size() && s[end] == '%') i = end;
      else if (to < s.size() && std::isalpha((unsigned char)s[to])) i = to;
    } else out += c;
  }
  return out;
}

// The signs that withHoles() leaves alone because they may also be letters of a name: "%(n)s" of Python, "%zu" of C, "%1" of Qt, "%2$s" of Java,
// "@n" of Razor, "@N@" of CMake, "!n!" of cmd.exe, and "[0-9]+", ".*" and "^" of a search pattern. Everything else stays as it is.
static std::string widerHoles(const std::string& s) {
  auto behind = [&](size_t i) {   // what closes the bracket at i
    const char open = s[i], close = open == '(' ? ')' : open == '[' ? ']' : '}';
    size_t deep = 0;
    for (; i < s.size(); ++i)
      if (s[i] == open) ++deep;
      else if (s[i] == close && !--deep) return i + 1;
    return s.size();
  };
  auto digit = [&](size_t i) { return i < s.size() && std::isdigit((unsigned char)s[i]); };
  auto alpha = [&](size_t i) { return i < s.size() && std::isalpha((unsigned char)s[i]); };
  auto one = [&](size_t i, std::string_view of) { return i < s.size() && of.find(s[i]) != std::string_view::npos; };
  auto word = [&](size_t i) {
    while (i < s.size() && (letterOrDigit(s[i]) || s[i] == '_')) ++i;
    return i;
  };
  std::string out;
  for (size_t i = 0; i < s.size();) {
    size_t to = i;
    if (s[i] == '^') { ++i; continue; }
    if (s[i] == '%') {
      to = i + 1;
      const bool named = one(to, "({");
      if (named) to = behind(to);
      const size_t numbers = to;
      while (digit(to)) ++to;
      if (named || to == numbers || one(to, "$")) {   // not "%1" alone
        while (digit(to) || one(to, "$-+ .#*'")) ++to;
        while (one(to, "hlLqjztI") && (alpha(to + 1) || digit(to + 1))) { ++to; while (digit(to)) ++to; }
        if (alpha(to)) ++to;
        else if (!named) to = numbers;
      }
    } else if (s[i] == '@' && (one(i + 1, "({[") || alpha(i + 1))) {
      to = alpha(i + 1) ? word(i + 1) : behind(i + 1);
      if (one(to, "@")) ++to;
    } else if (s[i] == '!' && word(i + 1) > i + 1 && one(word(i + 1), "!")) {
      to = word(i + 1) + 1;
    } else if (one(i, "([{")) {
      to = behind(i);
    } else if (s[i] == '.' && one(i + 1, "*+?{")) {
      to = i + 1;
    }
    if (to == i) { out += s[i++]; continue; }
    while (one(to, "*+?{")) to = s[to] == '{' ? behind(to) : to + 1;   // how often
    out += '*';
    i = to;
  }
  return out;
}

// A name in a text can also be only the start of the name of a file, or its end.
struct Piece {
  std::string name, last;
  bool holes = false, glued = false;   // glued: the program puts something in front of it or behind it
  std::string longest;                 // the longest stretch between the holes
};

static void addPiece(std::vector<Piece>& all, std::string name, bool glued, bool windows = false) {
  if (!windows && std::count(name.begin(), name.end(), '%') > 1) addPiece(all, name, glued, true);   // "%s_Big%s" or "%DIR%"
  Piece p;
  p.glued = glued;
  p.last = lastPart(withHoles(name, windows));
  if (p.last.empty() || p.last == "*") return;
  p.holes = p.last.find('*') != std::string::npos;
  for (size_t i = 0; i <= p.last.size();) {
    const size_t to = std::min(p.last.find('*', i), p.last.size());
    if (to - i > p.longest.size()) p.longest = p.last.substr(i, to - i);
    i = to + 1;
  }
  while (name.starts_with("./") || name.starts_with("../")) name.erase(0, name.find('/') + 1);
  p.name = std::move(name);
  all.push_back(std::move(p));
}

// The strings of a line that the program puts something in front of or behind: "Hero" + n, "Hero" .. n, "Hero" & n, "Hero" << n
static std::set<std::string> gluedIn(const std::string& line) {
  std::set<std::string> all;
  const std::string_view whole = line;
  auto beside = [&](size_t from, size_t to) {   // the places of the two quotes
    while (from && blank(line[from - 1])) --from;
    for (++to; to < line.size() && blank(line[to]);) ++to;
    const std::string_view before = whole.substr(0, from), after = whole.substr(std::min(to, line.size()));
    for (std::string_view sign : {"+", "..", "&", "<<", "~"}) if (before.ends_with(sign) || after.starts_with(sign)) return true;
    return false;
  };
  for (char q : {'"', '\'', '`'})
    for (size_t last = line.find(q), i; last != std::string::npos && (i = line.find(q, last + 1)) != std::string::npos; last = i)
      if (i - last <= kLongest && beside(last, i)) all.insert(std::string(trimmed(whole.substr(last + 1, i - last - 1))));
  return all;
}

static std::vector<Piece> piecesOf(const std::string& text, bool glued) {
  std::vector<Piece> all;
  std::string path = text;
  std::replace(path.begin(), path.end(), '\\', '/');
  auto add = [&](const std::string& name, bool beside) {
    addPiece(all, name, beside);
    if (const std::string wider = widerHoles(name); wider != name) addPiece(all, wider, beside);
  };
  add(path, glued);
  if (size_t at = text.find('\\'); at != std::string::npos) {   // "Drop_\d+\.ogg" is a search pattern, "Drop_\(n)" is Swift
    std::string pattern;
    const bool anyLetter = text.find("\\.") != std::string::npos;   // then a "." without it stands for any letter
    for (size_t i = 0; i < text.size(); ++i) {
      if (text[i] != '\\' || ++i == text.size()) {
        if (i < text.size()) pattern += anyLetter && text[i] == '.' ? '*' : text[i];
        if (pattern.ends_with("*") && i + 1 < text.size() && (text[i + 1] == '+' || text[i + 1] == '*')) ++i;   // ".+"
        continue;
      }
      if (std::string_view("dwsDWS").find(text[i]) == std::string_view::npos) pattern += text[i];
      else { pattern += '*'; if (i + 1 < text.size() && (text[i + 1] == '+' || text[i + 1] == '*')) ++i; }
    }
    add(pattern, glued);
  }
  // "play Drop_%d.ogg now"
  if (path.find(' ') != std::string::npos)
    for (size_t i = 0; i < path.size();) {
      const size_t to = std::min(path.find(' ', i), path.size());
      const std::string token = path.substr(i, to - i);
      if (token.find_first_of("/*?{%$[@!") != std::string::npos) add(token, false);
      i = to + 1;
    }
  return all;
}

// Start: a word that a longer name begins with, and the line puts nothing behind it. Inside: the same, but it ends in the middle of a word there.
enum class Means { No, Inside, Start, Yes };

// Does this piece mean the file at path, and not only what it is going to be called?
static Means mayMean(const Piece& piece, const std::string& path, const std::string& file, const std::string& other, const Project& project) {
  const std::string& s = piece.last;
  if (s == file) {
    // "sound/Hero.ogg" is another file when there is one.
    const bool same = piece.name == path || path.ends_with("/" + piece.name);
    return same || !project.has(piece.name) ? Means::Yes : Means::No;
  }
  if (!piece.holes) {
    if (s.size() >= file.size()) return Means::No;
    if (file.starts_with(s) && !other.starts_with(s)) {
      if (s == file.substr(0, file.rfind('.')) || s == file.substr(0, file.find('.', 1))) return Means::Yes;
      if (s.size() > 2 && wordEnds(s.back(), file[s.size()])) return piece.glued || piece.name.find('/') != std::string::npos ? Means::Yes : Means::Start;
      if (s.size() > 2 && !piece.glued) return Means::Inside;
    }
    // "_Big.png" behind the name of a hero. "PNG" alone is a word like any other.
    if (file.ends_with(s) && !other.ends_with(s) && s.size() > 2 && s.find('.') != std::string::npos && wordEnds(file[file.size() - s.size() - 1], s[0])) return Means::Yes;
    if (!piece.glued || s.size() < 2) return Means::No;
    if (s.size() > 2 && ((file.starts_with(s) && !other.starts_with(s)) || (file.ends_with(s) && !other.ends_with(s)))) return Means::Yes;
    for (size_t at = 0; (at = file.find(s, at)) != std::string::npos; ++at) {
      const size_t end = at + s.size();
      if (other.compare(at, s.size(), s) != 0 && (!at || wordEnds(file[at - 1], s[0])) && (end == file.size() || wordEnds(s.back(), file[end]))) return Means::Yes;
    }
    return Means::No;
  }
  if (file.find(piece.longest) == std::string::npos) return Means::No;
  auto only = [&](const std::string& pattern) { return globMatch(pattern, file) && !globMatch(pattern, other); };
  // "Up{n}" is enough, "P{n}" only with a folder in front.
  if (only(s) && (piece.longest.size() > 1 || s.back() != '*' || piece.name.find('/') != std::string::npos)) return Means::Yes;
  // The program may go on with an ending, or put something in front.
  return piece.longest.size() > 2 && (only(s + "*") || only("*" + s) || only("*" + s + "*")) ? Means::Yes : Means::No;
}

// The same text with "%20", "&amp;", "\u00e9" and "\ " as the letters that they stand for. Every line stays a line.
static std::string plainLetters(const std::string& text) {
  std::string out;
  auto add = [&](std::uint32_t c) {
    if (c < 0x20) out += ' ';
    else if (c < 0x80) out += (char)c;
    else if (c < 0x800) { out += (char)(0xc0 | c >> 6); out += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { out += (char)(0xe0 | c >> 12); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
    else { out += (char)(0xf0 | (c >> 18 & 7)); out += (char)(0x80 | (c >> 12 & 63)); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
  };
  // Reads up to most digits at i and moves i behind them. False when there are fewer than least.
  auto number = [&](size_t& i, size_t least, size_t most, unsigned base, std::uint32_t& n) {
    size_t digits = 0;
    n = 0;
    for (; digits < most && i < text.size() && std::isxdigit((unsigned char)text[i]); ++i, ++digits) {
      const unsigned d = std::isdigit((unsigned char)text[i]) ? text[i] - '0' : (text[i] | 32) - 'a' + 10;
      if (d >= base) break;
      n = n * base + d;
    }
    return digits >= least;
  };
  static const std::pair<std::string_view, char> kEntities[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&nbsp;", ' '}};
  for (size_t i = 0; i < text.size();) {
    std::uint32_t n = 0;
    size_t to = i;
    if (text[i] == '%' && number(to = i + 1, 2, 2, 16, n)) {
      if (n < 0x20) out += ' '; else out += (char)n;   // one byte of a letter
      i = to;
    } else if (text[i] == '&') {
      auto it = std::find_if(std::begin(kEntities), std::end(kEntities), [&](auto& e) { return text.compare(i, e.first.size(), e.first) == 0; });
      const bool hex = i + 2 < text.size() && text[i + 1] == '#' && (text[i + 2] | 32) == 'x';
      if (it != std::end(kEntities)) { out += it->second; i += it->first.size(); }
      else if (text.compare(i, 2, "&#") == 0 && number(to = i + (hex ? 3 : 2), 1, 7, hex ? 16 : 10, n) && to < text.size() && text[to] == ';') { add(n); i = to + 1; }
      else out += text[i++];
    } else if (text[i] == '\\' && i + 1 < text.size()) {
      const char c = text[i + 1];
      const bool braces = c == 'u' && i + 2 < text.size() && text[i + 2] == '{';
      if (braces && number(to = i + 3, 1, 6, 16, n) && to < text.size() && text[to] == '}') { add(n); i = to + 1; }
      else if (c == 'u' && number(to = i + 2, 4, 4, 16, n)) {
        std::uint32_t low = 0;
        if (n >= 0xd800 && n < 0xdc00 && text.compare(to, 2, "\\u") == 0) {
          size_t after = to + 2;
          if (number(after, 4, 4, 16, low) && low >= 0xdc00 && low < 0xe000) { n = 0x10000 + ((n - 0xd800) << 10) + (low - 0xdc00); to = after; }
        }
        add(n);
        i = to;
      } else if (c == 'x' && number(to = i + 2, 2, 2, 16, n)) { add(n); i = to; }
      else if (c == ' ' || c == 'n' || c == 't' || c == 'r') { out += ' '; i += 2; }
      else if (c == '/' || c == '\'' || c == '&' || c == '(' || c == ')') { out += c; i += 2; }
      else { out += "\\"; out += c == '\n' ? "" : std::string(1, c); i += c == '\n' ? 1 : 2; }
    } else out += text[i++];
  }
  return out;
}

namespace {
struct Sought {
  const std::string* path;
  std::string file, other;     // its name now, and the one it would get
  bool found = false;
  std::uint64_t line = 0;      // the last one that may name it
  std::optional<Place> start;  // where a word stands that its name begins with
  size_t word = 0;             // the length of the shortest such word
  std::map<std::string, Place> rests;   // what is left of the name behind words that end in the middle of one of its own
  std::optional<Place> between;         // one of these rests stands somewhere too
  bool whole = false;          // some text has the new name in full
  bool parts = false;          // the project may put such a name together
};

// Finds the files that a line may name. Most lines name none, and taking them apart is slow. Whatever tells the two names apart has
// a letter that changes, and that comes with one of its neighbours, or stands alone as in "P{n}.png".
class Hints {
 public:
  explicit Hints(std::vector<Sought>& sought) : two_(1 << 16), one_(256) {
    for (auto& s : sought)
      for (size_t i = 0; i < s.file.size(); ++i) {
        if (s.file[i] == s.other[i]) continue;
        if (i) add(two_[pair(s.file, i)], s);
        if (i + 1 < s.file.size()) add(two_[pair(s.file, i + 1)], s);
        add(one_[(unsigned char)s.file[i]], s);
      }
  }
  void in(const std::string& line, std::vector<Sought*>& near) {
    near.clear();
    ++line_;
    auto take = [&](const std::vector<Sought*>& all) {
      for (Sought* s : all) if (!s->found && s->line != line_) { s->line = line_; near.push_back(s); }
    };
    for (size_t i = 0; i < line.size(); ++i) {
      if (i) take(two_[pair(line, i)]);
      if (letter(line, i) && !(i && letter(line, i - 1)) && !letter(line, i + 1)) take(one_[(unsigned char)line[i]]);
    }
  }

 private:
  static size_t pair(const std::string& s, size_t i) { return (size_t)(unsigned char)s[i - 1] << 8 | (unsigned char)s[i]; }
  static bool letter(const std::string& s, size_t at) { return at < s.size() && std::isalpha((unsigned char)s[at]); }
  static void add(std::vector<Sought*>& to, Sought& s) { if (to.empty() || to.back() != &s) to.push_back(&s); }
  std::vector<std::vector<Sought*>> two_, one_;
  std::uint64_t line_ = 0;
};
}  // namespace

// What an archive holds has its own files, and two systems keep lists of what lies in a folder.
static bool saysNothing(const std::string& path) {
  return oneOf(endingOf(path), {"zip", "7z", "rar", "gz", "xz", "bz2", "zst", "tar", "tgz", "jar", "love", "apk", "whl", "nupkg", "pck", "pak"}) || oneOf(lastPart(path), {".DS_Store", "Thumbs.db"});
}

// Names of files in something that is no text, such as a scene or a finished program. Looks at every byte once, however many names there are.
class InBytes {
 public:
  explicit InBytes(std::vector<Sought>& sought) : ends_(1 << 16) {
    for (auto& s : sought) {
      add(s.file, &s);
      if (std::any_of(s.file.begin(), s.file.end(), [](unsigned char c) { return c > 127; })) continue;
      std::string wide;   // as Windows keeps text
      for (char c : s.file) { wide += c; wide += '\0'; }
      wide.pop_back();
      add(wide, &s);
    }
  }
  template <class F>
  void in(const std::string& bytes, F&& found) const {
    for (size_t i = 1; i < bytes.size(); ++i) {
      if (!ends_[pair(bytes, i)]) continue;
      for (auto& [name, s] : byEnd_.at(pair(bytes, i)))
        if (name.size() <= i + 1 && bytes.compare(i + 1 - name.size(), name.size(), name) == 0) found(*s);
    }
  }

 private:
  static size_t pair(const std::string& s, size_t i) { return (size_t)(unsigned char)s[i - 1] << 8 | (unsigned char)s[i]; }
  void add(const std::string& name, Sought* s) {
    if (name.size() < 2) return;
    ends_[pair(name, name.size() - 1)] = true;
    byEnd_[pair(name, name.size() - 1)].push_back({name, s});
  }
  std::vector<bool> ends_;
  std::unordered_map<size_t, std::vector<std::pair<std::string, Sought*>>> byEnd_;
};

// Words for looking what a folder holds. A program that does so may pick files by the start of their names.
static bool listsFolders(const std::string& folded) {
  static const char* const kWords[] = {"listdir", "scandir", "iterdir", "readdir", "opendir", "directoryitems", "getfiles", "enumeratefile", "filesystementries", "directory_iterator", "directoryiterator",
                                       "listfiles", "list_dir", "diraccess", "findfirstfile", "filelist", "file_list", "newdirectorystream", "walkdir", "walktree", "globsync"};
  if (std::any_of(std::begin(kWords), std::end(kWords), [&](const char* w) { return folded.find(w) != std::string::npos; })) return true;
  // "global" and the walk of a hero are something else.
  static const char* const kWhole[] = {"glob", "iglob", "rglob", "os.walk", "path.walk", "filepath.walk", "fs.walk", "files.walk", "import walk", "dir.entries", "dir.children", "dir.each", "dir[", "os.dir", "lfs.dir"};
  return std::any_of(std::begin(kWhole), std::end(kWhole), [&](const std::string& w) {
    for (size_t at = 0; (at = folded.find(w, at)) != std::string::npos; ++at) {
      const size_t end = at + w.size();
      if ((!at || !letterOrDigit(folded[at - 1])) && (w.back() == '[' || end == folded.size() || !letterOrDigit(folded[end]))) return true;
    }
    return false;
  });
}

// "neco" is the start of neco_1.wav. The program can only mean the file by it when something adds the rest. That is hard to see where the
// name stands in full, no text has the end of it, its ending alone or something else that could follow, and nothing looks into folders.
// Then the word is a word.
class Assembled {
 public:
  Assembled(std::vector<Sought*> sought, const Project& project) : sought_(std::move(sought)), project_(project) {
    for (Sought* s : sought_) {
      if (endingOf(s->file).empty()) s->parts = true;
      else byEnding_[endingOf(s->file)].push_back(s);
      wanted_.insert({s->other, s});
      const std::string file = foldCase(s->file);
      for (size_t i = 1; i < file.size(); ++i) ends_.insert({file.substr(i), s});
      for (auto& [rest, place] : s->rests) {
        rests_.insert({rest, {s, &place}});
        if (const size_t dot = rest.rfind('.'); dot != std::string::npos && dot) rests_.insert({rest.substr(0, dot), {s, &place}});
      }
    }
  }
  void in(const std::string& text, const std::string& path) {
    const std::string e = endingOf(path);
    if (oneOf(e, {"md", "markdown", "mdx", "mkd", "rst", "adoc"}) || lastPart(path).starts_with(".git")) return;
    const Comments comments = commentsOf(path);
    bool inBlock = false;
    for (size_t i = 0; i < text.size();) {
      const size_t to = std::min(text.find('\n', i), text.size());
      const std::string line = text.substr(i, to - i);
      i = to + 1;
      bool block = inBlock;
      const auto parts = commentParts(line, comments, inBlock, true);
      std::string folded = foldCase(line);
      if (folded.size() == line.size()) for (auto& p : parts) std::fill(folded.begin() + (long)p.first, folded.begin() + (long)std::min(p.second, folded.size()), ' ');
      if (listsFolders(folded)) for (Sought* s : sought_) s->parts = true;
      for (auto& [ending, all] : byEnding_) {
        for (size_t at = 0; (at = folded.find(ending, at)) != std::string::npos; at += ending.size()) {
          const size_t end = at + ending.size();
          if ((at && letterOrDigit(folded[at - 1])) || (end < folded.size() && letterOrDigit(folded[end]))) continue;
          size_t from = at;
          while (from && inName(folded[from - 1])) --from;
          const std::string name = folded.substr(from, end - from);
          const bool alone = at < from + 2 || folded[at - 1] != '.' || !inName(folded[at - 2]) || folded[at - 2] == '.' ||
                             (from && std::string_view("%$}{)]*?").find(folded[from - 1]) != std::string_view::npos);
          if (alone) for (Sought* s : all) s->parts = true;
          else for (auto [s, last] = ends_.equal_range(name); s != last; ++s) s->second->parts = true;
        }
      }
      const auto glued = gluedIn(line);
      for (auto& part : glued) rest(part);
      for (auto& part : glued)   // kind + "_1"
        for (Sought* s : sought_)
          if (couldFollow(part, *s)) s->parts = true;
      for (auto& n : namesIn(line, path, block, true)) {
        if (n.why && std::string_view(n.why).starts_with("only in ")) continue;
        rest(n.text);
        for (auto& piece : piecesOf(n.text, glued.count(n.text) > 0)) {
          if (piece.holes) rest(piece.longest);
          if (piece.holes)   // "{kind}_{n}", where the ending comes from somewhere else
            for (Sought* s : sought_) {
              const std::string file = foldCase(s->file), part = foldCase(piece.last);
              if (globMatch(part, file) || globMatch(part, file.substr(0, file.rfind('.')))) s->parts = true;
            }
          auto it = byEnding_.find(endingOf(piece.last));
          if (it == byEnding_.end()) continue;
          if (piece.holes || (piece.glued && !project_.knows(piece.last))) for (Sought* s : it->second) s->parts = true;
          else if (!n.why) for (auto [s, last] = wanted_.equal_range(piece.last); s != last; ++s) s->second->whole = true;
        }
      }
    }
  }

  // One letter in the middle of a word says nothing. A longer part may also begin or end there, when it goes up to the end of the name or starts behind the word.
  static bool couldFollow(const std::string& part, const Sought& s) {
    const std::string stem = s.file.substr(0, s.file.rfind('.')), folded = foldCase(stem), what = foldCase(part);
    if (what.empty() || folded.size() != stem.size()) return !what.empty();
    for (size_t at = s.word; (at = folded.find(what, at)) != std::string::npos; ++at) {
      const size_t end = at + what.size();
      const bool begins = at == s.word || wordEnds(stem[at - 1], stem[at]), ends = end == stem.size() || wordEnds(stem[end - 1], stem[end]);
      if ((begins && ends) || (what.size() > 2 && (at == s.word || end == stem.size()))) return true;
    }
    return false;
  }

  // "BigDoor" and somewhere else "left.png", for BigDoorleft.png
  void rest(const std::string& part) {
    for (auto [s, last] = rests_.equal_range(part); s != last; ++s)
      if (!s->second.first->between) s->second.first->between = *s->second.second;
  }

 private:
  static bool inName(char c) { return letterOrDigit(c) || c == '_' || c == '-' || c == '.' || (unsigned char)c > 127; }
  std::vector<Sought*> sought_;
  const Project& project_;
  std::map<std::string, std::vector<Sought*>> byEnding_;
  std::unordered_multimap<std::string, Sought*> wanted_, ends_;   // by the new name, and by every end of the name in small letters
  std::unordered_multimap<std::string, std::pair<Sought*, const Place*>> rests_;
};

NamedFiles namedInTexts(const std::string& root, const std::map<std::string, std::string>& files) {
  NamedFiles r;
  Project project;
  std::string text, bytes;
  std::vector<std::string> links;
  const auto texts = walk(root, project, r.failed, &links);
  for (auto& link : links) {
    std::error_code ec;
    const std::string to = lastPart(toUtf8(fs::read_symlink(forSystem(root + "/" + link), ec)));
    for (auto& [file, wanted] : files) if (to == lastPart(file)) r.places.try_emplace(file, Place{link, 0});
  }
  std::vector<Sought> sought;
  for (auto& [file, wanted] : files) sought.push_back({&file, lastPart(file), lastPart(wanted), r.places.count(file) > 0, 0, {}, 0, {}, {}, false, false});
  const InBytes inBytes(sought);
  Hints hints(sought);
  std::vector<Sought*> near;
  auto found = [&](Sought& s, const std::string& path, std::uint64_t line) {
    if (path == *s.path) return;
    s.found = true;
    r.places.try_emplace(*s.path, Place{path, line});
  };

  auto search = [&](const std::string& text, const std::string& path) {
    const std::string e = endingOf(path);
    const bool document = oneOf(e, {"md", "markdown", "mdx", "mkd", "rst", "adoc"}), tex = oneOf(e, {"tex", "ltx", "sty", "cls"});
    const Comments comments = commentsOf(path);
    bool inBlock = false;
    std::uint64_t number = 0;
    for (size_t i = 0; i < text.size();) {
      const size_t to = std::min(text.find('\n', i), text.size());
      const std::string line = text.substr(i, to - i);
      ++number;
      i = to + 1;
      bool block = inBlock;
      const auto parts = commentParts(line, comments, inBlock, true);
      hints.in(line, near);
      if (near.empty()) continue;
      // The whole name counts wherever it stands, with or without quotes.
      for (auto* s : near) {
        auto part = [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || (unsigned char)c > 127; };
        for (size_t at = 0; !s->found && (at = line.find(s->file, at)) != std::string::npos; at += s->file.size()) {
          size_t from = at, end = at + s->file.size();
          if ((from && part(line[from - 1])) || (end < line.size() && part(line[end]) && !(line[end] == '.' && (end + 1 == line.size() || blank(line[end + 1]))))) continue;
          if (std::any_of(parts.begin(), parts.end(), [&](auto& p) { return p.first <= at && at < p.second; })) continue;
          while (from && at - from < kLongest && (part(line[from - 1]) || line[from - 1] == '/' || line[from - 1] == '\\')) --from;
          if (document) {   // ".. image:: Hero.png", "image::Hero.png[]", "[x]: Hero.png" and src=Hero.png
            const std::string_view before = trimmed(std::string_view(line).substr(0, from));
            if (!before.ends_with("::") && !before.ends_with("]:") && !before.ends_with("=")) continue;
          }
          Piece whole{line.substr(from, end - from), s->file, false, false, ""};
          std::replace(whole.name.begin(), whole.name.end(), '\\', '/');
          while (whole.name.starts_with("./") || whole.name.starts_with("../")) whole.name.erase(0, whole.name.find('/') + 1);
          if (mayMean(whole, *s->path, s->file, s->other, project) == Means::Yes) { found(*s, path, number); break; }
        }
      }
      std::set<std::string> written;
      for (auto& n : namesIn(line, path, block, true))
        if (!n.why || !std::string_view(n.why).starts_with("only in ")) written.insert(n.text);
      if (tex) {
        for (size_t at = 0; (at = line.find_first_of("{,", at)) != std::string::npos; ++at)   // \includegraphics{Hero}, \bibliography{one,Hero}
          written.insert(std::string(trimmed(std::string_view(line).substr(at + 1, std::min(line.find_first_of(",}", at + 1) - at - 1, kLongest)))));
        for (size_t at = 0; (at = line.find("\\input ", at)) != std::string::npos; ++at) written.insert(line.substr(at + 7, std::min(line.find_first_of(" %\\", at + 7) - at - 7, kLongest)));
      }
      // s.match(/^Hero_\d+\.png$/), and the same in quotes
      for (size_t from = line.find('/'); from != std::string::npos && from < line.size();) {
        size_t end = from + 1;
        while (end < line.size() && line[end] != '/') end += line[end] == '\\' ? 2 : 1;
        if (end < line.size() && end - from > 2 && end - from <= kLongest) {
          const std::string between = line.substr(from + 1, end - from - 1);
          if (between.find_first_of("\\*+?[^$") != std::string::npos) written.insert(between);
        }
        from = end;
      }
      const auto glued = gluedIn(line);
      for (auto& w : written)
        for (auto& piece : piecesOf(w, glued.count(w) > 0))
          for (auto* s : near)
            if (!s->found && path != *s->path) {
              const Means means = mayMean(piece, *s->path, s->file, s->other, project);
              if (means == Means::Yes) found(*s, path, number);
              if (means == Means::Start) {
                if (!s->start) s->start = Place{path, number};
                if (!s->word || piece.last.size() < s->word) s->word = piece.last.size();
              }
              if (means == Means::Inside) s->rests.try_emplace(s->file.substr(piece.last.size()), Place{path, number});
            }
    }
  };

  for (auto& [path, size] : texts) {
    std::ifstream f(forSystem(root + "/" + path), std::ios::binary);
    if (!f) { r.failed.push_back(path); continue; }
    if (size > kLargest) {
      std::array<char, 4096> start{};
      f.read(start.data(), start.size());
      r.large += std::find(start.begin(), start.begin() + f.gcount(), '\0') == start.begin() + f.gcount();
      continue;
    }
    if (!textOf(f, text, bytes)) {
      if (!saysNothing(path)) inBytes.in(text, [&](Sought& s) { found(s, path, 0); });
      continue;
    }
    if (ours(text)) continue;
    search(text, path);
    if (text.find_first_of("%&\\") != std::string::npos)
      if (const std::string plain = plainLetters(text); plain != text) search(plain, path);
  }

  std::vector<Sought*> doubtful;
  for (auto& s : sought) if ((s.start || !s.rests.empty()) && !s.found) doubtful.push_back(&s);
  if (doubtful.empty()) return r;
  Assembled assembled(doubtful, project);
  const bool all = !r.large && r.failed.empty();   // what nobody read may put names together
  for (auto& [path, size] : texts) {
    if (!all) break;
    std::ifstream f(forSystem(root + "/" + path), std::ios::binary);
    if (!f) { r.failed.push_back(path); break; }
    if (!textOf(f, text, bytes) || ours(text)) continue;
    assembled.in(text, path);
    if (text.find_first_of("%&\\") != std::string::npos)
      if (const std::string plain = plainLetters(text); plain != text) assembled.in(plain, path);
  }
  for (Sought* s : doubtful) {
    if (s->start && (!all || !r.failed.empty() || s->parts || !s->whole)) found(*s, s->start->file, s->start->line);
    else if (s->between) found(*s, s->between->file, s->between->line);
  }
  return r;
}
