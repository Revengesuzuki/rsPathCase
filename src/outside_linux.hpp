// Who answers a connect call on this machine.
#pragma once
#include <sys/socket.h>

#include <string>
#include <vector>

#include "outside.hpp"

std::vector<std::string> listeners(int pid, const sockaddr_storage& to, size_t length);
bool holds(int pid, const std::string& inode);
std::vector<int> allProcesses();
bool watched(int pid);
