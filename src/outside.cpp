#include "outside.hpp"

#include <algorithm>
#include <cstring>

bool names(const std::string& text, const std::string& folder) {
  if (folder.size() < 2) return false;
  for (size_t i = text.find(folder); i != std::string::npos; i = text.find(folder, i + 1)) {
    size_t end = i + folder.size();
    // What may follow in a command line. Anything else belongs to the name of another folder, such as "game(2)". A NUL counts too.
    if (end == text.size() || std::strchr("/\\ \t\n:;,\"'`=)]}&|<>", text[end])) return true;
  }
  return false;
}

void Outside::known(int pid) {
  std::uint64_t born = bornAt(pid);
  if (auto it = before_.find(pid); it != before_.end() && it->second.born == born) return;
  before_[pid] = {born, tiesOf(pid, disk_, false)};
}

void Outside::reached(int pid) {
  std::uint64_t born = bornAt(pid);
  if (auto it = peers_.find(pid); it != peers_.end() && (it->second.worked || it->second.born == born)) return;
  known(pid);
  std::string name = nameOf(pid);
  if (name.empty()) return;   // gone already
  peers_[pid] = {name, born, !before_[pid].ties.empty() || startedWith(pid, disk_.root()) ||
                                 (disk_.hasOtherWay() && startedWith(pid, disk_.theOtherWay(disk_.root())))};
  open_.insert(pid);
}

void Outside::check() {
  bool quick = round_++ % 5;   // a daemon with nothing to do is back in its own folder within a tenth of a second
  for (auto it = open_.begin(); it != open_.end();) {
    auto now = tiesOf(*it, disk_, quick);
    auto& before = before_[*it].ties;
    auto& peer = peers_[*it];
    // It may have ended, and then its number goes to another process, maybe one of ours.
    bool gone = bornAt(*it) != peer.born;
    if (!gone) peer.worked = std::any_of(now.begin(), now.end(), [&](auto& tie) { return !before.count(tie); });
    it = gone || peer.worked ? open_.erase(it) : std::next(it);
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
