#include "options.hpp"

#include <charconv>

const char* const kUsage =
    "usage: rspathcase [options] -- command [args...]\n"
    "       rspathcase --read [options]\n"
    "\n"
    "Runs the command and reports files it asks for under a name that differs\n"
    "from the one on disk only in letter case. With --read it runs nothing and\n"
    "looks for such names in the text files of the project.\n"
    "\n"
    "  --read             read the files under the root instead of running a command\n"
    "  --root DIR         only look at files under DIR (default: current folder)\n"
    "  --keep-going       hand the program the real file and carry on, so one run\n"
    "                     shows more than the first mismatch (Linux only)\n"
    "  --time-limit SEC   stop the program after SEC seconds\n"
    "  --ignore PATTERN   skip requested paths that match, written as in the\n"
    "                     report, * and ? allowed; with --read also text files\n"
    "  --patch FILE       write a patch for git apply, replaces only an older one and\n"
    "                     changes no other file. After a run it gives files the name\n"
    "                     that the program asked for, with --read it corrects texts\n"
    "  --strict           count notes as mismatches\n"
    "  --json FILE        also write the report as JSON, replaces only an older one\n"
    "  --github           mark mismatches in a GitHub Actions run and its summary\n"
    "  --version, --help\n"
    "\n"
    "exit code: 0 no mismatch seen, 1 mismatch, 2 could not run or watch,\n"
    "           3 no mismatch seen but the run was not complete\n";

Options parseOptions(const std::vector<std::string>& args) {
  Options o;
  size_t i = 0;
  for (; i < args.size(); ++i) {
    std::string a = args[i];
    if (a == "--") { ++i; break; }
    if (a.empty() || a[0] != '-') break;
    if (a == "--help" || a == "-h") { o.help = true; return o; }
    if (a == "--version") { o.version = true; return o; }
    if (a == "--keep-going") { o.watch.keepGoing = true; continue; }
    if (a == "--github") { o.github = true; continue; }
    if (a == "--read") { o.read = true; continue; }
    if (a == "--strict") { o.strict = true; continue; }

    std::string value;
    bool joined = false;
    if (size_t eq = a.find('='); eq != std::string::npos) {
      value = a.substr(eq + 1);
      a.resize(eq);
      joined = true;
    }
    if (a != "--root" && a != "--json" && a != "--patch" && a != "--ignore" && a != "--time-limit") {
      o.error = "unknown option " + args[i];
      return o;
    }
    if (!joined) {   // --json=-- still means a file of that name
      if (i + 1 >= args.size() || args[i + 1] == "--") { o.error = a + " needs a value"; return o; }
      value = args[++i];
    }
    if (value.empty()) { o.error = a + " needs a value"; return o; }
    if (a == "--root") o.root = value;
    else if (a == "--json") o.json = value;
    else if (a == "--patch") o.patch = value;
    else if (a == "--ignore") {
#ifdef _WIN32
      for (char& c : value) if (c == '\\') c = '/';   // the report has slashes, people type both
#endif
      while (value.rfind("./", 0) == 0) value.erase(0, 2);   // the report has no "./" either
      o.ignore.push_back(value);
    }
    else {
      int n = 0;
      auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
      if (ec != std::errc() || end != value.data() + value.size() || n <= 0) {
        o.error = "--time-limit needs a whole number of seconds";
        return o;
      }
      o.watch.timeLimit = n;
    }
  }
  o.watch.command.assign(args.begin() + i, args.end());
  if (o.read) {
    if (!o.watch.command.empty()) o.error = "--read runs no command";
    else if (o.watch.keepGoing || o.watch.timeLimit) o.error = "--keep-going and --time-limit need a command, --read runs none";
  } else if (o.watch.command.empty()) o.error = "no command given";
  return o;
}
