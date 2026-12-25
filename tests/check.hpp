#pragma once
#include <cstdio>
#include <string>

inline int gFailed = 0, gChecks = 0;

inline void check(bool ok, const char* what, int line) {
  ++gChecks;
  if (!ok) { ++gFailed; std::printf("line %d: %s\n", line, what); }
}
#define CHECK(x) check((x), #x, __LINE__)

inline int done() {
  std::printf("%d checks, %d failed\n", gChecks, gFailed);
  return gFailed ? 1 : 0;
}
