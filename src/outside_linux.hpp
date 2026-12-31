// Who answers a connect call on this machine.
#pragma once
#include <sys/socket.h>
#include <sys/stat.h>

#include <string>
#include <vector>

#include "outside.hpp"

std::vector<std::string> listeners(int pid, const sockaddr_storage& to, size_t length);
bool holds(int pid, const std::string& inode);
bool holdsFile(int pid, const struct stat& file);
bool startedUs(int pid);   // or started whoever did
// Threads of a process that hang in open, because nobody has the other end of a pipe yet. And how often they slept so far.
std::map<int, int> hanging(int pid);
int sleeps(int tid);
std::vector<int> allProcesses();
bool watched(int pid);
bool anyWatched();
