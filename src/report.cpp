#include "report.hpp"

#include <algorithm>
#include <cstdio>

// Windows reports a crash as a large number that people only know in this form.
static std::string codeText(int code) {
  char hex[16];
  std::snprintf(hex, sizeof hex, "0x%08x", (unsigned)code);
  return code < 0 ? hex : std::to_string(code);
}

Report makeReport(const Options& o, const Disk& disk, const Recorder& rec, const WatchResult& run) {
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

// Control characters in a file name must not reach the terminal.
static std::string printable(const std::string& s) {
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

std::string asText(const Report& r) {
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
  s += "],\n  \"hints\": [";
  for (size_t i = 0; i < r.hints.size(); ++i) s += (i ? ", " : "") + quote(r.hints[i]);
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
  return s + "\n";
}
