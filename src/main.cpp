#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>
#include <utility>

#include "rename.hpp"
#include "report.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static int fail(const std::string& why, const std::string& more = "") {
  std::fprintf(stderr, "rspathcase: %s\n%s", printable(why).c_str(), more.c_str());
  return kCannotRun;
}

// Set for the watched program, unless the user chose something else.
static void setDefault(const char* name, const char* value) {
#ifdef _WIN32
  if (!GetEnvironmentVariableA(name, nullptr, 0) && GetLastError() == ERROR_ENVVAR_NOT_FOUND) SetEnvironmentVariableA(name, value);
#else
  setenv(name, value, 0);
#endif
}

// The folder as the program will name it, and a second way to it if there is one. A project can be reached through a link or a
// drive letter, and some programs work out where they really are.
static std::pair<std::filesystem::path, std::filesystem::path> projectFolder(const std::filesystem::path& asked) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path real = fs::canonical(asked, ec);
  if (ec || !fs::is_directory(real, ec)) return {};
#ifdef _WIN32
  fs::path typed = fs::absolute(asked, ec).lexically_normal();
  return ec ? std::pair{real, fs::path()} : std::pair{spelledOnDisk(typed), finalPath(typed)};
#else
  // Linux itself always answers with the real folder, but a shell keeps the way it came.
  const char* shell = std::getenv("PWD");
  fs::path here = shell && *shell == '/' && fs::equivalent(shell, ".", ec) ? fs::path(shell) : fs::current_path(ec);
  auto join = [](const fs::path& a, const fs::path& b) {
    fs::path p = (a / b).lexically_normal();
    return p.has_filename() ? p : p.parent_path();   // "/link/."
  };
  fs::path typed = join(here, asked);
  if (fs::equivalent(typed, real, ec) && typed != real) return {real, typed};
  // With --root /real/project in a shell that stands in /link/project the second way shows in the shell's path.
  for (fs::path cwd = fs::current_path(ec); cwd.has_relative_path(); cwd = cwd.parent_path(), here = here.parent_path()) {
    fs::path rest = real.lexically_relative(cwd);
    if (rest.empty() || *rest.begin() == "..") continue;
    typed = join(here, rest);
    return {real, fs::equivalent(typed, real, ec) && typed != real ? typed : fs::path()};
  }
  return {real, fs::path()};
#endif
}

static void show(const std::string& marks, const std::string& page) {
  // GitHub only reads commands at the start of a line.
  if (!marks.empty()) std::fputs(("\n" + marks).c_str(), stdout);
  std::fflush(stdout);
  if (const char* file = std::getenv("GITHUB_STEP_SUMMARY")) std::ofstream(toNative(file), std::ios::app | std::ios::binary) << page;
}

// Whoever forgets the file in "--json ./game --level 2" must not lose the game. So we replace nothing but a report of ours and a file
// with nothing in it. Other programs begin their settings with a version as well, so the second line has to be ours too.
static bool mayReplace(const std::filesystem::path& file) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(file, ec) || !std::filesystem::file_size(file, ec)) return true;
  std::string start(100, '\0');
  std::ifstream(file, std::ios::binary).read(start.data(), (std::streamsize)start.size());
  const size_t next = start.find(",\n", 2);
  if (!start.starts_with("{\n  \"version\": \"") || next == std::string::npos) return false;
  const std::string_view second = std::string_view(start).substr(next);
  return second.starts_with(",\n  \"exit_code\": ") || second.starts_with(",\n  \"mode\": \"read\",");
}

// A file name the way a shell takes it, for the command that we print.
static std::string inShell(const std::string& path) {
  if (path.empty()) return path;
  const std::string s = (path[0] == '-' ? "./" : "") + path;
#ifndef _WIN32
  if (s.find_first_of("\"'`$\\!*?[](){}<>|&;#~\t") != std::string::npos) {
    std::string out = "'";
    for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
  }
  return s.find(' ') != std::string::npos ? "\"" + s + "\"" : s;
#else
  return s.find_first_of(" &()^;,=") != std::string::npos ? "\"" + s + "\"" : s;
#endif
}

// The same for "--read --patch game.py". An empty file may be part of the project, so it stays as well.
static bool isPatch(const std::filesystem::path& file) {
  std::string start(kPatchStart.size(), '\0');
  return std::ifstream(file, std::ios::binary).read(start.data(), (std::streamsize)start.size()) && start == kPatchStart;
}

static int run(const std::vector<std::string>& args) {
  Options o = parseOptions(args);
  if (o.help) { std::fputs(kUsage, stdout); return 0; }
  if (o.version) { std::puts("rspathcase " RSPATHCASE_VERSION); return 0; }
  if (!o.error.empty()) return fail(o.error, std::string("\n") + kUsage + "\n");

  std::error_code ec;
  auto [root, otherWay] = projectFolder(toNative(o.root));
  if (root.empty()) return fail("not a folder: " + o.root);
  Disk disk(toUtf8(root), toUtf8(otherWay));
#ifndef _WIN32
  bool loose = false;
  if (!o.read && disk.ignoresCase(loose) && loose)
    return fail("the disk under " + disk.root() + " ignores letter case, so nothing can be judged there");
#endif

  // Everything that speaks against these two files comes before one of them is touched.
  const std::filesystem::path patch = toNative(o.patch);
  if (!o.patch.empty()) {
    const auto there = std::filesystem::symlink_status(patch, ec);
    if (std::filesystem::is_symlink(there)) return fail(o.patch + " is a link, so --patch leaves it alone");
    if (std::filesystem::is_directory(there)) return fail(o.patch + " is a folder");
    if (std::filesystem::is_regular_file(there) && !isPatch(patch)) return fail(o.patch + " is there already and is no patch of ours, so --patch leaves it alone");
  }
  auto placeOf = [](const std::string& file) {
    std::error_code no;
    std::string s = toUtf8(std::filesystem::absolute(toNative(file), no).lexically_normal());
#ifdef _WIN32
    s = foldCase(s);
#endif
    return s;
  };
  if (!o.json.empty()) {
    if (!o.patch.empty() && (placeOf(o.json) == placeOf(o.patch) || std::filesystem::equivalent(toNative(o.json), patch, ec))) return fail("--json and --patch need two different files");
    if (!mayReplace(toNative(o.json))) return fail(o.json + " is there already and is no report, so --json leaves it alone");
  }
  // For a run it is opened now, so a bad path is reported before a long time. --read would find the empty file and count it.
  std::ofstream json;
  auto openJson = [&] {
    if (!o.json.empty()) json.open(toNative(o.json), std::ios::binary);
    return o.json.empty() || json.is_open();
  };
  if (!o.read && !openJson()) return fail("cannot write " + o.json);

  // The command for git runs in the root, and that may be another folder than ours.
  std::string shown = o.patch;
  if (!shown.empty() && !std::filesystem::equivalent(root, ".", ec)) shown = toUtf8(std::filesystem::absolute(patch, ec).lexically_normal());
  shown = inShell(shown);
  auto writePatch = [&](const std::string& more, const std::string& changes) {
    std::ofstream out(patch, std::ios::binary);
    out << kPatchStart << " Read it, then run in the folder it was made for: git apply -p1 --whitespace=nowarn FILE\n" << more << "\n" << changes;
    out.close();
    return (bool)out;
  };

  if (o.read) {
    ReadResult read = readProject(disk.root(), o.ignore, !o.patch.empty());
    if (!openJson()) return fail("cannot write " + o.json);
    if (!o.patch.empty() && !writePatch("", read.patch)) return fail("cannot write " + o.patch);
    std::fputs(asText(read, o.strict, shown).c_str(), stderr);
    if (o.github) {
      std::string page = asSummary(read, o.strict, !o.patch.empty());
      // GitHub wants the way from the repository, and the root may be a folder in there.
      const char* top = std::getenv("GITHUB_WORKSPACE");
      std::filesystem::path way = top ? std::filesystem::relative(root, toNative(top), ec) : std::filesystem::path();
      if (std::string folder = toUtf8(way); !ec && !folder.empty() && folder != "." && folder.rfind("..", 0) != 0)
        for (auto& w : read.findings) for (auto& p : w.places) p.file = folder + "/" + p.file;
      show(asAnnotations(read, o.strict), page);
    }
    if (json.is_open()) {
      json << asJson(read, o.strict, !o.patch.empty());
      json.close();
      if (!json) return fail("cannot write " + o.json);
    }
    return codeOf(read, o.strict);
  }

  // MSBuild and the C# compiler give their work to a process that an earlier build left running. That one is not our child,
  // so nobody would watch it. With these two every build starts its own.
  setDefault("MSBUILDDISABLENODEREUSE", "1");
  setDefault("UseSharedCompilation", "false");

#ifdef __linux__
  // LeakSanitizer cannot work in a watched program, and ends it with an error.
  const char* leaks = std::getenv("LSAN_OPTIONS");
  if (!leaks || !std::strstr(leaks, "detect_leaks")) setenv("LSAN_OPTIONS", ("detect_leaks=0:" + std::string(leaks ? leaks : "")).c_str(), 1);
#endif

  Recorder recorder(disk, o.ignore, o.strict);
  WatchResult result = watch(o.watch, disk, recorder);
  if (!result.error.empty()) return fail(result.error);

  Report report = makeReport(o, disk, recorder, result);
  if (!o.patch.empty()) {
    report.patch = true;
    if (!writePatch("On Windows git does this only in the index of a repository: git apply --cached -p1 FILE\n", renamePatch(report, disk, recorder))) return fail("cannot write " + o.patch);
  }
  std::fflush(stdout);
  // The program may have left its last line open.
  std::fputs(("\n" + asText(report, shown)).c_str(), stderr);
  if (o.github) show(asAnnotations(report), asSummary(report));
  if (json.is_open()) {
    json << asJson(report);
    json.close();
    if (!json) return fail("cannot write " + o.json);
  }
  return report.code;
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, s.data(), n, nullptr, nullptr);
    args.push_back(s);
  }
  return run(args);
}
#else
int main(int argc, char** argv) { return run({argv + 1, argv + argc}); }
#endif
