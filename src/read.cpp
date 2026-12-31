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

// Marks which parts of the line are a comment. A mark inside quotes does not count.
static std::vector<std::pair<size_t, size_t>> commentParts(const std::string& line, const Comments& c, bool& inBlock) {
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
    if (at(i, open)) { inBlock = true; from = i; i += open.size() - 1; continue; }
    if (windows ? start && (foldCase(line.substr(i, 4)) == first || at(i, second)) : at(i, first) || at(i, second)) {
      // "a#b" and "http://x" are no comments, and neither is the "--x" of a decrement.
      if (start || blank(line[i - 1]) || oneOf(std::string(1, line[i - 1]), {";", "{", "}", ")", ","})) {
        parts.push_back({i, line.size()});
        return parts;
      }
    }
    if (line[i] == '"' || (line[i] == '\'' && (i == 0 || !std::isalnum((unsigned char)line[i - 1])))) quoted = line[i];
  }
  if (inBlock) parts.push_back({from, line.size()});
  return parts;
}

std::vector<Name> namesIn(const std::string& line, const std::string& file, bool& inBlock) {
  const auto parts = commentParts(line, commentsOf(file), inBlock);
  const std::string e = endingOf(file);
  const bool document = oneOf(e, {"md", "markdown", "mdx", "mkd", "rst", "adoc"});
  static const char* const kAnyCase[] = {"lower(", "upper(", "casefold(", "ignorecase", "stricmp", "strcasecmp", "nocase"};
  const std::string folded = foldCase(line);
  const bool anyCase = std::any_of(std::begin(kAnyCase), std::end(kAnyCase), [&](const char* x) { return folded.find(x) != std::string::npos; });
  auto why = [&](size_t i, bool link) -> const char* {
    auto next = std::partition_point(parts.begin(), parts.end(), [&](auto& p) { return p.second <= i; });
    if (next != parts.end() && next->first <= i) return "only in a comment";
    if (document && !link && !(i > 1 && line[i - 2] == '=')) return "only in the text of a document";   // src="Hero.png" is a link
    return anyCase ? "the line turns letters or compares without them" : nullptr;
  };
  const std::string_view code = trimmed(line);
  const bool include = !code.empty() && code[0] == '#' && trimmed(code.substr(1)).substr(0, 7) == "include";
  std::vector<Name> found;
  // s is a piece of the line. What follows it is an ending that we put there.
  auto add = [&](std::string_view s, size_t at, bool link = false) {
    s = trimmed(s);
    if (s.size() > 1 && s.size() <= kLongest) found.push_back({std::string(s), why(at, link), include, {{0, (size_t)(s.data() - line.data())}}});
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

  // "-r base.txt" in a list for pip
  if (oneOf(e, {"txt", "in"}))
    for (std::string_view option : {"-r ", "-c ", "--requirement ", "--constraint ", "--requirement=", "--constraint="})
      if (code.starts_with(option)) add(code.substr(option.size(), std::min(code.find(" #"), code.size()) - option.size()), 0);

  if (Bare kind = bareNames(file); kind != No) {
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
      add(field, i);
      // "image: Hero.png" and "- Hero.png"
      if (size_t colon = field.find(": "); colon != std::string_view::npos) add(field.substr(colon + 2), i);
      std::string_view item = trimmed(field);
      if (item.substr(0, 2) == "- ") add(item.substr(2), i);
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
  const std::string p = "/" + foldCase(path);
  return p.find("/test") != std::string::npos || p.find("/spec/") != std::string::npos || p.find("test/") != std::string::npos ||
         p.find("tests/") != std::string::npos || p.find(".test.") != std::string::npos || p.find("_test.") != std::string::npos || p.find(".spec.") != std::string::npos;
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

// Does this piece of a text, cut out as a name, mean the file at path? It could also be only the start of the name, or the name
// without its ending.
static bool mayMean(const std::string& piece, const std::string& path, const std::string& wanted, const Project& project) {
  const std::string file = lastPart(path), other = lastPart(wanted);
  const size_t hole = piece.find_first_of("{%$#");   // "Drop_{}.ogg"
  std::string start = piece.substr(0, hole);
  std::replace(start.begin(), start.end(), '\\', '/');
  start = lastPart(start);
  if (start.empty() || file.compare(0, start.size(), start) != 0 || other.compare(0, start.size(), start) == 0) return false;
  if (start == file) {
    // "sound/Hero.ogg" is another file when there is one.
    std::string name = piece;
    std::replace(name.begin(), name.end(), '\\', '/');
    while (name.starts_with("./") || name.starts_with("../")) name.erase(0, name.find('/') + 1);
    const bool same = name == path || path.ends_with("/" + name);
    return same || !project.has(name);
  }
  if (start == file.substr(0, file.rfind('.')) || start == file.substr(0, file.find('.', 1))) return true;
  auto inWord = [](char c) { return std::isalnum((unsigned char)c); };
  return start.size() > 2 && (hole != std::string::npos || !inWord(start.back()) || !inWord(file[start.size()]));
}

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
  for (auto& [path, size] : texts) {
    std::ifstream f(forSystem(root + "/" + path), std::ios::binary);
    if (!f) { r.failed.push_back(path); continue; }
    if (size > kLargest) {
      std::array<char, 4096> start{};
      f.read(start.data(), start.size());
      r.large += std::find(start.begin(), start.begin() + f.gcount(), '\0') == start.begin() + f.gcount();
      continue;
    }
    if (!textOf(f, text, bytes) || ours(text)) continue;
    // Most texts name none of them, and taking lines apart is slow.
    std::vector<std::pair<const std::string*, const std::string*>> here;
    for (auto& [file, wanted] : files) {
      const std::string name = lastPart(file), other = lastPart(wanted);
      const size_t differs = (size_t)(std::mismatch(name.begin(), name.end(), other.begin()).first - name.begin());
      if (path != file && !r.places.count(file) && text.find(name.substr(0, differs + 1)) != std::string::npos) here.push_back({&file, &wanted});
    }
    if (here.empty()) continue;
    const bool document = oneOf(endingOf(path), {"md", "markdown", "mdx", "mkd", "rst", "adoc"});
    const Comments comments = commentsOf(path);
    bool inBlock = false, open = false;
    std::uint64_t number = 0;
    for (size_t i = 0; i < text.size();) {
      const size_t to = std::min(text.find('\n', i), text.size());
      const std::string line = text.substr(i, to - i);
      ++number;
      // The whole name counts wherever it stands, with or without quotes.
      const auto parts = commentParts(line, comments, open);
      if (!document)
        for (auto& [file, wanted] : here) {
          const std::string name = lastPart(*file);
          auto part = [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || (unsigned char)c > 127; };
          for (size_t at = 0; !r.places.count(*file) && (at = line.find(name, at)) != std::string::npos; at += name.size()) {
            size_t from = at, end = at + name.size();
            if ((from && part(line[from - 1])) || (end < line.size() && part(line[end]) && !(line[end] == '.' && (end + 1 == line.size() || blank(line[end + 1]))))) continue;
            if (std::any_of(parts.begin(), parts.end(), [&](auto& p) { return p.first <= at && at < p.second; })) continue;
            while (from && at - from < kLongest && (part(line[from - 1]) || line[from - 1] == '/' || line[from - 1] == '\\')) --from;
            if (mayMean(line.substr(from, end - from), *file, *wanted, project)) r.places.try_emplace(*file, Place{path, number});
          }
        }
      for (auto& n : namesIn(line, path, inBlock)) {
        if (n.why && std::string_view(n.why).starts_with("only in ")) continue;
        for (auto& [file, wanted] : here)
          if (mayMean(n.text, *file, *wanted, project)) r.places.try_emplace(*file, Place{path, number});
      }
      i = to + 1;
    }
  }
  return r;
}
