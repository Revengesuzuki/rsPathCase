// Asks the system for the paths given on the command line, in order.
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static bool can(const std::string& p, const char* mode) {
  FILE* f = std::fopen(p.c_str(), mode);
  if (f) std::fclose(f);
  return f;
}

static void act(const std::string& verb, const std::string& arg) {
  bool ok = true;
  if (verb == "open") ok = can(arg, "rb");
  else if (verb == "make") ok = can(arg, "wb");
  else if (verb == "mkdir") { std::error_code ec; ok = std::filesystem::create_directory(arg, ec); }
  else if (verb == "remove") { std::error_code ec; ok = std::filesystem::remove(arg, ec); }
  else if (verb == "rename") {   // old:new
    size_t c = arg.find(':');
    std::filesystem::path from = arg.substr(0, c), to = arg.substr(c + 1);
#ifdef _WIN32
    ok = MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
    ok = !std::rename(from.c_str(), to.c_str());
#endif
  } else if (verb == "stat") { std::error_code ec; ok = std::filesystem::exists(arg, ec); }
  else if (verb == "cd") { std::error_code ec; std::filesystem::current_path(arg, ec); ok = !ec; }
  else if (verb == "thread") std::thread([&] { act("open", arg); }).join();
  else if (verb == "env") { const char* v = std::getenv(arg.c_str()); std::printf("%s=%s\n", arg.c_str(), v ? v : ""); }
  else if (verb == "exit") { std::fflush(stdout); std::exit(std::atoi(arg.c_str())); }
  else if (verb == "sleep") std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(arg.c_str())));
#ifdef _WIN32
  else if (verb == "load") ok = LoadLibraryW(std::filesystem::absolute(arg).make_preferred().c_str());
  else if (verb == "folded") {   // folder:rest, the folder from the root on in small letters
    size_t c = arg.find(':');
    std::string folder = std::filesystem::absolute(arg.substr(0, c)).string();
    for (char& x : folder) x = (char)std::tolower((unsigned char)x);
    ok = can(folder + "\\" + arg.substr(c + 1), "rb");
  } else if (verb == "find") {
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(arg.c_str(), &d);
    ok = h != INVALID_HANDLE_VALUE;
    if (ok) FindClose(h);
  } else if (verb == "byname") {   // the quick check newer Python and Node versions use
    auto ask = (BOOL(WINAPI*)(PCWSTR, int, PVOID, ULONG))(void*)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "GetFileInformationByName");
    char info[256];
    if (!ask) { std::puts("byname unknown"); return; }
    ok = ask(std::filesystem::path(arg).c_str(), 3, info, sizeof info);
  }
#else
  else if (verb == "literal") ok = can("Assets/Hero.png", "rb");   // the string is in read-only memory
  else if (verb == "fork") {
    std::fflush(stdout);
    pid_t p = fork();
    if (!p) { act("open", arg); std::fflush(stdout); _exit(0); }
    waitpid(p, nullptr, 0);
  } else if (verb == "daemon") {
    if (!fork()) {
      std::fclose(stdout);
      std::fclose(stderr);
      for (int i = 0; i < 600; ++i) { if (arg == "busy") can("x", "rb"); usleep(100000); }
      _exit(0);
    }
  } else if (verb == "at") {   // folder:file, relative to a folder handle
    size_t c = arg.find(':');
    int d = open(arg.substr(0, c).c_str(), O_RDONLY | O_DIRECTORY);
    ok = openat(d, arg.substr(c + 1).c_str(), O_RDONLY) >= 0;
  } else if (verb == "mode") {
    ok = !chmod(arg.c_str(), 0644);
  } else if (verb == "same") {   // the program's own string must look the same after the call
    std::string p = arg;
    ok = can(p, "rb") && p == arg;
  } else if (verb == "storm") {
    std::vector<std::thread> all;
    std::atomic<int> bad = 0;
    for (int t = 0; t < 8; ++t)
      all.emplace_back([&] {
        for (int i = 0; i < 200; ++i) {
          std::string p = arg;
          if (!can(p, "rb") || p != arg) ++bad;
        }
      });
    for (auto& t : all) t.join();
    ok = !bad;
  } else if (verb == "null") {
    ok = syscall(SYS_openat, AT_FDCWD, nullptr, O_RDONLY) >= 0;
  } else if (verb == "long") {
    ok = can(std::string(5000, 'a'), "rb");
  } else if (verb == "uring") {
    ok = syscall(SYS_io_uring_setup, 1, nullptr) >= 0;
  } else if (verb == "crash") raise(SIGSEGV);
#endif
  else { std::fprintf(stderr, "asker: what is %s?\n", verb.c_str()); std::exit(99); }
  std::printf("%s %s %s\n", verb.c_str(), arg.c_str(), ok ? "yes" : "no");
}

int main(int argc, char** argv) {
  for (int i = 1; i + 1 < argc; i += 2) act(argv[i], argv[i + 1]);
}
