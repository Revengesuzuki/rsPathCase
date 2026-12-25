// Who sits at the other end of a local connection.
#pragma once
#include <functional>

#include "outside.hpp"

// Remembers how every listening process stands before the watched program starts.
void rememberListeners(Outside& outside);
// Finds connections from a watched process to one that is not, on this machine.
void findPeers(Outside& outside, const std::function<bool(int)>& watched);
