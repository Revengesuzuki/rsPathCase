#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "report.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static int fail(const std::string& why) {
  std::fprintf(stderr, "rspathcase: %s\n", why.c_str());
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

static int run(const std::vector<std::string>& args) {
  Options o = parseOptions(args);
  if (o.help) { std::fputs(kUsage, stdout); return 0; }
  if (o.version) { std::puts("rspathcase " RSPATHCASE_VERSION); return 0; }
  if (!o.error.empty()) return fail(o.error + "\n\n" + kUsage);

  std::error_code ec;
  auto root = std::filesystem::canonical(toNative(o.root), ec);
  if (ec || !std::filesystem::is_directory(root, ec)) return fail("not a folder: " + o.root);
#ifdef _WIN32
  root = spelledOnDisk(root);
#endif
  Disk disk(toUtf8(root));
#ifndef _WIN32
  bool loose = false;
  if (disk.ignoresCase(loose) && loose)
    return fail("the disk under " + disk.root() + " ignores letter case, so nothing can be judged there");
#endif

  // Open it now, so a bad path is reported before a long run.
  std::ofstream json;
  if (!o.json.empty()) {
    json.open(toNative(o.json), std::ios::binary);
    if (!json) return fail("cannot write " + o.json);
  }

  // MSBuild and the C# compiler give their work to a process that an earlier build left running. That one is not our child,
  // so nobody would watch it. With these two every build starts its own.
  setDefault("MSBUILDDISABLENODEREUSE", "1");
  setDefault("UseSharedCompilation", "false");

  Recorder recorder(disk, o.ignore, o.strict);
  WatchResult result = watch(o.watch, disk, recorder);
  if (!result.error.empty()) return fail(result.error);

  Report report = makeReport(o, disk, recorder, result);
  std::fflush(stdout);
  std::fputs(asText(report).c_str(), stderr);
  if (o.github) {
    // The program may have left its last line open, and GitHub only reads commands at the start of one.
    std::string marks = asAnnotations(report);
    if (!marks.empty()) std::fputs(("\n" + marks).c_str(), stdout);
    std::fflush(stdout);
    if (const char* page = std::getenv("GITHUB_STEP_SUMMARY"))
      std::ofstream(toNative(page), std::ios::app | std::ios::binary) << asSummary(report);
  }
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
