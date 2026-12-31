#include "report.hpp"

#include <algorithm>
#include <cstdio>

// Windows reports a crash as a large number that people only know in this form.
static std::string codeText(int code) {
  char hex[16];
  std::snprintf(hex, sizeof hex, "0x%08x", (unsigned)code);
  return code < 0 ? hex : std::to_string(code);
}

Report makeReport(const Options& o, const Disk& disk, Recorder& rec, const WatchResult& run) {
  Report r;
  r.root = disk.root();
  r.findings = rec.findings();
  r.requests = rec.requests();
  r.inRoot = rec.inRoot();
  r.ignored = rec.ignored();
  r.timedOut = run.timedOut;
  r.timeLimit = o.watch.timeLimit;
  r.keepGoing = o.watch.keepGoing;

  if (run.signal && !run.timedOut)
    r.incomplete.push_back("the program was killed by signal " + std::to_string(run.signal));
  else if (run.exitCode && !run.timedOut)
    r.incomplete.push_back("the program ended with exit code " + codeText(run.exitCode));
  if (!r.inRoot) r.incomplete.push_back("the program asked for no file under " + r.root);
  r.incomplete.insert(r.incomplete.end(), run.gaps.begin(), run.gaps.end());
  r.hints.assign(run.hints.begin(), run.hints.end());

  bool bad = std::any_of(r.findings.begin(), r.findings.end(), [](const Finding& f) { return f.note.empty(); });
  r.code = bad ? kMismatch : r.incomplete.empty() ? kClean : kIncomplete;
  return r;
}

static std::string plural(std::uint64_t n, const std::string& one, const std::string& many) {
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string printable(const std::string& s) {
  static const char* hex = "0123456789abcdef";
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    unsigned char c = s[i], next = i + 1 < s.size() ? s[i + 1] : 0;
    if (c == 0xc2 && next >= 0x80 && next < 0xa0) c = s[++i];   // U+0080 to U+009F, which some terminals obey as well
    else if (c >= 0x20 && c != 0x7f) { out += (char)c; continue; }
    out += "\\x";
    out += hex[c >> 4];
    out += hex[c & 15];
  }
  return out;
}

static constexpr size_t kNotesShown = 5;

std::string endsNote(bool windows, std::uint64_t files) {
  return std::string("core.autocrlf or eol gives ") + (windows ? "Windows" : "Unix") + " line ends to " + plural(files, "file", "files") + " when git applies the patch";
}

static std::string renamed(const Report& r, const std::string& where) {
  if (!r.renamed) return "there is no new name for a file in " + where;
  return plural(r.renamed, "file gets its", "files get their") + " new name in " + where;
}

std::string asText(const Report& r, const std::string& patchFile) {
  std::string s;
  size_t bad = 0, notes = 0;
  bool missed = false;   // something the program did not get
  for (auto& f : r.findings) {
    f.note.empty() ? ++bad : ++notes;
    missed |= f.note.empty() && !f.second;
    if (notes > kNotesShown) continue;   // mismatches come first, so none is skipped
    s += f.note.empty() ? "mismatch  " : "note      ";
    s += "asked for  " + printable(f.asked) + "\n";
    s += "          on disk    " + printable(f.real) + "\n";
    s += "          " + f.call + " by " + printable(f.program) + ", " + plural(f.times, "time", "times") + "\n";
    if (!f.link.empty()) s += "          through a link, as " + printable(f.link) + "\n";
    if (!f.note.empty()) s += "          " + f.note + "\n";
    if (f.second) s += "          on Linux this makes a second file\n";
    if (r.patch && !f.stays.empty()) s += "          not in the patch, " + printable(f.stays) + "\n";
  }
  if (notes > kNotesShown)
    s += "          and " + plural(notes - kNotesShown, "more note", "more notes") + ", --json lists all\n";
  if (bad) s += "rspathcase: " + plural(bad, "mismatch", "mismatches");
  else s += "rspathcase: no mismatch in the files this run asked for";
  if (notes) s += ", " + plural(notes, "note", "notes");
  if (r.ignored) s += ", " + plural(r.ignored, "request", "requests") + " ignored";
  s += " (" + plural(r.inRoot, "request", "requests") + " under " + printable(r.root) + ")\n";
  if (r.timedOut) s += "rspathcase: stopped the program after " + plural(r.timeLimit, "second", "seconds") + "\n";
  for (auto& why : r.incomplete) s += "rspathcase: incomplete run, " + printable(why) + "\n";
  for (auto& hint : r.hints) s += "rspathcase: " + printable(hint) + "\n";
  if (r.patch) {
    s += "rspathcase: " + renamed(r, printable(patchFile)) + "\n";
    for (auto& note : r.gitNotes) s += "rspathcase: " + printable(note) + "\n";
#ifdef _WIN32
    if (r.renamed) s += "rspathcase: read it, then run in " + printable(r.root) + " and commit: git apply --cached -p1 " + printable(patchFile) + "\n";
#else
    if (r.renamed) s += "rspathcase: read it, then run in " + printable(r.root) + ": git apply -p1 --whitespace=nowarn " + printable(patchFile) + "\n";
#endif
  }
#ifndef _WIN32   // Windows opens the file anyway, nothing stays hidden
  if (missed && !r.keepGoing)
    s += "rspathcase: the program may have stopped asking after this, --keep-going shows more\n";
#endif
  return s;
}

// Copies valid UTF-8 and replaces anything else, so the output always parses.
static std::string quote(const std::string& s) {
  static const char* hex = "0123456789abcdef";
  std::string out = "\"";
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    if (c < 0x80) {
      if (c == '"' || c == '\\') { out += '\\'; out += (char)c; }
      else if (c < 0x20) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
      else out += (char)c;
      ++i;
      continue;
    }
    size_t n = c >= 0xc2 && c < 0xe0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
    bool ok = n && i + n <= s.size();
    for (size_t k = 1; ok && k < n; ++k) ok = ((unsigned char)s[i + k] & 0xc0) == 0x80;
    if (ok && n > 2) {   // overlong forms, surrogates, beyond U+10FFFF
      unsigned char d = s[i + 1];
      if ((c == 0xe0 && d < 0xa0) || (c == 0xed && d > 0x9f) || (c == 0xf0 && d < 0x90) || (c == 0xf4 && d > 0x8f))
        ok = false;
    }
    if (ok) { out.append(s, i, n); i += n; }
    else { out += "\\ufffd"; ++i; }
  }
  return out + "\"";
}

std::string asJson(const Report& r) {
  auto b = [](bool v) { return v ? "true" : "false"; };
  std::string s = "{\n  \"version\": " + quote(RSPATHCASE_VERSION) + ",\n  \"exit_code\": " + std::to_string(r.code) +
                  ",\n  \"root\": " + quote(r.root) + ",\n  \"requests\": " + std::to_string(r.requests) +
                  ",\n  \"requests_under_root\": " + std::to_string(r.inRoot) +
                  ",\n  \"requests_ignored\": " + std::to_string(r.ignored) +
                  ",\n  \"time_limit_reached\": " + b(r.timedOut) + ",\n  \"incomplete\": [";
  for (size_t i = 0; i < r.incomplete.size(); ++i) s += (i ? ", " : "") + quote(r.incomplete[i]);
  std::vector<std::string> hints = r.hints;
  hints.insert(hints.end(), r.gitNotes.begin(), r.gitNotes.end());
  s += "],\n  \"hints\": [";
  for (size_t i = 0; i < hints.size(); ++i) s += (i ? ", " : "") + quote(hints[i]);
  s += "],\n  \"findings\": [";
  for (size_t i = 0; i < r.findings.size(); ++i) {
    const Finding& f = r.findings[i];
    s += i ? ",\n    {" : "\n    {";
    s += "\"kind\": " + quote(f.note.empty() ? "mismatch" : "note") + ", \"asked\": " + quote(f.asked) +
         ", \"on_disk\": " + quote(f.real) + ", \"call\": " + quote(f.call) + ", \"program\": " + quote(f.program) +
         ", \"times\": " + std::to_string(f.times);
    if (!f.note.empty()) s += ", \"why\": " + quote(f.note);
    if (!f.link.empty()) s += ", \"link\": " + quote(f.link);
    if (f.second) s += ", \"second_file\": true";
    if (r.patch && f.note.empty()) s += std::string(", \"in_patch\": ") + b(f.renamed);
    if (r.patch && !f.stays.empty()) s += ", \"left_out\": " + quote(f.stays);
    s += "}";
  }
  s += r.findings.empty() ? "]\n}\n" : "\n  ]\n}\n";
  return s;
}

static std::string escaped(const std::string& s) {
  std::string out;
  for (char c : printable(s)) out += c == '%' ? std::string("%25") : std::string(1, c);
  return out;
}

std::string asAnnotations(const Report& r) {
  std::string s;
  size_t shown = 0, bad = 0;
  for (auto& f : r.findings) bad += f.note.empty();
  for (auto& f : r.findings) {
    if (!f.note.empty() || (bad > 10 && shown == 9)) break;   // GitHub shows ten per step, and the last one says how many are left
    ++shown;
    s += "::error title=Wrong letter case::" + escaped(f.program) + " asked for " + escaped(f.asked) +
         (f.link.empty() ? "" : " through the link " + escaped(f.link)) + ", on disk it is " + escaped(f.real) + "\n";
  }
  if (bad > shown) s += "::error title=Wrong letter case::" + std::to_string(bad - shown) + " more in the log\n";
  if (!bad)
    for (auto& why : r.incomplete) s += "::error title=Incomplete run::" + escaped(why) + "\n";
  return s;
}

// Code spans keep file names from turning into Markdown or HTML.
static std::string code(const std::string& s, bool inTable) {
  std::string out;
  size_t run = 0, longest = 0;
  for (char c : printable(s)) {
    if (c == '|' && inTable) out += '\\';
    run = c == '`' ? run + 1 : 0;
    longest = std::max(longest, run);
    out += c;
  }
  std::string ticks(longest + 1, '`');
  return ticks + " " + out + " " + ticks;
}

std::string asSummary(const Report& r) {
  std::string s = "### rsPathCase\n\n";
  size_t bad = 0;
  for (auto& f : r.findings) bad += f.note.empty();
  if (bad) {
    s += plural(bad, "file is", "files are") + " asked for with the wrong letter case.\n\n| Asked for | On disk | Program |\n|---|---|---|\n";
    size_t row = 0;
    for (auto& f : r.findings) {
      if (!f.note.empty() || row++ == 100) break;
      s += "| " + code(f.asked, true) + (f.link.empty() ? "" : " through the link " + code(f.link, true)) + " | " +
           code(f.real, true) + " | " + code(f.program, true) + " |\n";
    }
    if (bad > 100) s += "\n" + std::to_string(bad - 100) + " more in the log.\n";
  } else {
    s += "No mismatch in the files this run asked for (" + plural(r.inRoot, "request", "requests") + ").\n";
  }
  if (r.timedOut) s += "\nThe program was stopped after " + plural(r.timeLimit, "second", "seconds") + ".\n";
  for (auto& why : r.incomplete) s += "\nIncomplete run: " + code(why, false) + "\n";
  for (auto& hint : r.hints) s += "\nNot checked: " + code(hint, false) + "\n";
  if (r.patch) s += "\nPatch: " + renamed(r, "it") + ".\n";
  for (auto& note : r.gitNotes) s += "\nPatch: " + code(note, false) + "\n";
  return s + "\n";
}

static std::string at(const Place& p) { return p.file + ":" + std::to_string(p.line); }
static bool wrong(const Written& w, bool strict) { return strict || !w.note(); }
static size_t wrongIn(const ReadResult& r, bool strict) {
  return (size_t)std::count_if(r.findings.begin(), r.findings.end(), [&](auto& w) { return wrong(w, strict); });
}
// What a clean result cannot speak for.
static std::vector<std::string> notRead(const ReadResult& r) {
  std::vector<std::string> why;
  if (!r.files && r.failed.empty()) why.push_back("there is no text file under " + r.root);
  for (size_t i = 0; i < r.failed.size() && i < 10; ++i) why.push_back("could not read " + r.failed[i]);
  if (r.failed.size() > 10) why.push_back("could not read " + std::to_string(r.failed.size() - 10) + " more");
  return why;
}
static std::string tooLarge(const ReadResult& r) {
  return r.large ? "left out " + plural(r.large, "text file", "text files") + " over 8 MB" : "";
}

ExitCode codeOf(const ReadResult& r, bool strict) {
  return wrongIn(r, strict) ? kMismatch : r.files && r.failed.empty() ? kClean : kIncomplete;
}

// Places that a patch would have to correct and does not.
static size_t notInPatch(const Written& w) {
  return (size_t)std::count_if(w.places.begin(), w.places.end(), [](auto& p) { return !p.why && !p.patched; });
}
static std::string patched(const ReadResult& r, const std::string& where) {
  if (!r.patchedNames) return "there is nothing to correct in " + where;
  return "corrections of " + plural(r.patchedNames, "name", "names") + " in " + plural(r.patchedFiles, "file", "files") + " are in " + where;
}

std::string asText(const ReadResult& r, bool strict, const std::string& patchFile) {
  constexpr size_t kPlaces = 3;
  std::string s;
  const size_t bad = wrongIn(r, strict), notes = r.findings.size() - bad;
  size_t shown = 0;
  for (auto& w : r.findings) {
    const bool note = !wrong(w, strict);
    if (note && ++shown > kNotesShown) break;
    s += note ? "note      " : "mismatch  ";
    s += "written    " + printable(w.name) + "\n          on disk    " + printable(w.real);
    if (w.others) s += " and " + plural(w.others, "other place", "other places");
    s += "\n          in         ";
    for (size_t i = 0; i < w.places.size() && i < kPlaces; ++i) s += (i ? ", " : "") + printable(at(w.places[i]));
    if (w.places.size() > kPlaces) s += " and " + plural(w.places.size() - kPlaces, "more line", "more lines");
    s += "\n";
    if (note) s += std::string("          ") + w.places[0].why + "\n";
    if (size_t left = patchFile.empty() ? 0 : notInPatch(w)) {
      s += "          not in the patch";
      if (left < w.places.size()) s += " in " + plural(left, "line", "lines");
      auto refused = std::find_if(w.places.begin(), w.places.end(), [](auto& p) { return p.refused; });
      s += w.unclear ? ", because the files that fit are spelled in more than one way\n"
           : refused != w.places.end() ? std::string(", because of ") + refused->refused + "\n" : ", because the wrong letters could not be placed for sure\n";
    }
  }
  if (notes > kNotesShown) s += "          and " + plural(notes - kNotesShown, "more note", "more notes") + ", --json lists all\n";
  s += bad ? "rspathcase: " + plural(bad, "mismatch", "mismatches") : "rspathcase: no mismatch in the names we could read";
  if (notes) s += ", " + plural(notes, "note", "notes");
  if (r.ignored) s += ", " + plural(r.ignored, "name", "names") + " ignored";
  s += " (" + plural(r.names, "name", "names") + " of files in " + plural(r.files, "text file", "text files") + " under " + printable(r.root) + ")\n";
  for (auto& why : notRead(r)) s += "rspathcase: incomplete, " + printable(why) + "\n";
  if (r.large) s += "rspathcase: " + tooLarge(r) + "\n";
  if (!patchFile.empty()) {
    for (auto& note : r.gitNotes) s += "rspathcase: " + printable(note) + "\n";
    s += "rspathcase: " + patched(r, printable(patchFile)) + "\n";
    if (r.patchedNames) s += "rspathcase: read it, then run in " + printable(r.root) + ": git apply -p1 --whitespace=nowarn " + printable(patchFile) + "\n";
  }
  s += "rspathcase: nothing was run, so names that the program puts together were not seen\n";
  return s;
}

std::string asJson(const ReadResult& r, bool strict, bool patch) {
  auto list = [](const std::vector<std::string>& v) {
    std::string s = "[";
    for (size_t i = 0; i < v.size(); ++i) s += (i ? ", " : "") + quote(v[i]);
    return s + "]";
  };
  std::vector<std::string> hints = r.gitNotes;
  if (r.large) hints.insert(hints.begin(), tooLarge(r));
  std::string s = "{\n  \"version\": " + quote(RSPATHCASE_VERSION) + ",\n  \"mode\": \"read\",\n  \"exit_code\": " + std::to_string(codeOf(r, strict)) +
                  ",\n  \"root\": " + quote(r.root) + ",\n  \"text_files\": " + std::to_string(r.files) + ",\n  \"names\": " + std::to_string(r.names) +
                  ",\n  \"names_ignored\": " + std::to_string(r.ignored) + ",\n  \"incomplete\": " + list(notRead(r)) + ",\n  \"hints\": " +
                  list(hints) + ",\n  \"findings\": [";
  for (size_t i = 0; i < r.findings.size(); ++i) {
    const Written& w = r.findings[i];
    s += i ? ",\n    {" : "\n    {";
    s += "\"kind\": " + quote(wrong(w, strict) ? "mismatch" : "note") + ", \"written\": " + quote(w.name) + ", \"on_disk\": " + quote(w.real) +
         ", \"other_files\": " + std::to_string(w.others) + ", \"places\": [";
    for (size_t k = 0; k < w.places.size(); ++k)
      s += (k ? ", " : "") + ("{\"file\": " + quote(w.places[k].file)) + ", \"line\": " + std::to_string(w.places[k].line) +
           (w.places[k].why ? ", \"why\": " + quote(w.places[k].why) : "") + (patch ? w.places[k].patched ? ", \"in_patch\": true" : ", \"in_patch\": false" : "") + "}";
    s += "]}";
  }
  return s + (r.findings.empty() ? "]\n}\n" : "\n  ]\n}\n");
}

std::string asAnnotations(const ReadResult& r, bool strict) {
  // The place goes between commas and colons, which GitHub wants written differently there.
  auto value = [](const std::string& s) {
    std::string out;
    for (char c : escaped(s)) out += c == ',' ? "%2C" : c == ':' ? "%3A" : std::string(1, c);
    return out;
  };
  std::string s;
  const size_t bad = wrongIn(r, strict);
  size_t shown = 0;
  for (auto& w : r.findings) {
    if (!wrong(w, strict) || (bad > 10 && shown == 9)) break;
    ++shown;
    auto place = std::find_if(w.places.begin(), w.places.end(), [](auto& p) { return !p.why; });
    if (place == w.places.end()) place = w.places.begin();
    s += "::error file=" + value(place->file) + ",line=" + std::to_string(place->line) + ",title=Wrong letter case::" + escaped(w.name) +
         " is written here, on disk it is " + escaped(w.real) + "\n";
  }
  if (bad > shown) s += "::error title=Wrong letter case::" + std::to_string(bad - shown) + " more in the log\n";
  if (!bad)
    for (auto& why : notRead(r)) s += "::error title=Incomplete::" + escaped(why) + "\n";
  return s;
}

std::string asSummary(const ReadResult& r, bool strict, bool patch) {
  std::string s = "### rsPathCase, names in text files\n\n";
  const size_t bad = wrongIn(r, strict);
  if (bad) {
    s += plural(bad, "name is", "names are") + " written with the wrong letter case.\n\n| Written | On disk | Where |\n|---|---|---|\n";
    for (size_t i = 0; i < bad && i < 100; ++i) {
      const Written& w = r.findings[i];
      s += "| " + code(w.name, true) + " | " + code(w.real, true) + " | " + code(at(w.places[0]), true) +
           (w.places.size() > 1 ? " and " + std::to_string(w.places.size() - 1) + " more" : "") + " |\n";
    }
    if (bad > 100) s += "\n" + std::to_string(bad - 100) + " more in the log.\n";
  } else {
    s += "No mismatch in the names we could read (" + plural(r.names, "name", "names") + " in " + plural(r.files, "text file", "text files") + ").\n";
  }
  for (auto& why : notRead(r)) s += "\nIncomplete: " + code(why, false) + "\n";
  if (r.large) s += "\nNot checked: " + tooLarge(r) + ".\n";
  for (auto& note : r.gitNotes) s += "\nPatch: " + code(note, false) + "\n";
  if (patch) s += "\n" + std::string(r.patchedNames ? "The " : "Patch: ") + patched(r, "the patch") + ".\n";
  return s + "\n";
}
