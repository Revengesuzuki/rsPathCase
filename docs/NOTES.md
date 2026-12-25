# Notes

Measured on 25 December 2026. "Known bugs" and "False alarms on Linux, 0.1" used the 0.1 core, the rest 0.2.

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

## False alarms on Linux, 0.1

29 runs in 25 healthy projects: 0 mismatches, 3 notes. 4,645,336 requests, 686,225 of them inside the projects.

- Tests: flask, jinja, click, express, lodash, rack, cobra, gin, pygame-ce
- Builds: zlib, zstd, redis, lua, fmt, googletest, raylib, ripgrep, sqlite, curl, jq (autoreconf only), nlohmann/json (configure only)
- Short commands: git, npm, rake, composer, webpack and undici (load only)

flask, rack, cobra and gin have a failing test in our environment, with and without the tool. curl hit the time limit.
Two more projects did not get far enough to count. After the rule change above we repeated 17 of these projects and
still saw no mismatch. The other 8 had no notes, so the stricter rule cannot change their result.

## False alarms on Linux, 0.2

19 runs, 0 mismatches, 7 notes, 2,551,718 requests, 619,348 of them inside the projects.

- The 14 projects of `tests/healthy.sh`. flask and cobra have failing tests in our environment, and raylib stops while
  configuring because X11 is missing. The other 11 ended normally.
- Five runs that write many files, to look for false "second file" reports: cloning redis, jq, curl and git; `npm ci` in
  commander.js; `pip install` of django and sphinx; building redis-cli; autoreconf and a build of jq.

## False alarms on Windows

GitHub's windows-2025 machine, the 14 projects of `tests/healthy.sh`, all in a folder with a small-letter name because that
is the hard case. 645,504 requests, 186,746 of them inside the projects.

| Project | Mismatches in the first round | After the fix | Notes |
|---|--:|--:|--:|
| flask, click, jinja, pygame-ce, ripgrep, cobra, rake, fmt with gcc | 0 | | 0 |
| zlib with Visual Studio | 9 | 0 | 129 |
| googletest, zstd, raylib with Visual Studio | not run | 0 | 106, 210, 57 |
| express | 1 | 0 | 1 |
| commander.js | 2 | 0 | 2 |

flask has a test that fails there with and without the tool. The other 13 ended normally.

What caused them:

- link.exe opens its `vc145.pdb` in small letters, and MSBuild checks for `zlibd.EXP`. Files that Microsoft's build tools
  make for themselves (.pdb, .exp, .obj and so on) are now notes when one of those tools asks. They do not exist on Linux.
- Node looks for `mocha.CMD` because Windows lists command endings in capitals. A name that differs only in the ending of
  .com, .exe, .bat or .cmd is now a note.
- Visual Studio leaves helper programs running, which made every such build "incomplete". Leftover programs that ask for
  nothing during the last two seconds no longer count.

## GitHub machines

- ubuntu-24.04: all tests pass, the fast method works without extra rights, an ext4 folder that ignores case is refused.
- windows-2025: all tests pass, `FindFirstFile` and `GetFileInformationByName` included.

## Slowdown on Linux

Middle of five runs, Linux 6.18, two processor cores.

| Job | Without | 0.1.0 | 0.2.0 | 0.2.0 with `--keep-going` |
|---|--:|--:|--:|--:|
| flask tests | 1.5 s | 2.6 s | 1.7 s | 2.4 s |
| googletest build | 5.5 s | 7.5 s | 5.9 s | 6.8 s |
| zlib build | 1.4 s | 3.3 s | 2.4 s | not measured |
| 200,000 checks of a missing file outside the project | 0.03 s | 4.5 s | 0.45 s | not measured |

0.1.0 stopped the program with ptrace. 0.2.0 lets the kernel hand over the calls (SECCOMP_RET_USER_NOTIF) and asks it to
wake us on the same core. Without that last flag the new method is as slow as the old one (7.0 s against 7.3 s in a
separate test), so kernels before 6.6 should gain little. We have not tried one.

## Decisions

- Windows moves from 0.2 into 0.1. It uses the debugger interface with breakpoints on seven ntdll calls, so there is no
  Detours and no other dependency.
- Microsoft's compiler, linker and MSBuild ask for paths rewritten in capitals or small letters. When even the way to the
  project folder was rewritten, the request becomes a note, because a wrong name in the project cannot cause that.
- A miss is a note when the same process finds the same name in another folder within its next 200 requests, or uses the
  real name within its next 4.
- `--keep-going` corrects the letters in the program's own memory for one call and puts them back afterwards. That needs a
  stop after the call, so it still uses ptrace. So does a machine where notifications are not available.
- Every call is judged before it runs. Only then can we tell a new file from one that was there.
- A new name counts as a second file when the folder is spelled right and holds the same name in another case. It is always
  a mismatch, because both files stay. A rename that only changes the case of a name is fine.
- `--keep-going` does not touch second files. Handing over the old file would overwrite it.
- On Windows a search that names one file counts as a check. Patterns are skipped, because Linux programs list the folder
  and compare names themselves, and we cannot know how.
- io_uring is switched off for the watched program, since its opens cannot be seen. Programs fall back to normal calls.
- A run that ends badly, asks for no project file, or has an unwatched part gives exit code 3, never 0.
- The action builds from source on every run. Ready-made binaries can come later.
- CI jobs are started by hand while the repository is private.

## Limits found so far

- Windows: a path that leaves the current folder and comes back in (`../assets/x.png` from inside `Assets`) loses the
  spelling of that folder before we see it. The file name is still checked.
- Windows: if the project folder is all small letters, a tool that rewrites paths in small letters cannot be told apart
  from a wrong name.
- Windows: the new name in a rename is not watched, because it is set through an open file.
- Linux: a program that installs its own seccomp listener fails under the watch, since the kernel allows one.
- Linux: deleting a file under the wrong name is not reported.
- 32-bit programs, containers and chroots are not checked. The run says so.
- Processes left in the background are stopped two seconds after the main program ends.
