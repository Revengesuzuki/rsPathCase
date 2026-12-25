#include "outside.hpp"

#include <algorithm>
#include <cstring>

bool names(const std::string& text, const std::string& folder) {
  if (folder.size() < 2) return false;
  for (size_t i = text.find(folder); i != std::string::npos; i = text.find(folder, i + 1)) {
    size_t end = i + folder.size();
    if (end == text.size() || !std::strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.", text[end]) || !text[end]) return true;
  }
  return false;
}

void Outside::reached(int pid) {
  if (peers_.count(pid)) return;
  known(pid);
  std::string name = nameOf(pid);
  if (name.empty()) return;   // gone already
  peers_[pid] = {name, !before_[pid].empty() || startedWith(pid, disk_.root())};
  open_.insert(pid);
}

void Outside::check() {
  bool quick = round_++ % 5;   // a daemon with nothing to do is back in its own folder within a tenth of a second
  for (auto it = open_.begin(); it != open_.end();) {
    auto now = tiesOf(*it, disk_, quick);
    auto& before = before_[*it];
    bool worked = std::any_of(now.begin(), now.end(), [&](auto& tie) { return !before.count(tie); });
    if (worked) peers_[*it].worked = true;
    it = worked ? open_.erase(it) : std::next(it);
  }
}

std::set<std::string> Outside::gaps() const {
  std::set<std::string> out;
  for (auto& [pid, p] : peers_)
    if (p.worked)
      out.insert(p.name + " (process " + std::to_string(pid) + ") was already running and did part of the work, stop it and run again");
  return out;
}

std::set<std::string> Outside::hints() const {
  std::set<std::string> out;
  for (auto& [pid, p] : peers_)
    if (p.near && !p.worked)
      out.insert(p.name + " (process " + std::to_string(pid) + ") was already running in this project, and what it opened was not checked");
  return out;
}
