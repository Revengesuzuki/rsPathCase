# Notes

Measured on 25 December 2026 with the 0.1 core.

## Known bugs

Seven public projects at the commit before their owners fixed a letter-case bug, and at the fix.

| Project type | Plain run | `--keep-going` | At the fix |
|---|---|---|---|
| Python game | 1 | 8 | 0 |
| Python game | 1 | 1 | 0 |
| C++ SDL game | 1 | 4 | 0 |
| LÖVE library | 1 | 1 | 0 |
| LÖVE library | not run | 3 | 0 |
| LÖVE library | not run | 1 | 0 |
| LÖVE game | not run | 1 | 0 |

One library first came out as a note, not a mismatch: with `--keep-going` the program got the file and another module
then opened it under the right name. The rule changed because of it. An open we answered ourselves can no longer be
explained away, and the window for the real name went from 16 requests to 4. For one library we removed a version check
from our copy, which only opened a dialog. An eighth project could not run, because a repository it needs is gone.

## False alarms on Linux

29 runs in 25 healthy projects: 0 mismatches, 3 notes. 4,645,336 requests, 686,225 of them inside the projects.

- Tests: flask, jinja, click, express, lodash, rack, cobra, gin, pygame-ce
- Builds: zlib, zstd, redis, lua, fmt, googletest, raylib, ripgrep, sqlite, curl, jq (autoreconf only), nlohmann/json (configure only)
- Short commands: git, npm, rake, composer, webpack and undici (load only)

flask, rack, cobra and gin have a failing test in our environment, with and without the tool. curl hit the time limit.
Two more projects did not get far enough to count. After the rule change above we repeated 17 of these projects and
still saw no mismatch. The other 8 had no notes, so the stricter rule cannot change their result.

## GitHub machines

- ubuntu-24.04: all tests pass, watching works without extra rights, an ext4 folder that ignores case is refused.
- windows-2025: watching works. git, python, node, npm, a CMake configure with Ninja and gcc, and a Visual Studio build
  gave 0 mismatches. A deliberate wrong name was found.

## Slowdown on Linux

| Job | Without | With |
|---|---|---|
| flask tests | 1.6 s | 2.8 s |
| googletest build | 7.5 s | 9.8 s |

A program that does nothing but look for files is hit much harder: 200,000 checks of a missing file outside the
project took 7.7 s. Most of that is the switch between two processor cores. SECCOMP_RET_USER_NOTIF may be faster and is
worth a try after 0.1.

## Decisions

- Windows moves from 0.2 into 0.1. It uses the debugger interface with breakpoints on four ntdll calls, so there is no
  Detours and no other dependency.
- Microsoft's compiler, linker and MSBuild ask for paths rewritten in capitals or small letters. When even the way to the
  project folder was rewritten, the request becomes a note, because a wrong name in the project cannot cause that.
- A miss is a note when the same process finds the same name in another folder within its next 200 requests, or uses the
  real name within its next 4.
- `--keep-going` corrects the letters in the program's own memory for one call and puts them back afterwards.
- io_uring is switched off for the watched program, since its opens cannot be seen. Programs fall back to normal calls.
- A run that ends badly, asks for no project file, or has an unwatched part gives exit code 3, never 0.
- The action builds from source on every run. Ready-made binaries can come later.
- CI jobs are started by hand while the repository is private.

## Limits found so far

- Windows: a path that leaves the current folder and comes back in (`../assets/x.png` from inside `Assets`) loses the
  spelling of that folder before we see it. The file name is still checked.
- Windows: if the project folder is all small letters, a tool that rewrites paths in small letters cannot be told apart
  from a wrong name.
- Windows: file searches such as `FindFirstFile("Hero.png")` are not watched yet.
- 32-bit programs, containers and chroots are not checked. The run says so.
- Processes left in the background are stopped two seconds after the main program ends.
