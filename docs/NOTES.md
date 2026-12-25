# Notes

Measured on 25 December 2026. Each section says which version it used.

## Known bugs

Seven public projects at the commit before their owners fixed a letter-case bug, and at the fix. 0.1.0, 0.2.0 and 0.3.0
gave the same counts. "At the fix" was 0 with and without `--keep-going`.

| Project type | Plain run | `--keep-going` | At the fix |
|---|---|---|---|
| Python game | 1 | 8 | 0 |
| Python game | 1 | 1 | 0 |
| C++ SDL game | 1 | 4 | 0 |
| LÖVE library | 1 | 1 | 0 |
| LÖVE library | 1 | 3 | 0 |
| LÖVE library | 1 | 1 | 0 |
| LÖVE game | 1 | 1 | 0 |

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

## False alarms on Linux, 0.3, picked by a rule

The first lists were our own choice, so for this one a rule chose: the first three search results per language on GitHub,
by stars, for ten languages, with 3,000 to 9,000 stars, a push since June 2026 and the usual build file. Attack tools,
bots, link lists and courses were left out. The 30 names and commits were fixed before the first run and are in
`tests/healthy.sh`. Every project of a language gets the same command, for at most 60 seconds.

24 of the 30 ran: 0 mismatches, 10 notes, 2,554,963 requests, 718,977 of them inside the projects.

- 9 ended normally, 8 were still running at the time limit, 7 stopped with an error of their own.
- Four of those seven stopped early, at a missing library or test server: AppImageLauncher, deskhop, rtl_433 and vaul.
  They say little.
- Six could not be prepared: carrierwave, Ocelot, dlss-swapper, Flyoobe, transmittable-thread-local and mapstruct. Missing
  libraries, a Windows-only SDK, or a command that does not fit the project.

The 14 projects of the first list gave 0 mismatches with 0.3 as well, 303,625 requests inside them.

## False alarms on Windows, 0.3, picked by the same rule

GitHub's windows-2025 machine, three projects at a time. 24 of the 30 ran, 814,385 requests, 268,841 of them inside the
projects. 23 gave no mismatch. dlss-swapper gave 2, and none after the fix.

- 5 ended normally, 11 were still running at the time limit, 8 stopped with an error of their own.
- Six could not be prepared: pghero, carrierwave, Ocelot, Flyoobe, transmittable-thread-local and mapstruct.
- zlib and express from the first list were repeated and stayed quiet.

What caused them:

- dotnet asks for `NuGet.Config` when the file is `nuget.config`. On Linux NuGet tries nuget.config, NuGet.config and
  NuGet.Config, which we checked with strace, so these three are now a note. Any other spelling is still a mismatch.
- XamlCompiler.exe writes the name of its own intermediate .dll in small letters. It joined the list of Microsoft's build
  tools, and .dll, .winmd and .xbf joined the list of their files.

Python projects with a virtual environment show many notes there: something in the test run asks for `.venv/lib/...`
when the folder is `Lib`, and then for the real name. We did not find out what.

## False alarms on Windows, 0.2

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

Middle of five runs, Linux 6.18, two processor cores. The two halves come from different hours, and the machine was slower
in the second one, so compare only inside a half.

| Job | Without | 0.1.0 | 0.2.0 |
|---|--:|--:|--:|
| flask tests | 1.5 s | 2.6 s | 1.7 s |
| googletest build | 5.5 s | 7.5 s | 5.9 s |
| zlib build | 1.4 s | 3.3 s | 2.4 s |
| 200,000 checks of a missing file outside the project | 0.03 s | 4.5 s | 0.45 s |

| Job | Without | 0.2.0 `--keep-going` | 0.3.0 `--keep-going` | 0.3.0 |
|---|--:|--:|--:|--:|
| flask tests | 2.4 s | 3.8 s | 2.6 s | 2.3 s |
| googletest build | 7.6 s | 9.3 s | 7.8 s | 8.1 s |
| zlib build | 1.8 s | 3.4 s | 2.7 s | 2.7 s |
| 200,000 checks of a missing file outside the project | 0.04 s | 4.7 s | 0.52 s | 0.49 s |

0.1.0 stopped the program with ptrace. Since 0.2.0 the kernel hands over the calls (SECCOMP_RET_USER_NOTIF) and wakes us on
the same core. Without that last flag the new method is as slow as the old one (7.0 s against 7.3 s in a separate test),
so kernels before 6.6 should gain little. We have not tried one.

## Decisions

- Windows moves from 0.2 into 0.1. It uses the debugger interface with breakpoints on seven ntdll calls, so there is no
  Detours and no other dependency.
- Microsoft's compiler, linker and MSBuild ask for paths rewritten in capitals or small letters. When even the way to the
  project folder was rewritten, the request becomes a note, because a wrong name in the project cannot cause that.
- A miss is a note when the same process finds the same name in another folder within its next 200 requests, or uses the
  real name within its next 4.
- `--keep-going` corrects the letters in the program's own memory for one call and puts them back afterwards. While the call
  waits for our answer we ask ptrace for a stop, and it comes when the call returns. Only calls with a wrong name pay for it.
- A machine without notifications falls back to ptrace for every call.
- Every call is judged before it runs. Only then can we tell a new file from one that was there.
- A new name counts as a second file when the folder is spelled right and holds the same name in another case. It is always
  a mismatch, because both files stay. A rename that only changes the case of a name is fine.
- `--keep-going` does not touch second files or deletions. Handing over the old file would overwrite or delete it.
- Deleting a file under a wrong name is a mismatch: Windows deletes it, Linux leaves it there. A program that removes both
  spellings gets a note.
- On Windows a rename gives its new name to `NtSetInformationFile`, which also runs for every change of a file position. A
  breakpoint there would be slow, so a detour of 44 bytes looks at the kind of call and stops only for renames and links.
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
- Linux: a program that installs its own seccomp listener fails under the watch, since the kernel allows one.
- 32-bit programs, containers and chroots are not checked. The run says so.
- Processes left in the background are stopped two seconds after the main program ends.
