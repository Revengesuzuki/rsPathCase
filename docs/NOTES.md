# Notes

Measured from 25 to 31 December 2026. Each section says which version it used.

## Known bugs

Seven public projects at the commit before their owners fixed a letter-case bug, and at the fix. Every
version from 0.1.0 to 0.3.21 gave the same counts on Linux, since 0.3.9 also with the slower method for old kernels. For 0.3.3 we took the program from its release files. "At the fix" was 0
with and without `--keep-going`.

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

Four of them have a test that fails in our environment, with and without the tool. curl hit the time limit.
Two more projects did not get far enough to count. After the rule change above we repeated 17 of these projects and
still saw no mismatch. The other 8 had no notes, so the stricter rule cannot change their result.

## False alarms on Linux, 0.2

19 runs, 0 mismatches, 7 notes, 2,551,718 requests, 619,348 of them inside the projects.

- The 14 projects of `tests/healthy.sh`. Two have tests that fail in our environment, and raylib stops while
  configuring because X11 is missing. The other 11 ended normally.
- Five runs that write many files, to look for false "second file" reports: cloning redis, jq, curl and git; `npm ci` in
  commander.js; `pip install` of django and sphinx; building redis-cli; autoreconf and a build of jq.

## False alarms on Linux, 0.3, picked by a rule

The first lists were our own choice, so for this one a rule chose: the first three search results per language on
GitHub, by stars, for ten languages, with 3,000 to 9,000 stars, a push since June 2026 and the usual build file. Attack
tools, bots, link lists and courses were left out. The 30 names and commits were fixed before the first run and are in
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

GitHub's windows-2025 machine, the 14 projects of `tests/healthy.sh`, all in a folder with a small-letter name because
that is the hard case. 645,504 requests, 186,746 of them inside the projects.

| Project | Mismatches in the first round | After the fix | Notes |
|---|--:|--:|--:|
| flask, click, jinja, pygame-ce, ripgrep, cobra, rake, fmt with gcc | 0 | | 0 |
| zlib with Visual Studio | 9 | 0 | 129 |
| googletest, zstd, raylib with Visual Studio | not run | 0 | 106, 210, 57 |
| express | 1 | 0 | 1 |
| commander.js | 2 | 0 | 2 |

One has a test that fails there with and without the tool. The other 13 ended normally.

What caused them:

- link.exe opens its `vc145.pdb` in small letters, and MSBuild checks for `zlibd.EXP`. Files that Microsoft's build tools
  make for themselves (.pdb, .exp, .obj and so on) are now notes when one of those tools asks. They do not exist on Linux.
- Node looks for `mocha.CMD` because Windows lists command endings in capitals. A name that differs only in the ending of
  .com, .exe, .bat or .cmd is now a note.
- Visual Studio leaves helper programs running, which made every such build "incomplete". Leftover programs that ask for
  nothing during the last two seconds no longer count.

## The `.venv/lib` notes

`inspect.getmodule` in Python turns the path of every loaded module into small letters (`os.path.normcase`), opens it to
learn its real name, and opens that name next. The second open came right after the first, so it was only a note. The
projects that showed the notes all ran pytest.

It could become a false alarm. `pkg_resources` from setuptools 75.8.0 puts the way to `site-packages` into small letters
too, then adds the real names of the packages and reads them. Loading it in a virtual environment gave 20 mismatches
with 0.3.0 when the project folder had a small-letter name, and 1 when it had a capital. We ran this with Python 3.12.10
under Wine. 0.3.1 gives notes in both cases. The rule is under "Decisions".

## False alarms, 0.3.1, the next projects by the same rule

The next three projects per language after the 0.3 list, with two conditions added before anything ran: at least a year
old and not archived. List and commits are in `tests/healthy.sh`.

| | Projects that ran | Requests | Inside the projects | False alarms | After the fix |
|---|--:|--:|--:|--:|--:|
| Linux, 30 projects | 20 | 4,191,225 | 2,145,218 | 1 | 0 |
| Linux, 8 added | 8 | 2,503,221 | 1,291,905 | 0 | |
| Windows, 30 projects | 18 | 793,382 | 424,765 | 0 | |
| Windows, 8 added | 4 | 194,613 | 71,800 | 0 | |

- Linux: 6 ended normally, 7 were still running at the time limit, 7 stopped with an error of their own. Three of those
  seven are builds that stopped at a missing library or header.
- The one false alarm was webpack. It resolves hundreds of modules at once, and the hit for `Frame.vue` came 516 requests
  after the miss for `Frame`, next to a folder `frame`. Our window was 200. After the fix it is a note.
- Windows: 17 of the 22 were still running at the time limit, 5 stopped with an error of their own. The list of 30 ran there
  before the webpack fix, which can only turn a mismatch into a note.
- Almost no Ruby, .NET or Java project got ready, so eight more were added. They were chosen by whether their setup works
  on Linux.
- There were nine at first. In the ninth the tool was right: a resource list names a picture with a capital letter that the
  file does not have. We took it off the list and do not name it here.
- Ruby is still missing on Windows. None of the six projects got ready there, so rake and whenever from the earlier lists are
  all we have. One of the two .NET projects made only 62 requests inside its folder.

## .NET builds that nobody watched

The low count above had a reason. MSBuild leaves its processes running for the next build, and so does the C# compiler. The
setup had left some, `dotnet build` gave them the work, and they are not our children. The run still ended with code 0.

| .NET project | 0.3.1 | 0.3.2 |
|---|--:|--:|
| Windows, first | 60 requests inside | 20,507 |
| Windows, second | 32 | 4,367 |
| Linux, second | 3,816 | 6,382 |

0.3.2 sets `MSBUILDDISABLENODEREUSE=1` and `UseSharedCompilation=false` for the watched program, unless they are set
already. That build on Linux took 26 seconds instead of 20. .NET numbers from before 0.3.2 may be too low for the same reason.

## Work given to a running daemon, 0.3.3

Gradle leaves a daemon running and gives it the next build. We asked for `Hero.txt` in a build script when the file is
`hero.txt`. Without a daemon 0.3.2 reported it. With one it said "no mismatch" and ended with code 0.

We cannot follow a process that is not our child, but we can see where it goes. The Gradle daemon waits in its own folder,
moves to the project for the build and goes back. Our small build kept it there for 80 to 100 milliseconds.

- When the watched program connects to a local server that the run did not start, we look at that process every 10
  milliseconds: its current folder, and every 50 milliseconds also its open files, the folders it watches and its
  child processes. If anything of that is new and lies in the project, the run is incomplete and ends with code 3.
- A server that sat in the project before the run gives no such sign. The report names it in one line, and the exit code
  stays as it is. A mypy daemon is an example.
- On Windows we read the table of TCP connections every 20 milliseconds and look only at the current folder.

| Case | Result |
|---|---|
| Gradle 8.14.9 on Linux, 40 runs | code 3 in all 40 |
| the same with six busy loops on two processor cores, 15 runs | code 3 in all 15 |
| Gradle on GitHub's Linux and Windows machines, 6 runs each | code 3 every time |
| mypy daemon started in the project | code 0 and the line |
| `tmux ls` with a server started elsewhere | code 0, no line |
| Xvfb started in the project | code 0, no line |

What stays hidden: a daemon that sits elsewhere and opens a project file for less than 50 milliseconds without moving
there, and one that belongs to another user. Wine does not say who owns a TCP connection, so the tests for that part fail
there.

## Daemons behind a named pipe on Windows, 0.3.4

0.3.3 did not see these. Windows can say which process made a pipe (`GetNamedPipeServerProcessId`), and that needs no
administrator and no driver. The danger is in the moment of asking: questions about a pipe can hang while someone waits for
data on the same handle. The makers of psutil and Cygwin ran into this with similar calls.

So we ask when the call that opened the pipe returns. A debug register of that one thread stops it there. All threads of the
program stand still at that moment, and none of them has the handle yet, so nobody can be waiting on it. After that the rules
are the same as for TCP.

- The tests have a daemon behind a pipe, with a client that waits in `ReadFile`. They pass on GitHub's Windows machine and
  under Wine.
- A real mypy daemon on GitHub's machine gets its line in the report.
- We do not see a pipe on another computer, and none that a thread opens while the program itself uses its first debug
  register.

A lookup costs 0.02 to 0.04 milliseconds per connection on Linux. 5,000 connections to one server took 0.20 seconds
instead of 0.08.

## The .NET projects again, 0.3.3

The limit of 60 seconds stayed, so the new numbers fit into the old tables. Requests inside the project:

| .NET project | System | Before 0.3.2 | 0.3.3 |
|---|---|--:|--:|
| dlss-swapper | Windows | 4,067 | 2,161 |
| CAP | Windows | 1,507 | 4,851 |
| sourcegit | Windows | 62 | 3,741 |
| CAP | Linux | 15,138 | 29,281 |
| sourcegit | Linux | 985 | 5,831 |

For Linux we built 0.3.1 again and ran both versions in the same hour, after a setup that left MSBuild running. On
Windows all three still hit the limit, so the numbers say how far a build got. dlss-swapper had dropped to 2,633 in a
second run of 0.3 already. With 480 seconds it came to its end after 317, with 13,815 requests.

There was no mismatch in any of these runs. NSwag, HandyControl, reactive, Ocelot and Flyoobe did not get ready on Linux
this time, and earlier not on Windows either.

sourcegit ends with code 3 on Linux. A package in its build starts a helper that goes on working for more than two seconds.

## All Linux lists again, 0.3.3

69 of the 85 projects in `tests/healthy.sh` got ready: 0 mismatches, 36 notes, 11,484,915 requests, 4,672,599 of them inside
the projects. 19 hit the time limit. None was called incomplete because of a daemon, and none got the new line. That
run came before the last change: an open folder no longer counts as a sign of work, which can only make the tool quieter.
flask and click did not get ready, because pip could not replace a file on our machine. Of the 38 projects picked for 0.3.1, 30 ran this time, with 3,476,995 requests inside them. The README has this
number now, because the old one counted the .NET builds too low.

## Other build systems, 0.3.3: what we will measure

Written on 26 December 2026, before anything in this list ran. The lists so far have ten languages and mostly CMake, npm,
cargo, go, pytest, Bundler, dotnet and Maven. This one has five kinds that none of them has: PHP with Composer and PHPUnit,
Gradle, autotools, Meson, and a plain Makefile. The 30 names and commits are in `tests/healthy.sh`, list `systems`.

- The first six per kind among GitHub's search results by stars, for PHP, for Java and Kotlin together, and for C and C++
  together. The conditions are the old ones: 3,000 to 9,000 stars, a push since June 2026, at least a year old, not archived,
  the build file in the top folder. C projects with a second build system count for only one kind.
- Left out: attack tools and security scanners, bots, link lists, courses, and everything that needs an SDK for another
  system, such as Android, iOS, a console, firmware or an operating system of its own.
- The program comes from the release files of 0.3.3. Every project gets 60 seconds. All 30 run on Linux. On Windows only the
  PHP and Gradle projects run, since the other three kinds are rare there.
- A project counts when at least 100 requests were inside its folder. The others are named, but not counted.
- We look at every mismatch by hand. It is a false alarm when the project works on Linux with that name. When the project
  itself is wrong, it is no false alarm, and we do not name it here.
- "Incomplete" because of a running program is checked as well. It is wrong when that program did nothing in the project.
- The goal is the one from the plan: a false alarm in at most 1 of 20 projects that count.

## Other build systems, 0.3.3: what came out

| | Projects that count | Requests | Inside the projects | False alarms |
|---|--:|--:|--:|--:|
| Linux, first try | 19 | 3,920,053 | 732,197 | 1 |
| Linux, four more after the repair | 4 | 478,692 | 377,973 | 0 |
| Windows, first try | 0 | | | |
| Windows, after the repair | 6 | 154,737 | 125,795 | 1 |

We missed the goal. Two of the 29 runs that count gave a false alarm, and 1 of 20 was the limit. Both are fixed in 0.3.4.

- ctags on Linux: its configure script makes `conftest.cif` and checks for `CONFTEST.CIF`, to learn how the disk behaves.
- Sylius on Windows: Symfony looks in every package for files such as `config/api_resources.xml`, which may be missing. PHP
  searches for them, and a search opens the folder first. Two packages have a folder `Config`, so that opening was reported,
  although the file does not exist under any name. Linux never reported this. Now the folder waits until we know what the
  program was searching for.

With 0.3.4 both are quiet: ctags on Linux, Sylius on GitHub's Windows machine. express, zlib, python-dotenv, cakephp and
php-code-coverage ran there again and gave the same number of mismatches and notes as before.

What the numbers do not say:

- The first try failed on Windows for all twelve projects, and that was our setup. The PHP there has its extensions off, the
  Java was too old, and submodules with a relative address found no remote. We repaired the setup, not the list.
- testcontainers-java, beam, Suwayomi-Server, jetbrains-cc-gui and http-foundation never got ready, traccar only on Linux. On
  our Linux machine Maven's server also turned us away for asking too often. So Gradle is hardly covered: two projects on
  Linux and one on Windows, and that one stopped early.
- qoi and php-code-coverage made fewer than 100 requests on Linux and do not count there.
- 8 of the 23 on Linux ended with an error of their own, most at a missing library or a missing setting, and 5 of the 6 on
  Windows. Two hit the time limit.
- No run was called incomplete because of a running program. On Linux none got the line about one either.

## Games and more Gradle, 0.3.4: what we will measure

Written on 26 December 2026, before anything in this list ran. The tool was made for games, but the lists so far have one. They
also have only two Gradle projects that count. The 30 names and commits are in `tests/healthy.sh`, list `games`.

- Ten programs with pygame or pyglet and ten with LÖVE: GitHub's search results by stars for the topics `pygame` (Python) and
  `love2d` (Lua), pushed since January 2025, at least a year old, not archived, not above 100 MB. The top folder has `main.py`, or
  `main.lua` and `conf.lua`, and the program is started with that file.
- Left out there: libraries and templates, programs that show nothing without a file from the user, and everything that needs
  a camera, a radio, special hardware, an online service or an AI model.
- The next ten Gradle projects after those in `systems`, by the same rule. Projects that need the Android SDK or files of a
  commercial game are left out.
- The program comes from the release files of 0.3.4. Every project gets 60 seconds. Nobody plays: a game shows its first screen
  or its demo, so this checks how it loads and no more.
- A Gradle project counts when at least 100 requests were inside its folder, as before. A game opens fewer files. It counts with
  20 requests, when it was still running at the time limit or ended normally.
- We look at every mismatch by hand. It is a false alarm when the game loads that file on Linux, or does not need it. When the
  game itself has the name wrong, it is no false alarm, and we do not name it here.
- The goal stays: a false alarm in at most 1 of 20 projects that count.

## Games and more Gradle, 0.3.4: what came out

| | Projects that count | Requests | Inside the projects | False alarms |
|---|--:|--:|--:|--:|
| Linux, games | 15 | 39,036 | 27,531 | 0 |
| Linux, Gradle | 6 | 1,287,105 | 862,808 | 0 |
| Windows, games | 15 | 18,016 | 6,095 | 0 |
| Windows, Gradle, 0.3.5 | 2 | 29,619 | 995 | 0 |

No false alarm in the 21 projects that count on Linux, so the goal is met there. Windows had 17 at first, and 20 with 0.3.6.

There was one mismatch, and the tool was right: a program for LÖVE asks for a picture in small letters, the file has capitals,
and the program shows an error on Linux instead of starting. We took it off the list and do not name it here.

What the numbers do not say:

- The rule had a gap. LÖVE shows a script error on a screen of its own and keeps running, so "still running at the limit" does not
  mean that the game works. One of the games did that, because a library is missing. It does not count.
- susse made 19 requests on Linux and does not count there. On Windows it made 21.
- Three games ended at once, did not get ready or did not start, one of them only on Windows.
- TheLifeOfPy ran with Python 3.12 and Masendor with 3.11 on Linux. Ours was too new for their packages or had no tkinter.
- wiremock, gocd, detekt and junit-framework never got ready on our Linux machine.

## The rest of the list `systems`, 0.3.4

| Linux | Exit code | Requests | Inside the project | Mismatches |
|---|--:|--:|--:|--:|
| testcontainers-java | 0 | 273,126 | 34,448 | 0 |
| beam | 3 | 121,752 | 54,711 | 0 |
| jetbrains-cc-gui | 0 | 388,840 | 149,101 | 0 |
| http-foundation | 3 | 148,232 | 70,288 | 0 |

- Maven's server had turned us away again. Google keeps a public copy of it, and with that copy Gradle got its files. The copy
  lacks some new versions.
- jetbrains-cc-gui needs `npm ci` in a folder below, and the setup now does that. beam needs rsync.
- http-foundation ran with PHP 8.4. The setup adds PHPUnit. Six of its 2,715 tests need one more package, and the build
  of beam needs a network. Both go the same way without the tool.
- On Windows http-foundation made 115,597 requests inside its folder in 60 seconds, without a mismatch.
- Suwayomi-Server needs a file from GitHub that our machine may not fetch.

## Gradle on Windows died under the tool, 0.3.5

quartz and PeerBanHelper ended with an error on GitHub's Windows machine. PeerBanHelper alone, without the tool, passed. The
message was "the daemon has disappeared". `--no-daemon` still starts one when the project sets its own memory limit, and that one is
our child.

Wine 12 showed the reason. The daemon closed a handle that was no longer valid. Normally that call only returns an error. When
a program is debugged, ntdll raises an exception as well, so that a debugger can show the place, and Java ends itself on an
exception it does not know. We use the debugger interface, so every version for Windows had this. The runs we saw ended with
code 3, not with a clean 0.

Now the tool tells Windows to go on when this exception comes from ntdll. When the program raises the same one itself, it gets it.
A test does both, and it failed before the change. `windows.yml` runs a real Gradle build with its own daemon and expects the wrong
name to be found.

Gradle on GitHub's Windows machine:

| Project | 0.3.4 | 0.3.5 | Requests inside with 0.3.5 | Mismatches |
|---|---|---|--:|--:|
| PeerBanHelper, 60 seconds, three at a time | daemon gone, code 3 | time limit | 223 | 0 |
| PeerBanHelper, 400 seconds | | code 0 after 36 s, 21 s without the tool | 11,392 | 0 |
| quartz, 60 seconds | code 3 after 27 s | time limit | 772 | 0 |
| logisim-evolution, 60 seconds | | time limit | 17,286 | 0 |

testcontainers-java, traccar, Suwayomi-Server, jetbrains-cc-gui, komga and gocd did not get ready there, even with 15 minutes for
each setup. With four setups at a time the machine is too slow for them. So Windows has three Gradle projects. The first Windows
number for logisim-evolution, from 0.3.3, is probably too low for the same reason.

## Slowdown on Windows, 0.3.6

Every request stopped the program, and Windows stops all its threads for that. We counted the stops in a Gradle build of 400 small
Java files, under Wine 12: 26,900. Two thirds of the requests were outside the project, and most of the others asked for a name that
had been right a moment ago.

Now a few hundred bytes of our own code run inside the program, at the start of the seven ntdll calls. They count both kinds and let
them pass. Every other request still stops. The source is `src/filter_windows.s`. A test on Linux assembles it again and compares.

- The memory of right names is cleared for a name when a file is made that differs from it in case, and completely after a rename.
- While a wrong name may still be explained by a right one, right names stop as well.
- When the program hands over a bad pointer, our code would crash. The debugger sees that and lets the call itself give the error.
- When the project has a second way to it (see below), every request stops as before.
- Asking for the project folder itself is now counted as outside.

| Job | Without | 0.3.5 | 0.3.6 |
|---|--:|--:|--:|
| Gradle, 400 Java files, Wine, middle of three | 28 s | 50 s | 30 s |
| PeerBanHelper, whole build with Gradle, GitHub's Windows machine | 62 s | 89 s | 77, 85 and 104 s |
| 100,000 checks of a missing file outside the project, the same kind of machine | 2.0 s | 8.7 s | 0.6 s |
| 100,000 opens of a file outside | 2.2 s | 12.5 s | 2.2 s |
| 100,000 opens of one file inside, by a relative path | 1.8 s | 15.9 s | 1.8 s |

The last three rows come from one run. Its first number contains the first start of Python on that machine, so 2.0 is too high.
The gain in the small Gradle build under Wine did not show in the whole build on GitHub's machine. The four times with the tool
lie too close together to call 0.3.6 faster there. We have not looked at what else costs time in it. Every build started from a
fresh copy of the folder, without Gradle's build cache. Before, the second build found nothing left to compile.

Windows hands over a path below the current folder as the handle of that folder and the rest of the path. The filter first
stopped for each of them (21.7 s for the last row). Now it takes the folder's text from the process parameters and goes on as
with a whole path. That text may lead through a link into the project, where the filter would call the path "outside". So the
debugger looks at the first such request, asks Windows where the handle leads, and allows the shortcut only when both agree.
Wine makes a whole path of a relative one before it reaches ntdll, so the test calls `NtOpenFile` itself.

We compared 105 random runs under Wine, each with 70 opens, searches, checks and changes of folder, against a build without the
shortcut. The reports were the same, 541 findings in all.

The number of stops in that Gradle build went from 26,900 to 2,000. On Linux nothing changed: 100,000 checks of a missing file cost
half a second more, and the tests of http-foundation take 19.2 seconds instead of 18.6.

## What still cost time on Windows, 0.3.7

We counted every reason for a stop in whole builds of PeerBanHelper on GitHub's Windows machine, with a program made for that.

| Reason | Stops in one build |
|---|--:|
| a name in the project | about 19,000 |
| a name that is no file, such as a drive or a socket | about 5,800 |
| libraries, threads and processes that start or end | about 1,750 |
| exceptions, 62 of them Java's own | about 200 |

One stop takes a thread 28 microseconds when nothing else runs in the program, and 44 with 120 other threads. Java's exceptions
and the libraries do not matter. With the debugger alone, without our filter, two of three builds took 76 and 79 seconds. Without
the tool it was 74, 74 and 75.

We had not expected the largest single item. Every 20 milliseconds we asked Windows for all TCP connections, to notice a daemon.
That takes 3.6 milliseconds there, 8 to 9 seconds in a build of 80. Now:

- We ask often only in the two seconds after the program made a socket, and once a second otherwise. 2.2 to 2.8 seconds remain.
- The filter lets names go by that are no files. A pipe still stops.
- A name that is missing under every spelling is remembered like a right one. It is forgotten when something appears that differs
  from it in case, or a folder above it, and it is not remembered in the two seconds after that.
- The table of remembered names has 32,768 places instead of 4,096.

That left about 13,600 stops for names instead of 24,800. The time of whole builds does not show it. In the second run the machine was slower:

| Whole build, in the order of the runs | Seconds |
|---|--:|
| Without the tool | 87, 97 |
| 0.3.6 | 106, 96, 99 |
| 0.3.7 before its last change | 158, 113, 109, 102 |

In both runs the builds of the first minutes after the setup were the slowest, with 136 and 158 seconds, whichever program ran. So the
77 to 104 seconds measured for 0.3.6 were mostly the machine. The tool costs a few seconds, and this machine is not quiet enough to say
how many. In that second run the new version looked up a name more slowly than the old one, because it asked for each folder on the
way. The last change ended that:

| A check for a new name, four folders down among 300 files, middle of twelve | 0.3.6 | 0.3.7 |
|---|--:|--:|
| Nothing else changes in the folder | 141 µs | 132 µs |
| Another program makes and deletes a file there all the time | 351 µs | 150 µs |

A build writes into its folders all the time, so the second row is the one that counts. We have not timed whole builds after this
last change.

The run ends with code 3 in some of these builds and with 0 in others. When it is 3, a Java process of the build was still there two
seconds after the end and had asked for 78 names, two of them in the project. That is what the code is for, so it stays.

## Large folders, 0.3.7

When a folder changes, its listing has to be read again. A program that puts many files into one folder made us read it for each of
them. On Linux 20,000 new files took 88.7 seconds instead of 0.2. Now the tool first asks for the one name, and a listing of 256
names or more may be used for twenty times as long as it took to read. New names of the run are added to it, and a
name from it is checked before it is reported. The 20,000 files take 0.4 seconds.

We compared 4,000 random runs with 0.3.6 on Linux and 70 under Wine, each with 70 opens, checks, new files, renames and deletions,
some with 300 files in one of the folders. The reports were the same, 23,837 and 350 findings. Such runs found three mistakes in the
first try of this change.

## What the audit for 0.3.7 found

Each of these had a test that failed first, apart from the Windows half of the first.

- Linux: a process that started while the tool stopped the others at the end was missed, and the tool waited for it. A chain
  of processes that each start the next one kept it for 12 seconds after a limit of one. Windows has the same gap in theory. We could not
  provoke it there, but new processes are now stopped as well.
- The large folders above.
- Windows: `--ignore "old\*"` ignored nothing, because the paths in the report have slashes.
- A path to the project through a link, with `..` before the link, was not recognized.

## The new rules of 0.3.7 on real projects

0.3.7 reads large folders less often, and on Windows it remembers missing names and asks for TCP connections less often. We
wanted to know whether that makes false alarms.

| | Projects that ran | Requests | Inside the projects | False alarms | Notes |
|---|--:|--:|--:|--:|--:|
| Linux, 0.3.7 | 32 | 5,688,506 | 3,250,042 | 0 | 14 |
| Linux, 0.3.8 | 30 | 4,840,017 | 3,061,953 | 0 | 14 |
| Windows, 0.3.8 | 10 | 513,596 | 252,870 | 0 | 696 |

- On Linux: 34 projects from the lists in `tests/healthy.sh`, those that need no server and little setup. click and ariakit did not
  get ready, because of pip and of npm on our machine. 21 ended normally, 3 hit the time limit, 8 stopped with an error of their
  own. python-dotenv was one of those and stopped at a missing module, so it says little.
- The second row repeats 30 of them, without python-dotenv and fmt.
- On Windows: express, zlib, pdm, websocat, jc, i18next, sourcegit, cakephp, http-foundation and PeerBanHelper, in one run on
  GitHub's machine. It used 0.3.8, so that it checks the new rule for started programs too. 4 hit the time limit of 60 seconds
  and 3 stopped with an error of their own. PeerBanHelper did not end with the message about its daemon.

## Windows with 0.3.12: what we will measure

Written on 26 December 2026, before the run. Windows was last measured with 0.3.8. Since then it follows links with a wrong target, checks
missing names again in programs that start later, no longer excuses some folder searches, and looks for daemons at the machine's own
address. Each of these could make a false alarm.

- 14 projects from the lists in `tests/healthy.sh`, at the same commits: flask, commander.js, googletest, ripgrep, cobra, rake, node-glob,
  jsoncpp, gorush, dlss-swapper, alertmanager, CAP, php-code-coverage and traccar. None of them was in the run with 0.3.8. We took at
  least one for each language and build system that has got ready on that machine before, and looked at nothing else.
- One run of "Healthy projects on Windows" with the program from the release files of 0.3.12 and 60 seconds for each project.
- A project counts when at least 100 requests were inside its folder. We look at every mismatch by hand.
- The goal is the one from the plan: a false alarm in at most 1 of 20 projects that count.

## Windows with 0.3.12: what came out

All 14 projects got ready and count: 897,753 requests, 280,293 of them inside the projects, no mismatch and 188 notes. The goal is met.

- 10 were still running at the time limit or ended normally. Two have tests that fail here, with and without
  the tool.
- In another, two tests ran out of time while two other projects ran beside it. Alone on the machine none failed, and it ends with the same code
  without the tool.
- jsoncpp passed its tests, and the run was still called incomplete because of "processes still at work in the background". That was our
  mistake, see "What the audit for 0.3.13 found".

## Sockets inside the project, and the slower way, 0.3.12: what we will measure

Written on 26 December 2026, before the tool saw any of the four new projects. Of the projects with sockets that we have measured, only
nanomsg puts them into its own folder. In the others the rules for the path of a socket had nothing to look at.

- A new list `inside` in `tests/healthy.sh`, chosen by hand, because no search on GitHub finds such projects: valkey, curl, ovs and
  rsyslog. We read their test scripts and saw that each makes its sockets below its own folder. We first ran the tests without the tool, to get
  the setups right.
- The lists `sockets` and `asan` again with the way for kernels without notifications, which only ran on 17 other projects so far. OpenBLAS,
  QuantLib and oneTBB are left out, because they did not get ready last time. The new list runs both ways.
- 120 seconds for each project, and at least 100 requests inside its folder to count. strace counts the calls with the path of a socket.
- We look at every mismatch and every "incomplete" by hand. The goal is the one from the plan.

## Sockets inside the project, and the slower way, 0.3.12: what came out

| Linux | Projects that count | Requests | Inside the projects | False alarms |
|---|--:|--:|--:|--:|
| `inside`, the usual way | 4 | 1,009,113 | 255,441 | 0 |
| `inside`, ptrace | 4 | 1,007,098 | 255,506 | 0 |
| `sockets`, ptrace | 8 | 839,148 | 272,412 | 0 |
| `asan`, ptrace | 6 | 744,411 | 607,637 | 0 |

No false alarm, so the goal is met for the slower way too.

- Calls with the path of a socket in the own folder: about 7,000 in ovs, 59 in valkey, 18 in rsyslog and 3 in curl. valkey, ovs and curl use
  whole paths, rsyslog relative ones.
- To see that the rule is at work there, we wrote one letter of a socket's name large in a copy of rsyslog's tests. Both ways reported it.
- ovs and reactor-netty hit the time limit. Two of the seven tests of rsyslog were skipped, because a library that they need is not in Ubuntu 24.04.
- The same four projects as in the last round ended with an error, with and without the tool. iceoryx and hiredis made too
  few requests inside their folders again. The only note is the one of espeak-ng.
- iceoryx needs more than 15 minutes for its setup when four are built at a time, and reactor-netty needs Java 8, 17 and 25.

## Unix sockets and AddressSanitizer, 0.3.11: what we will measure

Written on 26 December 2026, before anything in this list ran. The setups were repaired later, see the next section. 0.3.10 and 0.3.11 gave Linux many new rules: paths of sockets, paths
below `/proc/self` and open folders, the first line of scripts, links that are followed only sometimes, and programs built with
AddressSanitizer. None of the lists so far was chosen for them, and most C and C++ projects there were only built. Here the tests
run. The names and commits are in `tests/healthy.sh`, lists `sockets` and `asan`. None of them is in an earlier list.

- `sockets`: GitHub's search results by stars for the topics `unix-socket`, `unix-domain-socket` and `ipc`, with at least 200 stars, a
  push since June 2026, at least a year old, not archived, not above 100 MB, and with code of their own that opens a Unix socket. The
  first nine. Left out: what needs a browser, a desktop, hardware, ptrace or bpf, the running server of another project, or a
  library that Ubuntu 24.04 does not have.
- `asan`: the search from the list `picked` (3,000 to 9,000 stars), the first five in C and the first five in C++ that have a
  `CMakeLists.txt` with tests for CTest and are not above 100 MB. Left out: emulators, desktop programs, hardware, drivers, AI models and
  projects that need large libraries of their own. The setup builds them with `-fsanitize=address`, and only the tests are watched.
- The program is built from the source of 0.3.11. Every project gets 120 seconds, and its setup 15 minutes.
- A project counts when at least 100 requests were inside its folder. The others are named, but not counted.
- We look at every mismatch by hand, as before, and at every "incomplete" that is not the project's own exit code. A failing test is
  run again without the tool.
- The goal is the one from the plan: a false alarm in at most 1 of 20 projects that count.

## Unix sockets and AddressSanitizer, 0.3.11: what came out

| Linux | Projects that count | Requests | Inside the projects | False alarms |
|---|--:|--:|--:|--:|
| `sockets` | 8 | 864,326 | 272,013 | 0 |
| `asan` | 6 | 744,544 | 607,319 | 0 |

No false alarm, so the goal is met. The only note was right: espeak-ng checks for a voice `annie`, and the file is `Annie`.

- iceoryx made 42 requests inside its folder and hiredis 68, so they do not count. OpenBLAS cannot be compiled with AddressSanitizer on
  our machine. QuantLib and oneTBB were not built after 15 minutes.
- Five setups failed at first, and that was ours: missing packages, two missing versions of Java, an npm that is stricter than the project
  expects, and Maven's server, which turned us away again. iceoryx only needed more time. We repaired the setups, not the list. The
  commands of reactor-netty and junixsocket had to change as well, because they fetch things for the tests.
- Four ended with an error in our environment, and end with it without the tool too. h3 and reactor-netty hit the time limit.
- No run was called incomplete because of a daemon.
- strace counted `bind` and `connect` calls with the path of a socket: about 3,000 each in nanomsg and broadcast-channel, 367 in iceoryx,
  262 in iceoryx2, 100 in immortal, 22 in hiredis, 18 in agoo and 15 in socket-proxy. Only nanomsg has its sockets in its own
  folder. The others use `/tmp`, so for them this says that the rules for daemons stay quiet, and nothing about the names.
- junixsocket skipped 172 of its 280 tests, because its native part was not built for our machine. dbus-broker made no such call at all.
- No program built with AddressSanitizer failed because of the tool.

## Kernels without notifications, 0.3.9

Before Linux 5.19 the tool stops the program with ptrace at every call. No test had ever used that way, because our kernels are
newer. Now `test_cli` can refuse the kernel's notifications with a seccomp filter of its own, and everything it starts inherits that.
The tool then falls back by itself, so nothing in it knows about the test. It runs as `cli_ptrace`.

- All checks passed at the first try.
- 3,000 random runs, each with 40 opens, checks, changes and new files, half of them with `--keep-going`: both ways gave the same
  reports, with 18,626 findings, and the program saw the same.
- 17 projects from `tests/healthy.sh`: 0 mismatches and 3 notes in both, 580,728 requests inside the projects the slow way.
- The seven known bugs: the same counts.

| Middle of three, seconds | Without | Notifications | ptrace |
|---|--:|--:|--:|
| flask tests | 1.4 | 1.5 | 2.3 |
| zlib build | 1.6 | 2.4 | 3.0 |
| jsoncpp build | 17.3 | 19.1 | 19.9 |
| 200,000 checks of a missing file outside the project | 0.03 | 0.49 | 5.7 |
| the same inside | 0.04 | 1.2 | 7.2 |

This is our Linux 6.18 with the notifications refused. We have still not seen an old kernel.

## Projects whose names could trip a build tool, 0.3.16: what we will measure

Written on 27 December 2026, before the tool ran on any of them. The false alarms about a README and about targets of make came from small
projects of our own. None of the lists had shown them, because hardly any project there has such a name. This list has nothing else.

- GitHub's search results by stars, from 9,000 down to 3,000, for Rust, for Python and for Makefiles (the languages Makefile, C and C++, merged
  by stars), with a push since June 2026, at least a year old, not archived and not above 100 MB. We go down each list and take the first eight whose
  top folder has a `readme.md`, a `Readme.md`, a `Test`, a `Docs` or an `INSTALL` in exactly these letters.
- Rust needs a `Cargo.toml` in the top folder and Python a `pyproject.toml` or `setup.py`. A project for make has a `Makefile` there and
  no CMake, Meson or configure script. Projects of the earlier lists are skipped.
- Left out as before: attack tools and security scanners, bots, link lists, courses, and everything that needs an SDK or a system that Ubuntu
  does not have.
- The commands go where the names matter. Rust: `cargo package --list`, then `cargo build`. Python: `python -m build`, then `python -m pytest`.
  make: `make`, then `make test` and `make install` into a folder of its own, whether the Makefile has these targets or not.
- Such names are rare. The first 1,219 projects of these searches had ten with the build file, two of them in Rust. So we also go on below 3,000 stars, each search a
  little further at a time, and stop when there are at least 20 together or eight of each. This was still before the tool ran.
- Linux, 120 seconds for each project and at least 100 requests inside its folder to count. We look at every mismatch by hand.
- The goal is the one from the plan: a false alarm in at most 1 of 20 projects that count.

## Projects whose names could trip a build tool, 0.3.16: what came out

22 projects ran and all of them count: 6,540,272 requests, 1,152,753 of them inside the projects, 0 mismatches and 6 notes. The goal is met.

- Going down to 1,200 stars for Rust and C, and to 2,000 for Python and C++, gave eight projects in Rust, eight in Python and six for make.
- Each of the 6 notes is one of the two rules that 0.3.16 added. realm, BoilR, EasyMocap and shelfmark have a `readme.md` or `Readme.md`, and cargo or setuptools
  looks for `README.md`. `make install` in psycopg2 and uwsgi stands next to the file `INSTALL`. So such projects are not rare among those with such a name.
- The other Rust projects name their README in `Cargo.toml`, letter for letter.
- 11 ended with code 0, uiua and BoilR of them at the time limit. The other 11 ended with an error of their own. Among these are all eight in Python: some have no
  tests for pytest or cannot be packed with `python -m build`, others miss a package or a server for their tests. So they say little apart from the packing.
  ClassiCube has no target `test` and no `install`.
- Left out by the rule: oryx, macmon, rustc_codegen_cranelift, Python-UIAutomation-for-Windows, r8152, sslscan, mintty and thc-ipv6. They need another system, a kernel or
  another compiler, or are security tools.
- Cargo builds what is in `tests`, `examples` and `benches`, and a `Tests` there is a mismatch, because Windows builds it and Linux does not. None of the 1,037
  Rust projects in these searches has such a folder next to a `Cargo.toml`.

## Windows with 0.3.17: what we will measure

Written on 27 December 2026, before the run. On Windows a file of the same name in another folder no longer explains an open under a wrong name. That
could make false alarms out of notes.

- 14 projects from the lists in `tests/healthy.sh`, at the same commits, whose programs search several folders for a name: flask, python-dotenv, jc,
  commander.js, react-cosmos, i18next, jsoncpp, zlib, ripgrep, cobra, sourcegit, CAP, php-code-coverage and cakephp.
- One run of "Healthy projects on Windows" with the program built from the branch and the limits of the lists. We look at every mismatch by hand. A
  project counts when at least 100 requests were inside its folder.
- PyShooter with its wrong names again. All 39 should be mismatches.

## Windows with 0.3.17: what came out

All 14 projects count: 1,144,713 requests, 871,964 of them inside the projects, 0 mismatches and 566 notes. The goal is met. PyShooter had all of its 39
wrong names reported as mismatches, and nothing else.

- 9 ended with code 0, some of them at the time limit. Two have tests that fail here without the tool too.
  python-dotenv and cakephp stopped before their first test.
- commander.js ended with code 1. Two other projects ran beside it. Alone on the machine it passed with the same program, in 45 seconds, and in 37 without
  the tool. We did not see which test had failed.

## `--keep-going` on real projects, 0.3.14: what we will measure

Written on 27 December 2026, before the run. `--keep-going` changes what a program sees. The mistake with `git init` showed that we had never
compared that on real projects.

- Linux, projects from the lists in `tests/healthy.sh` whose own tests run without a server: flask, click, jinja, python-dotenv, tenacity,
  jc, express, commander.js, node-cron, node-glob, i18next, cobra, gorush, DLX, rake, whenever, pundit, DeepCopy, cakephp and http-foundation.
  The README advises against `--keep-going` for compilers, so of the builds only zlib, jsoncpp, iperf and ctags are in it.
- Each project runs three times from the same copy of its folder: twice without the tool and once with `--keep-going`.
- We compare the exit code, what the tests say at the end, and every file that is there afterwards. A difference counts when the
  two runs without the tool agree with each other.
- A script with a day of git commands is compared in the same way.

## `--keep-going` on real projects: what came out

| Version | Projects that ran | Requests | Inside the projects | False alarms |
|---|--:|--:|--:|--:|
| 0.3.14 | 21 | 2,216,848 | 676,967 | 2 |
| 0.3.15 | 23 | 2,249,325 | 685,510 | 0 |

- The two false alarms were whenever and pundit, both because of `Rakefile`. "What the audit for 0.3.15 found" says why.
- Every project ended with the same exit code, the same results of its tests and the same files as without the tool, with both versions. Between
  0 and 241 files per project already differ between two runs without the tool, and those say nothing.
- cakephp and python-dotenv stop here before their first test, and http-foundation did not get ready. So the comparison rests on 21 projects.
  Four have tests that fail here without the tool as well.
- flask and jinja did not get ready the first time, because four setups ran at once and pip got in its own way. For 0.3.15 the
  setups ran one after the other.
- Go keeps the results of tests outside of the project, so cobra, gorush and DLX ran only a part of theirs again.
- The day with git stopped at `git mv` with 0.3.14. With 0.3.15 it ends normally, says the same, and leaves the same files, both ways.

## `--keep-going` on games, 0.3.15: what we will measure

Written on 27 December 2026, before the run. The README offers `--keep-going` to games first, and the comparison above had none.

- Linux, the 15 games of the list `games` that counted with 0.3.4. Their commits are in `tests/healthy.sh`.
- Each game runs three times from the same copy of its folder, with an empty home folder: twice without the tool and once with
  `--keep-going`. Every run lasts 60 seconds, then the game gets the usual signal to end.
- We compare the exit code, what the game prints, and every file in the project and in the home folder afterwards. A difference
  counts when the two runs without the tool agree with each other.
- We look at every mismatch by hand, as before. We also look at every note, because with `--keep-going` a note may have changed what
  the game got.
- Nobody plays, so this again says something about loading and no more.
- A second part, written after the first one had shown no difference but before this one ran, except for a try with two of the games.
  Healthy games never need the help of `--keep-going`. So we look up which pictures, sounds and other data files each game opens in 25
  seconds, give half of them another first letter on the disk, picked by chance, and run the game with `--keep-going`. Every one of these
  names should be reported and no other, and the game should print the same as before. Modules in Python are left out, because Python
  reads the folder for them.

## `--keep-going` on games: what came out

All 15 games ran, with 27,532 requests inside their folders. The numbers are from 0.3.16. 0.3.15 and a build in between gave the same, apart
from the number of requests in two games.

- 0 mismatches and 0 notes, so `--keep-going` changed nothing for a healthy game.
- The exit code, the printed text and all files were the same as without the tool. Two games write a file that already differs between
  two runs without it, CurseOfTheArrow and boxsmasher.
- One game does not end by itself when it is asked to, with and without the tool.

With half of the data files renamed:

| Game | Files it opened | Renamed | Reported | Anything else |
|---|--:|--:|--:|--:|
| Masendor | 145 | 73 | 73 | 0 |
| Python-Tetris-Game-Pygame | 3 | 2 | 2 | 0 |
| TheLifeOfPy | 23 | 12 | 12 | 0 |
| cosmic-heat-pygame | 4 | 2 | 2 | 0 |
| PyShooter | 78 | 39 | 39 | 0 |
| Pack | 25 | 13 | 13 | 0 |
| chess-engine | 12 | 6 | 6 | 0 |
| neat-cars | 1 | 1 | 1 | 0 |
| livesim2_async | 112 | 56 | 56 | 0 |
| max-downforce | 120 | 60 | 60 | 0 |
| CurseOfTheArrow | 61 | 31 | 31 | 0 |
| GoldMiner-Rebirth | 73 | 37 | 37 | 0 |
| boxsmasher | 55 | 28 | 28 | 0 |
| Tiny-Boatball | 86 | 43 | 43 | 0 |
| ik | 4 | 2 | 2 | 0 |

All 15 printed the same as with the right names.

The rule had a gap. Masendor, livesim2_async and Tiny-Boatball read some folders and open whatever they find there, so a renamed file is found
under its new name and nothing is wrong. Masendor then stopped, because it uses the names of the files as keys, and Tiny-Boatball
because the order of the files had changed. That happens without the tool too. For these three we did it again without the files in such
folders, and the table has the second try.

## Wrong names in games on Windows and with ptrace: what we will measure

Written on 27 December 2026, before the run on Windows. So far we have renamed files of games only on Linux, where the kernel hands over the calls.

- Linux, the slower way for old kernels: the same 15 games, the same renamed files and the same comparison as in "`--keep-going` on games". It runs with
  0.3.16.
- Windows: ten of these games that got ready there before, Python-Tetris-Game-Pygame, cosmic-heat-pygame, PyShooter, Pack, chess-engine,
  livesim2_async, max-downforce, CurseOfTheArrow, GoldMiner-Rebirth and boxsmasher. One run on GitHub's machine with 60 seconds for each game and
  without `--keep-going`, because Windows opens the files anyway.
- The files to rename are those that the game opened on Linux. A game may open others on Windows. So we look at each renamed file that is not reported,
  and at everything that is reported and was not renamed.

## Wrong names in games on Windows and with ptrace: what came out

With ptrace all 15 games gave what they gave the usual way: 404 of 404 renamed files reported, nothing else, and the same printed text. It is one file less than before,
because Tiny-Boatball opened 84 files this time and not 86.

On Windows all ten games ran for 60 seconds and opened every one of the 274 renamed files:

| Windows | Renamed | Mismatches | Notes | Anything else |
|---|--:|--:|--:|--:|
| nine games | 235 | 235 | 0 | 0 |
| PyShooter, before the fix | 39 | 27 | 12 | 0 |
| PyShooter, 0.3.17 | 39 | 39 | 0 | 0 |

The nine games ran before that fix. It can only make a mismatch out of a note, and they had no notes. The twelve were pictures with the same number in
several folders. "What the audit for 0.3.17 found" says why, and what we changed.

## Windows with 0.3.14: what we will measure

Written on 27 December 2026, before the run. 0.3.14 looks for a program that is just starting before it ends the run. That could keep a run
open for too long, or call it incomplete.

- Ten projects from the lists in `tests/healthy.sh`, at the same commits: flask, commander.js, node-glob, jsoncpp, ripgrep, cobra, sourcegit, CAP,
  php-code-coverage and PeerBanHelper. .NET and Gradle leave programs in the background, npm starts through `cmd`.
- One run of "Healthy projects on Windows" with the program from the release files of 0.3.14 and 60 seconds for each project. We look at every
  mismatch and every "incomplete" by hand. A project counts when at least 100 requests were inside its folder.
- commander.js, zlib and jsoncpp are timed as well: without the tool, with 0.3.13 and with 0.3.14.

## Windows with 0.3.14: what came out

All ten projects count: 288,480 requests, 178,655 of them inside the projects, no mismatch and 16 notes.

- Seven were still running at the time limit or ended normally. Three ended with an error, as they
  did with 0.3.12.
- No run was called incomplete because of a program in the background. The new rule kept none of them open.

| Seconds, one run each | Without the tool | 0.3.13 | 0.3.14 |
|---|--:|--:|--:|
| commander.js, tests | 46 | 43 | 47 |
| zlib, build | 14 | 19 | 16 |
| jsoncpp, build | 32 | 33 | 32 |

## Windows with 0.3.18: what we will measure

Written on 27 December 2026, before the run. 0.3.18 takes away three excuses, and two of them work on Windows. That could make false alarms out of notes.

- 16 projects from the lists in `tests/healthy.sh`, at the same commits, whose programs rewrite paths or check many names: flask, python-dotenv, tenacity,
  pdm, jc, commander.js, express, react-cosmos, i18next, zlib, googletest, jsoncpp, sourcegit, CAP, PyShooter and Pack.
- One run of "Healthy projects on Windows" with the program built from the branch and 60 seconds for each project. We look at every mismatch by hand.
  A project counts when at least 100 requests were inside its folder, and a game with 20.

## Windows with 0.3.18: what came out

All 16 projects count: 928,788 requests, 670,314 of them inside the projects, 0 mismatches and 876 notes. The goal is met. PyShooter and Pack had no note either.

- The notes have the same reasons as before: whole paths by python.exe, cl.exe, link.exe and MSBuild.exe, `mocha.CMD` and its like, and `cLiEnT.mjs`.
- 11 hit the time limit and two ended normally. One has a test that also fails without the tool. Two stopped at a module that is
  missing here, as before.

## Linux with 0.3.18

The lists `picked`, `systems`, `games`, `names` and `inside`, 60 seconds for each project and up to 500 for its setup. 85 projects count: 14,152,123 requests, 3,144,657
of them inside the projects, 0 mismatches and 19 notes.

- 28 ended with an error of their own, 27 hit the time limit.
- 22 setups failed. Most need .NET, another version of Java, Python or PHP, or a file that we could not download.
- Too few requests inside: php-code-coverage, perfetto, qoi, susse and valkey. Three games do not count either, because a library is missing here or
  does not fit.

## Wrong names in games without `--keep-going`

The 15 games of "`--keep-going` on games" again, with 0.3.18 and half of their data files renamed. With `--keep-going` 403 of 403 were reported, with
ptrace 404 of 404, and nothing else. The numbers differ because a game does not open the same files in every run.

Without `--keep-going` each game met one missing file and got no further: 15 mismatches, no note. That says nothing about a game that goes on
without its pictures, and there a real mistake can become a note. So we changed our copies: a picture, sound or font that is missing is replaced by an
empty one. Only such files were renamed.

| | Games | Renamed files they asked for | Mismatches | Notes |
|---|--:|--:|--:|--:|
| All pictures, sounds and fonts asked for | 11 | 154 | 154 | 0 |
| Stopped at the first one all the same, CurseOfTheArrow and boxsmasher | 2 | 2 | 2 | 0 |

livesim2_async did not start with our change, and ik has no such files. PyShooter has pictures of the same name in several folders. All of its 39 were
mismatches.

## `--read` on real projects, 1.0.0: what we will measure

Written before the code ran on any project.

- Projects: the lists of `tests/healthy.sh`, at the commits named there, only downloaded and not built. `first`, `picked` and `games` are for finding mistakes in the
  rules. `next`, `extra`, `ruby` and `systems` come after the rules are done and are run once for the result. If a rule changes after that, the result says so.
- We look at every mismatch by hand. It is right when the text means that file and Linux would not find it under the written name. Everything else is a false alarm,
  also a test that writes a wrong name on purpose.
- Allowed: at most 1 in 20 projects of the second group with a false alarm. With more than that `--read` does not come out.
- Renamed files: in the games of the list `games` we give pictures, sounds and data files that a text file names in full another first letter. At least 9 in 10 have
  to be reported, and nothing that was not renamed.
- The seven known bugs: before the fix and after it.

## `--read` on real projects: the second group, and a third one

The second group had a false alarm in 6 of 71 projects, which is more than the 1 in 20 we allow. So the rules changed, and that group cannot give the result any more.
What was wrong:

- A name with dots such as `sample.dashboard.auth` was taken for a folder. A single word only fits files now.
- `lower().endswith("cmakelists.txt")` was a mismatch. A line that turns letters gives a note now.
- Tests that write a wrong name on purpose, or give a file they make a name that lies elsewhere in other letters. In a test only pictures, sounds, fonts and the like
  can be a mismatch now, everything else is a note.
- A README that describes files on another branch. In a document only links can be a mismatch now.
- An `#include` found its header in a part of the project that has nothing to do with it.

The third group, written down before the tool ran on any of it: GitHub's search by stars on 31 December 2026 for the topics `love2d`, `pygame`, `monogame`, `sdl2` with
`game`, and `html5-game`, with 50 to 3,000 stars, a push since June 2025, not archived, below 100 MB. From each the first ten that are no link list and in none of our lists.
To these come the 22 projects of the list `names`. Everything else is as above. Nobody has looked at their names before.

## `--read` on real projects: the third group, and a fourth one

A false alarm in 4 of 72 projects, one more than we allow. Again the rules changed and a new group was needed:

- `<file name="SYSTEM.CNF" source="system.cnf"/>` has the right name on the same line. That is a note now.
- A file whose text gives its own name in other letters. That is a note.
- A test that makes a picture under a name of its own. Everything in tests is a note now. A test that opens a wrong name fails when it runs, and `rspathcase -- npm test`
  sees it.
- A single word such as `main.pas` fitted a file in a folder further up. It only fits its own folder and the root now, unless it is a picture, a sound, a font or the like.

The fourth group, written down before the tool ran on any of it: the next ten of each of the five topics, and the first five each of the topics `electron-app`, `wpf` and `flask`
with 500 to 3,000 stars. `sdl2` goes down to 20 stars, because there are no ten more above 50, and `html5-game` has only what is left. Link lists and tutorials are left out.

## `--read` on real projects: what came out

| Group | Projects | Text files | Names of project files in them | Mismatches | Notes | Projects with a false alarm |
|---|--:|--:|--:|--:|--:|--:|
| 1, used to find mistakes in the rules | 74 | 59,723 | 28,496 | 8 | 2 | 1 |
| 2, with the rules of the time | 71 | | | | | 6 |
| 3, with the rules of the time | 72 | | | | | 4 |
| 4, with the rules of 1.0.0 | 65 | 22,697 | 28,175 | 13 | 6 | 1 |

Only the fourth group counts, because the rules did not change after it. 1 in 65 is within the 1 in 20 we allow. After it we only changed how long lines are searched, so that a file with one line
of 8 MB does not take minutes, and all nine reports of the four groups stayed the same to the letter. With the rules of 1.0.0 the groups 2 and 3 have 32 mismatches, and we saw no
false alarm among them. That proves little, since the rules were made with them.

The false alarm of the fourth group is a `README.TXT` that writes the names of two source files in capitals. Prose in a `.txt` file counts when a name stands between two commas.
The one of the first group is a page that asks for `app.css`, which the build makes from `App.css`.

11 of the 13 mismatches in the fourth group are names that Linux would not find: links in a README, pictures that examples load, projects in a build file, solutions
that a workflow builds on Windows, a header. They are in six of the 65 projects. We tell nobody's name here.

Renamed files, by a script of our own that does not use our code: it takes every picture, sound, font, model and data file whose name some text in the project has, and gives it another
first letter.

- The 19 games of the list `games`: 777 of 798 reported, nothing else. That is 97 in 100, the goal was 90. Most of the others stand in comments. A few get their name from two strings
  that no call joins.
- The fourth group, which had no goal: 969 of 1,279 reported, nothing else. The script also counts names in comments, in web addresses, in running text and in tests, which `--read`
  leaves alone on purpose. It does miss names behind an alias of a build tool such as `@assets/`, `pack://` addresses in WPF, and `-r base.txt` in lists for pip.

The seven known bugs were not tried with `--read`. The permission check on the machine we work on refused to download them this time. They were not run again with 1.0.0 either, and the code
that watches programs is the one of 0.3.21.

180,000 random files with address and undefined-behaviour checks: no error. The slowest project had 15,660 text files and took 6.5 seconds.
`tests/read.sh` repeats 64 projects of the fourth group.

## Where a name of a run is written, 3.0.0: what we will measure

Written before anything of this ran on any project.

- Games: the 19 of the list `games`, with the pictures, sounds, fonts and data files under another first letter, run with `--keep-going` and a time limit. Those that do not start here do not count, and we say how many.
- For every mismatch of the run the tool may name a place or say that it was not found. A word without an ending counts only when it stands in one single line of the project, comments and tests left out,
  and when no other file or folder needs the old spelling. Everything else is "not found".
- A named place is right when, after its correction and nothing else, the same run no longer has this mismatch and has no new one. At most 1 named place in 50 may be wrong. With more the feature does not come out.
- It has to be worth it next to `--read`: of the mismatches that `--read` does not report, at least 1 in 4 has to get a place. With less we take another large feature.
- First a small trial with a script on the games that start here, to see whether single words can be told apart at all.

### The small trial, and why this does not come out

A script that uses none of our code but the tool itself, on 15 of the 19 games. The other four were not tried. In four of the 15 the run met no renamed file.

| Mismatches of the runs | 297 |
|---|--:|
| place named | 249 |
| of these by a word without an ending | 7 |
| named, and still wrong after the correction | 6 |
| not reported by `--read` | 61 |
| of these with a place that proved right | 7 |

6 wrong places in 249 are more than 1 in 50, and 7 of 61 are fewer than 1 in 4. All six stand in one game, which went another way after its words were changed. So both limits are broken, and the feature is dropped.
`--read` already finds what stands in a text. What it does not find is put together by the program, such as `drop_` and a number, and then there is no single place to correct.

## A patch that renames files, 3.0.0: what git does with it

Tried by hand before any code was written, with git 2.43 on Linux and 2.56.1 on GitHub's `windows-2025`, on a picture and a text whose names change only in one capital letter.

| | Linux | Windows |
|---|---|---|
| `git apply` | renames | refuses: the new name "already exists in working directory" |
| `git apply --index` | renames, in the index too | refuses, the same |
| `git apply --cached` | renames in the index only | the same, and `git status` is clean after the commit |
| both steps through a third name in one patch | refuses | refuses |
| names from the subfolder of a repository, started there | does nothing and says that all is well | not tried |
| names from the top of the repository, started in the subfolder | renames | renames with `--cached` |

- So the names count from the top of the repository, and the command that we print is another one on Windows. There the file keeps its old letters on the disk. That harms nobody, because Windows opens it either way. What git
  hands to a Linux machine is right.
- `core.ignorecase=false` changes nothing on Windows.

## A patch that renames files, 3.0.0: what we will measure

Written before the code ran on any project.

- Games: the 19 of the list `games`, run with `--keep-going --patch` and a time limit. Those that do not start here do not count, and we say how many.
- As they are: a file that the run did not report must not be in a patch.
- Renamed files: pictures, sounds, fonts, models and data files get another first letter on the disk, by a script that uses nothing of our code. The right answer is known then: the old name. Not one file may get another new name than that.
- After `git apply` the same run has to report nothing but what the first one had said is not in the patch, and it has to find as many files as the game did before all this.
- At least 9 in 10 of the reported files have to be in the patch. What is left out has to say why.
- Harm: for half of the renamed files a new text of the project names them as they are on the disk now. Not one of those may be in the patch.
- One wrong name, or one file in the patch that a text needs as it is, and the feature does not come out.

## A patch that renames files, 3.0.0: what came out

31 December 2026, with the code of that day, on an ARM machine with Linux 6.18, Python 3.13, pygame 2.6.1 or what the game asks for, and LÖVE 11.5.

| | |
|---|--:|
| games that start here, of 19 | 14 |
| files that the runs reported | 324 |
| of these in the patch | 292 |
| with another new name than the right one | 0 |
| mismatches after `git apply`, apart from what the report had left out | 0 |
| files that the game opened before and not afterwards | 0 |
| files named by a new text, and in the patch all the same | 0 of 149 |
| reported files that `--read` does not find | 61 |

- As they are, the 14 games had no mismatch, so all patches were empty. In two of them the run met none of the renamed files.
- 292 of 324 is 90.1 in 100. The rule wanted 90, so this was close.
- All 32 files that stay out have a text with the name on the disk, mostly a word such as `"Explosive"` or `'Settings'` that means something else. Nobody can tell that from the text, so they stay out.
- To count the opened files, a second program (strace) watched the game. Before that the files that the report had left out got their old names back by hand, because some games end at the first missing picture. The rule
  did not say that. We noticed it in the first games and started again.
- After a first full round we reviewed the code and found cases that no game had: `#include <hero.h>`, `import Hero`, names without quotes, links, and `--strict`, which makes a mismatch of every note. Now program code and
  files without an ending never get a new name, the whole name counts wherever it stands in a text, and links count too. The table is from a second full round after that, and its numbers were the same.

Random projects: 1,500 with odd names (quotes, tabs, line breaks, letters outside A to Z), subfolders, attributes and settings, through a build with address and undefined-behaviour checks. Git took every patch. All 3,273 files
got exactly the asked name, the executable bit stayed, and line ends changed only where the report had said so.

Not tried: games on Windows (there only our tests and one step of the workflow use `git apply --cached`), engines such as Godot and Unity, very large projects, and whether a game still works in the parts that the run did not reach.

## The audit of the patch that renames files, 3.0.0: what we will measure

Written after the first round of the audit changed how texts are searched, and before that code ran on any project.

- Games: the 19 of the list `games` again, with the rule above and nothing changed in it. The scripts of the first time are gone, so these are new ones, and the files that get another letter are not all the same.
- Godot: the demos of `godotengine/godot-demo-projects` in the folders `2d` and `audio`, with the Godot that they are made for (4.7) and no screen. Each is imported first and then runs for 300 frames.
- Programs that are no games: the lists `first` and `picked` in their order, until ten of them have set up and run here. Files that are no code get another first letter, one in three, chosen by a fixed seed.
- For every kind: as they are, no patch may have a file. Not one file may get another name than its old one. After `git apply` the same run reports nothing but what had stayed out, and opens every file that it had opened before.
- Harm: for half of the renamed files a new text names the file as it is on the disk now, and this time in one of eight ways in turn: the whole name, a folder that the program fills in, a search pattern with a star, the name without its
  ending, the start of it in front of a number, `%20` for a blank, an address in Markdown, and a file that is no text. Not one of those may be in the patch.
- The limit of 9 in 10 holds for the games only. For the others we say the share and why files stay out.

## The audit of the patch that renames files, 3.0.0: what came out

31 December 2026, on an ARM machine with Linux 6.18, Python 3.13, pygame 2.6.1 or what the game asks for, LÖVE 11.5 and Godot 4.7. The program was the one of that evening, before the change that reads the whole repository and not only
the root. Here the two are the same folder.

| | Games | Godot demos | Other programs |
|---|--:|--:|--:|
| started here | 17 of 19 | 36 of 36 | 12 of 12 |
| of these, the run met a renamed file | 12 | 5 | 9 |
| files that the runs reported | 315 | 5 | 44 |
| of these in the patch | 283 | 4 | 19 |
| with another new name than the right one | 0 | 0 | 0 |
| mismatches after `git apply`, apart from what the report had left out | 0 | 0 | 0 |
| files opened before and not afterwards | 0 | 0 | 2 |
| files named by a new text, and in the patch all the same | 0 of 145 | 0 of 4 | 0 of 12 |

- **The games missed the limit.** 283 of 315 is 89.8 in 100, and the rule wants 90. The code from before the audit gives the same 283 of 315 here, so the new search did not cause it. The first time it was 292 of 324, with other files.
  All 32 that stay out do so because of a text that has the name or a part of it. We leave the limit where it is, so 3.0.0 does not come out like this.
- The two files belong to one program that ran into its time limit. Neither was in the patch or in the report, because the run had not come that far. We did not repeat it with more time.
- Godot opens its own copies of pictures and sounds. So the runs met only 5 of 336 renamed files, and this says little about Godot.
- Half of the files in the other programs stay out because the run also used the name on the disk.
- One text of the first try had a search pattern that did not fit its file. That was a mistake in our script, which we corrected before this run.

## A word is not yet the name of a file, 3.0.0: the rule, and what we will measure

Written on 31 December 2026, after the new code had run on the first half of the new games below and before it ran on the second half or on the 19 of the list `games`.

`if kind == "neco"` kept `neco_1.wav` out of the patch, because the name begins with that word. The program can only mean the file by it when something adds the rest. So such a
word no longer counts when all of this holds for the whole repository, comments and documents aside:

- The line puts nothing in front of the word or behind it, the word has no folder, and it is not the whole name without its ending. `"Hero"` still counts for `Hero.png`,
  whatever it stands for.
- A text has the new name in full. So the program gets it from there.
- No text has the ending alone or behind something that is filled in: `".wav"`, `"wav"`, `{n}.wav`, `*.wav`, `%s.wav`. No text has a string that is only the end of the name,
  such as `"_1.wav"`, or puts a piece of the rest together with something else.
- No text looks into folders, as `listdir`, `glob`, `readdir` and the like do. Such a program may pick files by how their names begin.
- Every text could be read. With one over 8 MB the word counts as before.

The other way round, a word that ends in the middle of one of the name did not count before. It does now when the rest stands somewhere: `"BigDoor"` and `"left.png"` for
`BigDoorleft.png`.

We made the rule by thinking about how a program could still get to the file, and looked at the first half of the new games only. 1,248 small programs that build the name in 19
random ways found no gap in it, but the one that the last paragraph closes. 4 of them still get past the search, all with a name of which only one digit is left.

What we will measure:

- New games: GitHub's search by stars on 31 December 2026 for the topics `pygame` (Python) and `love2d` (Lua), not archived, below 60 MB, the first 200 of each. We take all
  that have `main.py` or `main.lua` in the top folder and at least 20 data files, and are not in the list `games`. That gives 43. In the order of their stars every other one is
  for finding the rule and the rest for the measurement. Nobody has looked into those before, only besnoi/arkanoid was started once with the old code to try the script. It ended
  at once because a font is missing.
- The same for the 19 of the list `games`, with the rules of the two measurements above.
- Every data file whose name starts with a letter from A to Z gets that letter in the other case. Each run has 10 seconds for the new games and 20 for the 19. Texts that name
  half of the files in the eight ways are added as before. A name without its ending now also comes in seven forms: in a call, a variable, a list, YAML, JSON, a comparison and
  as a key.
- The limits stay: at least 9 in 10 of the reported files in the patch, in the second half of the new games and in the 19, each for itself. Not one wrong name, not one file in
  the patch that a text needs.

For the rule: mx0c/super-mario-python 5623213, Nearoo/Wario-Land-3 ecd96f3, fmw666/Python 3372ba9, Josephbakulikira/Procedural-Maze-Generator-Algorithms 776a89e,
senkuuuuu/Amadeus 50af721, peler-little-pig/PelerGame 0127d34, youngxhui/PlaneWars 5e19454, Seitoh63/PySpaceInvaders 7c70bd6, kuds/reinforce-tactics 32e475e, a327ex/BYTEPATH
51ee308, rozenmad/Menori 2374dc1, matiasah/shadows 2567484, SimonLarsen/sienna dc36c40, 2bt/gorge 7c0fc0f, Xkeeper0/udping b40d811, jordan4ibanez/Open-Terrarium 7b2f057,
eevee/neon-phase e86f765, fox2d-engine/ScratchLove e7a9913, unternehmen/lonoma cc763a7, betmma/hyperbolic_stg 4d131ae, pk-industries/traces b22ad58, plumino/plumino2 8ca7083.

For the measurement: MaxRohowsky/chrome-dinosaur bc9b27e, ben-ryder/Conqueror-of-Empires 159e641, jeremycryan/Holding-Out bdb824b, MAINMMTTMAIN/Offline-Games 55f1fe7,
woo-chia-wei/traffic-fuzzy-control 8bcdb0b, TomSchimansky/SegwayJump-Game 43b9726, mcgillij/pyDF d63f182, dciets/Arcade-CS-Games c4aff5d, Planimeter/game-engine-2d e8fc46b,
gustavostuff/gooi a56cc1e, SimonLarsen/duckmarines b7bd9d9, L5lua/L5 37daf9c, besnoi/fruit-crush 2847170, MadeinTaly/gen1recomp-gen3-boxes 0da2598, eevee/fox-flux 059bf95,
besnoi/arkanoid 54ff386, andmatand/anput 6716d31, gradualgames/lynnslegacy 0e39aba, Drauthius/a-village-in-the-sky 0d18eeb, tredfern/terminus 69f7313, PhoenixAran/LoveOracle
69e92d9.

## A word is not yet the name of a file, 3.0.0: what came out

31 December 2026 and 1 January 2027, on an x86 machine with Linux 6.18, Python 3.13, pygame 2.6.1 or what the game asks for, and LÖVE 11.5.

**The first try on the new games failed on both limits.** 281 of 364 files were in the patch, 77 in 100, and one of them was needed by a text: `load("E")` for `E.png`. The search left out
every string of one letter, before this rule as well. We changed three things and ran the same games again, so for these numbers they are no longer new games:

- A string of one letter counts when it is the whole name without its ending.
- The words for looking into folders were too loose. `glob` was found in `global` and `walk` in the walk of a hero.
- One letter that a program glues to something, such as `text .. 'S'`, counted as a part of every name with that letter. Now a part has to begin and end where a word does, or has to be longer
  and stand at one end of what is left of the name.

| | New games, for the rule | New games, for the measurement | The 19 of the list `games` |
|---|--:|--:|--:|
| games | 22 | 21 | 19 |
| of these, the run met a renamed file | 15 | 13 | 13 |
| files that the runs reported | 381 | 364 | 327 |
| of these in the patch before the rule | 357 | not tried | 295 |
| in the patch now | 363 | 299 | 296 |
| with another new name than the right one | 0 | 0 | 0 |
| mismatches after `git apply`, apart from what the report had left out | 0 | 0 | 0 |
| files opened before and not afterwards | 0 | 0 | 0 |
| files named by a new text, and in the patch all the same | 0 of 184 | 0 of 153 | 0 of 152 |

- 296 of 327 is 90.5 in 100. Here the old code gets 295 and so 90.2, a little more than on the ARM machine, because other games started. So this list does not show what the rule is worth. 299 of 364 is 82.1, so there **the limit of 90 is still missed**. 41 of the 65 files that stay out belong to one game. It says `class('Golem')` and also puts `n .. '.png'` together, so nobody can
  tell from the text that `Golem.png` is not meant.
- The limit was our own measure of how useful the patch is. A file that stays out harms nobody, and the report says why it does. So it no longer holds up the release, and the share is on the list for 3.1.
- One game picks its pictures by chance, so in two of the rounds it opened others than before. In the last one it did not.
- Random programs again with the final code: none of 2,488 found a gap. 600 folders with junk in their texts gave no error under address and undefined-behaviour checks.
- Not tried with this rule: Godot, programs that are no games, Windows and ARM. There our own tests run.

## What the audit after 3.1.0 found, 3.2.0

1 January 2027, on an x86 machine with Linux 6.18. This time we wrote 84 single lines and looked at what `--read` says about each. Ten answers were wrong, for the reasons in the changelog. The tests for them failed before the change.

- `--read` on 31 packages from PyPI and npm gives the same findings as 3.0.0. So these mistakes are rare, and the fixes bring no false alarm there.
- In eight of the packages we gave up to 400 files another first letter. `git apply` took every patch, nothing but the case of letters changed, and a second `--read` found nothing left.
- Our reading of `.gitignore` and `.gitattributes` was compared with git in 1,000 random repositories, 20,000 names. There was no difference, apart from folders that git ignores as a whole. Those are the same for the old name and the new one.
- 800 more folders with random texts ran under AddressSanitizer and UBSan without a finding.

## What the last audit found, 3.1.0

1 January 2027, on an x86 machine with Linux 6.18. We read all of the source once, and tried what looked doubtful with the program of 3.0.0. Each fault has a test that failed before the change.

- `--json` knew an older report by its first line alone, `{` and then `"version": `. Other programs start their settings like that, with the same two blanks: `tasks.json` of VS Code does. Whoever gave such a file by mistake lost it.
- `--json old.json --patch game.py` was refused because of `game.py`, but `old.json` was empty by then.
- We wrote a name in 145 ways that languages and tools have for putting one together, and let 3.0.0 rename the file. In 33 of them the text may need the old name and the file was renamed all the same. The changelog has them.
  The new reading comes on top of the old one and takes nothing away, so it can only keep more files out.
- The rest is in the changelog.

Afterwards:

| | 3.0.0 | 3.1.0 |
|---|--:|--:|
| `--read` on 15 packages from PyPI and npm, 14,700 texts | | the same report and patch |
| Files of pygame-ce in the renaming patch | 74 of 114 | 74 of 114 |
| arcade | 100 of 120 | 100 of 120 |
| Django | 28 of 59 | 28 of 59 |
| Bokeh | 3 of 7 | 2 of 7 |
| Kivy | 73 of 120 | 68 of 120 |

No file got a wrong name. For the last five we gave pictures, sounds and data files another first letter, and a small script asked for all of them under the old name. The games of 3.0.0 were not measured again, so its numbers may be a little too high for 3.1.0.
2,000 folders with random texts ran under AddressSanitizer and UBSan, each with `--read` and with a run. Nothing was found, and git took every patch of `--read`.

## What the audit of the patch that renames files found, 3.0.0

31 December 2026. The question was always the same: can the patch take a name away from somebody who still needs it, or make git refuse everything? Each of these had a test that failed first.

First round, with 35 small projects made by hand. In 29 of them a file got its new name although a text still needed the old one, or git refused the patch:

- The search knew `'Drop_' + n` and `Drop_{n}.ogg`, but not `{folder}/Drop_{n}.ogg`, `Drop_*.ogg`, `Drop_\d+`, `'Level' + n` for `Level1.png`, `P{n}.png`, `name + '_Big.png'` or `name + '.PNG'`.
- It did not know other ways to write a letter: `my%20Photo.png`, `&amp;`, `\u00e9`, `my\ Photo.png` in a shell script.
- `/\/*$/` and `` `img/*` `` in JavaScript opened a comment that never ended, so nothing behind it counted. `--read` had the first of the two as well.
- Pictures in reStructuredText, AsciiDoc and Markdown with the address at the end of the text, `\includegraphics{Hero}`, and names in files that are no text, such as a scene of Blender or a finished program.
- A folder that is a link: git refuses the whole patch when a name goes through one, and a file that was used by its right name through the link counted as not used.

Second round:

- `*.PNG filter=lfs` with `hero.PNG` on the disk. `git apply` wrote the small text of Git LFS to `hero.png` in place of the picture. This was the only one that changed what is in a file.
- `*.png` in `.gitignore` with `Hero.PNG` in the repository. After the rename the file would be missing from the next commit. Our reading of `.gitignore` gave the same answer as `git check-ignore` for 21,247 names in 2,100 random repositories.
- Both of these looked right on Windows, where git takes `*.PNG` for `hero.png` as well. On the next machine with Linux it does not. The tests on `windows-2025` showed it, and now letters count there too.
- `%s%s` was read as a variable of Windows. A script that puts names together in random ways and asks whether the search sees it found this. Of its 4,000 cases 418 were missed at first, and 25 to 36 in the end, by seed. In those that we read, the
  text also fits the new name, only one letter is written there, or the part begins in the middle of a word.
- With `--root` the texts next to the root were not read. Now the whole repository is, unless its index has no file of the root, because some keep their home folder in one.

1,600 random projects with odd names, links, attributes and settings, 400 of them with address and undefined-behaviour checks: git took every patch and no content changed. 11,000 folders with junk in 12 texts each gave no error under the
same checks. 1,500 texts and 400 wrong names take 18 seconds instead of 66, and 20,000 wrong names in one folder 3.

There was no round without a finding yet. Two in a row are needed before a release.

Still not seen: a name of which a text has only one or two letters without a sign that something is added, names in archives and in files over 8 MB that are no text, and a program outside the repository.

## `--patch` on real projects, 2.0.0: what we will measure

Written before the code ran on any project.

- Projects: the 19 games of the list `games` in `tests/healthy.sh` and the 64 projects of `tests/read.sh`, at the commits named there. Only downloaded, nothing of them is started.
- As they are: `--read --patch` on every project. If there is a patch, `git apply` has to take it.
- Renamed files: a script that uses nothing of our code gives every picture, sound, font, model and data file whose name some text has another first letter on the disk. In a second round it
  gives folders another first letter instead. Then `--read --patch`, `git apply`, and `--read` again.
- After `git apply`, every place that the report called corrected has to be right, and the second `--read` may only show what the first one had said is not in the patch.
- The script compares every file byte by byte with the one before. Sizes stay the same, every byte that differs is a letter in its other case, and it belongs to the name of something that
  was renamed or that was already reported without our renaming. One other difference and `--patch` does not come out.
- At least 9 in 10 of the reported mismatches have to be in the patch. What is left out has to say why.
- Hard texts, made by hand: Windows and mixed line ends, UTF-16 in both byte orders, UTF-8 with a mark at the start, no line end at the end, one very long line, spaces, quotes, letters outside A to Z
  and control characters in the name of the text file, a project in a folder of a repository and one in no repository, and `core.autocrlf` switched on.

## `--patch` on real projects: what came out

| Round | Projects | Renamed | Mismatches | Lines | In the patch | Files changed |
|---|--:|--:|--:|--:|--:|--:|
| as they are | 83 | 0 | 18 | 34 | 34 | 21 |
| files with another first letter | 83 | 2,472 | 2,139 | 3,421 | 3,418 | 908 |
| folders with another first letter | 83 | 2,225 | 5,852 | 10,934 | 10,932 | 2,132 |

- `git apply` took every patch. No size changed, every other byte is a letter in its other case, and all of them belong to a renamed name or to one that was wrong before.
- The five lines that are left out fit two files that are spelled differently. The report says so. The second `--read` showed these and nothing else.
- The same three rounds on the ten Gradle projects of the list `games`, which the rule did not ask for, left nothing out.
- The patch says what `--read` believes. Where `--read` has a false alarm, the correction is wrong too, so read the patch. We did not build or start the projects afterwards.
- The findings of `--read` on all 93 projects are the same as those of 1.0.0, letter for letter.

Hard texts: all kinds of the rule passed, except where git itself changes more:

- `core.autocrlf=true` or an attribute `eol=crlf`: git writes Windows line ends into a changed file that had others, as it does on every checkout.
- `apply.whitespace=fix` or `error`: blanks at the end of a corrected line are cut or refused. So the command that we print has `--whitespace=nowarn`.
- An attribute `working-tree-encoding`: git turns the file into UTF-8 before it compares, and the patch does not fit. Nothing is changed then.
- `git apply` writes a changed file anew. The executable bit stays, `0600` and `0444` become the usual rights.

760 random projects with 40 hard files each, 194,093 corrections: git took every patch, only letters had changed, the second `--read` was quiet. 60 more with address and undefined-behaviour
checks, 15,218 corrections: no error.

Decisions:

- The patch has no `diff --git` lines. With them git reads the names from the top of the repository, and in a subfolder it skips what does not fit without a word and says that all is well.
  Without them it counts from the folder where it is started. `-p1` keeps it from guessing how many folders to drop.
- An existing empty file is not replaced, unlike with `--json`, because an empty `__init__.py` is part of a project. A link is not followed either.
- When nothing is to be corrected the file is still written, with its first line only. An older patch would otherwise stay and look like a new one.

### Added after the measurement

- The report says what the settings of git will do. We read `.git/config`, the settings of the user and of the machine, and every `.gitattributes`, and start no git. We compared the warning with what `git apply` did in 252 combinations
  of setting, attribute, folder and line end, and it was the same in all. The patterns in there were too simple, see the audit below.
- `@assets/Hero.png` stands for `Hero.png` somewhere, because only the build tool knows the folder. `avares://` of Avalonia names a library and then the way.
- `pack://` of WPF is left alone on purpose. WPF finds its resources in any case and runs on Windows only.
- A `.txt` line counts as running text when a stretch between commas has four words or more and does not end like a file name. That turns the false alarm of the fourth group into a note where the line has such a stretch.
- The findings on the 93 projects as they are stayed the same. With renamed files there are 31 more mismatches in 57 more lines, all behind aliases or in lists for pip, and all were corrected.

## Linux on ARM, 3.0.0

Written and tested on 31 December 2026 on an ARM machine (Cortex-A78, Linux 6.18, 4 KB pages) and on GitHub's `ubuntu-24.04-arm`.

- What differs from x86: ARM never had the old calls such as `open`, `stat` and `rename`, a call has its number in `x8` and its arguments in `x0` to `x5`, and a program may keep a mark of its own in the top byte of a pointer.
  Everything else in the watcher is the same.
- All tests pass there, with notifications and with the slower way for old kernels, for programs with and without shared libraries. So do the steps of the workflow for Linux: Alpine 3.25, a disk that ignores
  case, our own build, `tests/harmless.sh` and the action. The step with a running Gradle daemon is left out, because that machine has no Gradle.
- 32-bit ARM programs: neither machine can start one. The test has a small program for it, which works in an emulator, but we have not seen the tool meet one.
- Not tried: a Raspberry Pi itself, kernels with 16 or 64 KB pages, Asahi Linux, Android, and the lists of healthy projects apart from the games.

A test counted on 300 short-lived programs to ask fast enough. On a slow machine some were killed before their first question, so it failed once on x86 with 270 questions. Now each asks at least once.

## What the audit of `--patch` found, 2.0.0

On 31 December 2026, before the release. It looked at the code that reads the settings of git, because the 252 combinations above were all made by hand. Now random ones ran against git 2.43 itself.

| Compared with git | Cases | Different before | Different now |
|---|--:|--:|--:|
| attributes, with `git check-attr -a` | 6,000 repositories | not measured | 0 |
| settings, with `git config --list` | 10,000 files, of which git accepts 4,364 | not measured | 0 |
| the whole tool and then `git apply` | 400 projects | 87 | 0 |
| the same with more seeds | 5,700 projects | not run | 0 |

What was wrong, each with a test that failed before:

- Git refused the whole patch because of a file behind a filter such as Git LFS, or behind an encoding given by a pattern with `[Cc]`, by a macro or by a name in quotes. Those files are left out now.
- `src/*.txt` also counted for `src/deep/a.txt`, and `UTF8` without a hyphen for an encoding of its own. Names were left out that could have been in the patch.
- `ident` rewrites `$Id$` when git writes the file. Such files are left out as well.
- The warning about line ends was missing with `[include]`, `core.attributesFile`, in worktrees and submodules, with the old attribute `crlf`, and on Windows without `core.eol`, where git takes Windows ends. It came
  for nothing with `core.autocrlf=input` next to `core.eol=crlf`.
- When a file has some Windows ends and no line of the patch shows one, git turns them into Unix ends. Nothing warned of that.
- An empty folder `.git` counted for a repository. Git passes it by.

3,000 projects with junk in 20 files each, UTF-16 with odd bytes included, went through a build with address and undefined-behaviour checks: no error, git took every patch, only letters had changed. A pattern with 900 stars costs no time.

Still not followed: `[includeIf]`, `config.worktree`, the variables `GIT_DIR` and `GIT_CONFIG_COUNT`, and a `.gitattributes` that is only in the index. On `windows-2025` only the tests ran, not the random projects.

## What the audits for 0.3.21 found

There were four, each with a build of its own. The last one comes first here. The fourth build is what came out as 0.3.21.

### Fourth audit

A last look for harm, on Ubuntu 24.04 and on GitHub's machines. The changelog has what we changed. What we tried:

- A small project with links out of its folder, run with and without the tool, with each option, and through the steps of the action. Names, contents, rights and time
  stamps in the project, the home folder and the folder for temporary files stayed the same, and so did what the program printed. The action leaves its build,
  a log and a script in the runner's folder for temporary files. `tests/harmless.sh` repeats this without the action, on Windows as well.
- A project that a plain user cannot write to, `--json` on files that exist, on a folder, through links and on a file of 300 MB: refused with code 2, and nothing changed.
- SIGINT, SIGTERM, SIGHUP and `kill -9`: no process stays. After the last two the file for `--json` is empty.
- What the tool itself does on Linux: it starts the command and nothing else, connects to nothing, and writes no file but the report. For a program that connects
  to this machine it binds a socket for a moment to learn whether the address is ours.
- 100,000 wrong names in one run took 4 seconds and 136 MB, a million missing ones 11 seconds and less than 40 MB. Paths of 5,000 letters, folders 15 deep with names of 250,
  patterns with 60 stars, 5,000 options, 300 processes at once and broken UTF-8: no crash and no endless loop.
- Names, options and inputs with line breaks, `::error::`, quotes and `$(...)`: nothing ran and nothing became a command for GitHub.

The seven known bugs with the fourth build: the counts of the table at the top.

Not tried in the fourth audit: `--keep-going` on games and the lists of healthy projects, since only the start of a run changed. For the rest see the third audit.

### Third audit

We ran what the second audit had left out, on Ubuntu 24.04 with Linux 6.18. It found two mistakes. Both checks failed before the fix.

- NuGet asks for its current folder and then for the same path in small letters. We knew that check only from projects whose path has three or more capital
  letters in front of them. In `/home/me/MyApp`, or in `src/MyApp` below a path in small letters, it was a mismatch, so every `dotnet build` there ended with
  code 1. Our Linux runs had few .NET projects, because most of the setups failed for want of .NET. This time .NET 8 and 10 were there. sourcegit had been quiet on
  Linux with 0.3.3, and we did not find out why. A check in `test_cli` makes the same two requests.
- `src/watch_linux.cpp` used a type that only glibc has, so it did not compile on Alpine. `linux.yml` builds it there now and lets it find a wrong name.

The five lists, with the second build and the time limits of `tests/healthy.sh`:

| List | Ran | Setup failed | Requests inside | Mismatches | Notes |
|---|--:|--:|--:|--:|--:|
| `ruby` | 3 | 0 | 201,963 | 0 | 3 |
| `sockets` | 8 | 1 | 254,269 | 0 | 0 |
| `extra` | 8 | 0 | 1,090,916 | 2 | 7 |
| `next` | 22 | 8 | 2,453,581 | 0 | 11 |
| `asan` | 7 | 3 | 607,578 | 1 | 0 |
| together | 48 | 12 | 4,608,307 | 3 | 21 |

15 of the 48 ended with an error of their own. We ran nine of these again, with and without the tool: seven ended with an error both times, and scientist and
broadcast-channel, whose tests depend on the time, passed both times.

- sourcegit had the two false mismatches of NuGet. With the third build they are notes.
- espeak-ng asks for a voice `annie` when the file is `Annie`, and then finds it in its list of voices. That was a note in 0.3.11. It is a mismatch
  since the rules for such checks got stricter, and the name is wrong, so we left it.
- The setups failed for want of another version of Node, Ruby, Java or .NET, because the command does not fit the project, or because our machine was too small
  for the build.

The 15 games of "`--keep-going` on games", with the second build, new copies and another choice of files: 412 of 412 renamed files were reported, nothing else, no note, and all 15
printed the same as with the right names. Without `--keep-going` each game had one or two mismatches and then stopped asking for the others.

The seven known bugs with the third build: the counts of the table at the top.

Alpine 3.25, in a chroot on the same machine: the static program for Ubuntu and our own build with musl both find a wrong name, with and without
`--keep-going`. `test_core` passes there. Four of the 278 checks of `test_cli` fail, because of what they expect from the system: musl calls `open` where glibc calls
`openat`, and BusyBox has its own `rm` and does not run under the name `shell`.

What stays: with `TMPDIR` inside the project, NuGet's check of its own `NuGetScratch...` folder is still a mismatch.

Not tried in the third audit: a real kernel before 5.19, Windows other than GitHub's windows-2025, Alpine on a machine of its own, and the lists on Windows.

### Second audit

First what the first audit had left out.

- The seven known bugs, with the second build, and with the first build also by the slower method for old kernels: the counts of the table at the top.
- Windows, one run with the release files of the first build and 60 seconds for each project: python-dotenv, tenacity, jc, pdm, i18next, react-cosmos, node-glob,
  jsoncpp, sourcegit, CAP, dlss-swapper, php-code-coverage, cakephp, gorush, alertmanager, traccar, PeerBanHelper, PyShooter and Pack. All 19 count:
  2,979,545 requests, 2,455,366 of them inside the projects, 0 mismatches and 829 notes with the same reasons as before. Five ended with an error of their own.
- Linux, the lists `picked`, `systems`, `games`, `names` and `inside` with 60 seconds for each project, the first with the first build and the others with the second build
  before its last fix, which only refuses to start. 82 projects count: 10,184,237 requests, 2,296,478 of them inside the projects, 0 mismatches and 16 notes.
  28 ended with an error of their own. 26 setups failed, most for want of .NET, another Java, or a file that could not be downloaded.

Then we looked at how the tool itself is started. This found three mistakes, all on Linux. Each has a test that failed before the fix.

- `server & exec rspathcase -- ./test`: the shell becomes the tool, and the server is its child. The tool waited until it had no child left, so it
  waited for the server, and `--time-limit` did not end that. `bash -c` does the same without `exec` when the tool is its last command. With
  `--json >(cat)` both waited for each other for good. Now the run is over when no watched process is left, and what the shell started goes on.
- The time limit lives on SIGALRM. A signal that is blocked stays blocked through `exec`, and then a program that waited could go on past its limit. The
  tool opens SIGALRM and SIGTERM for itself now. The program still gets what the caller had set.
- After `unshare -pf` without `--mount-proc`, or `bwrap --unshare-pid` with the old `/proc`, a number means one process for the kernel and another one in
  `/proc`. The tool read the folders of strangers, saw nothing in the project and ended with code 0. `--keep-going` writes names through
  `/proc/PID/mem`, so it could also have written into a stranger. We have not seen that happen. The tool stops with code 2 now. GitHub's machine does
  not let our test make such a namespace, so it ran only on ours.

What came out clean: SIGCHLD and SIGTERM ignored by the caller, standard input and output closed, 16 open files at most, a `--json` file that may not grow, a stopped child of
the shell, the tool as process 1 of a namespace with its own `/proc`, and `--json` on a link, a folder, a pipe, `/dev/null` and a foreign JSON file.

Not tried in the second audit: the renamed files in games, the lists `sockets`, `asan`, `next`, `extra` and `ruby`, Alpine, a real kernel before 5.19, Windows other
than GitHub's windows-2025.

### First audit

The first one looked for harm to the user's files and computer. It found four things. The first three have a test that failed before the change, and the
first two went into 0.3.20.

- `--keep-going` wrote the real name into memory that belonged to a file of the user. "Decisions" has the numbers.
- On Windows an argument with `&` started a second command when the program was a script.
- `rspathcase --json ./game --level 2`, with the file forgotten, wrote the report over the game. Now `--json` replaces an empty file or an older report only.
- `tests/healthy.sh` deleted a folder `flask` in the folder that it was given, whoever had made it. It wants a new folder now, or one of its own.

What came out clean, on Ubuntu 24.04 with Linux 6.8 in an emulated machine:

- Names of 4095 letters, broken UTF-8, line breaks, terminal codes and `::error::` in names: no crash, valid JSON, and none of it reached the terminal.
- No project folder, a file instead of one, a deleted current folder, a full disk under `--json`, no command, a command that is a folder: exit code 2 and a reason.
- A program that maps its list of names, killed with the tool at 25 random moments: the list and its time stamp stayed the same.
- 48,000 random runs of 60 requests each through the judging and the reports, built with AddressSanitizer and UndefinedBehaviorSanitizer: nothing.

The second one compared runs with and without the tool, and read the parts of the source that the first had left out. It found no mistake in the program. One
sentence of the changelog had no test, the one about an argument with a line break, and has one now.

- 22 everyday commands on Linux, such as tar, rsync, zip, sed, find, sockets, pipes, job control and `git mv`: the same output and the same files.
- 118 random runs of one git command, half of them with `--keep-going`: none went differently.
- The list `first` of `tests/healthy.sh` on GitHub's Windows machine: 13 projects, 247,194 requests inside them, 0 mismatches. flask is missing, because pip
  could not install it there. On Linux click, jinja and zlib: 16,077 requests, 0 mismatches.

The third one looked at the ends of a run. Nothing came out: the tool inside itself, four runs at once, a folder of 60,000 files, SIGTERM and SIGHUP for the tool,
a program that ignores SIGTERM, one that goes on in the background, a full disk, `--root /` and the tool run by root. No process was left behind.

Not tried in the first audit: the long lists of healthy projects, the games and the seven known bugs, a kernel before 5.19, Windows other than GitHub's windows-2025.

Two checks of `test_cli` fail in the emulated machine, because it is about twenty times slower than a real one. They pass on GitHub's.

## What the audit for 0.3.20 found

Three commands that 0.3.19 still reported, although nothing goes wrong on Linux. Each has a test that failed before the change.

- `git restore --source=low --staged --worktree .` and `hg mv File.txt file.txt` make the new name first and delete the old one later. For Git, Mercurial
  and Subversion this is a note when the same process deletes the old name and it is gone afterwards. If the old folder keeps a file of yours, the two folders
  stay a mismatch.
- Other programs get no such note. On Windows `File.txt` and `file.txt` are one file, so a program that writes the one and deletes the other loses what it
  wrote. That is a real difference between the two systems.
- With `checkout.workers` one process of Git checks the name and one that it starts makes the file. The note now counts both, but only when both are Git and
  the one started the other. A Git that asked for a wrong name earlier in the same run stays a mismatch.

The 65 git commands and the 19 of Mercurial and Subversion from 0.3.19 again: none went differently with the tool. The reports of 0.3.19 and 0.3.20 differ in
these commands only. 1400 new random runs of one git command, half of them with `checkout.workers`: none went differently, with and without `--keep-going`.
In 53 of them 0.3.20 reports fewer mismatches. In 52 only the new name was left. In one, a rebase that stopped at a conflict left both names, and the
report still has them as a second file.

54 more commands of Mercurial, such as backout, graft, rebase, shelve, histedit and its patch queues. Two false alarms came out, and both are notes now:

- `hg qpush` makes `dir/sub` while there is only `Dir`, sees that it cannot, makes `dir` and tries again. When 1500 files move into folders with other
  letters, `hg update` does the same.
- `hg backout` asks at the end for the names that it deleted itself.

`hg histedit` without a list of what to do asks whether two folders and a file with the new letters are there, and then stops. That stays a mismatch: a check
that leads to nothing looks like a check for a wrong name.

The random runs showed a real mistake that 0.3.19 hid. A program that changes the letters of a folder and then makes the old one again has two
folders in the end, and that was a note. It is a mismatch now. We added a rule to the random runs: a pair of names that is there in the end and was not there
before must be in the report. 2000 runs left 325 such pairs, and all of them are.

The new conditions, broken on purpose in 25 ways: the tests notice all of them now, many only since we wrote a test for them. One condition turned out to do
nothing and is gone.

Mercurial shares a large update between several processes. In a project of 3000 files, `hg update` to a commit in which each name starts with a small letter
gave 3001 mismatches with 0.3.19. 3000 of them are the case of `checkout.workers` again. The last one was for the project folder itself: Mercurial asks for `R`
to learn whether the disk ignores case, and our rule wanted three letters. All are notes now, and only for a check of the folder's own name by Mercurial,
Git or Subversion.

35 everyday commands that change the letters of a name, alone and with the tool: `mv`, `cp` and `rm`, `ln`, `install`, rsync, patch, tar, unzip, sed, make,
loops in bash, and the same in Python, Node, Perl and Ruby. Three have a real mistake in them, and it was reported. A plain rename was never a mismatch.

- Copying to the new name and deleting the old one stays a mismatch: `cp` and `rm`, `ln` and `rm`, `install` and `rm`, `rsync --delete-after`, `patch` and
  the like. On Windows both names are the same file.
- `[ -e file.txt ] || mv File.txt file.txt` in bash is reported although nothing goes wrong on Linux. The shell checks the name and `mv` makes it. We leave that:
  a script that looks for a wrong name early on and renames the file later would get the same note, and there the check was a mistake.
- With `--keep-going` six of them ended differently, all of them because they look first whether the new name is there and hear yes, as they would on Windows.

The seven known bugs gave the same counts, both ways. Under Wine `test_core` passed, and in `test_cli` the same five checks
fail as with 0.3.19. On GitHub's windows-2025 and ubuntu-24.04 all tests passed on 31 December.

## What the audit for 0.3.19 found

`--keep-going` and Git. A branch with `file.txt` instead of `File.txt` could not be checked out, because Git asks whether the new name is free and got the
old file. We ran 65 git commands around such branches three times, alone, with the tool and with `--keep-going`, and compared the exit code, the text, the
files, the index and the history.

- 0.3.18 without `--keep-going` changed nothing. With it 44 of the 65 went differently, and not only checkouts. `git add new.txt` for a file `New.txt` put
  the wrong name into the index instead of stopping. `git add -A` after a rename outside of Git left both names there.
- A rule for checks before a checkout would have left the others. Git is made to keep names, so now it hears the truth about all of them, and all 65 are
  the same. The report is the one of a run without `--keep-going`.
- 400 random runs, each one git command on branches with random changes of letters: 155 went differently with 0.3.18, and none now.
- Mercurial and Subversion had the same trouble with `hg mv`, `hg add`, `svn mv` and `svn add`. 11 commands of the one and 8 of the other are the same now.
- Programs that Git starts, such as hooks, still get help.

What stayed until 0.3.20: three commands are fine on Linux and were reported, with and without `--keep-going`. `git restore --source=low --staged --worktree .` makes the new
folder before the old one is gone. With `checkout.workers` one process of Git checks the name and another one makes the file. `hg mv File.txt file.txt`
makes the new file first.

The parts of 0.3.18 in the Windows source, broken on purpose under Wine: whether a program lies in the project, and which thread is the main one. The
tests noticed six of eight. One needed a check in a thread of its own, and has a test now. The other needs a second way to the project, which Wine does not
have. Its test ran on GitHub's Windows machine for the first time with 0.3.20 and passed. We have not broken the source there to see it fail.

The seven known bugs gave the same counts, both ways.

## What the audit for 0.3.18 found

We went through every reason for a note and asked which real mistake it could hide. For each we wrote a small program with that mistake. Three of them ended with
"no mismatch" and code 0. The tests for them failed first.

- "Only checked, and the program uses the real name too." A game loads every file of a folder, and then the level file asks whether `Door.png` is there. On Linux the
  door is missing. Jekyll does the same with a folder `_Posts`: it reads the project and looks for `_posts`, and the site has no posts. The
  rule was made for Mercurial, which asks for `.HG` after `.hg`, so it now wants every letter turned. In all earlier runs on Windows whose summary we still
  have, and in 41 projects on Linux today with a build that says more about its notes, nothing else had needed it.
- "Found in another folder", on Linux. We cannot tell every search from a game that goes on, but some. We tried this rule: the search is over when the main
  thread reads another file of the project. It is wrong for Node. That remembers where it found a `package.json` and comes to the next one much later. So
  the rule holds only for pictures, sounds, fonts, models and shaders. Compilers and Node do not search for those in several folders.
- "The program rewrites whole paths in one case", on Windows. In the earlier runs only python.exe, cl.exe, link.exe and MSBuild.exe had this note. For these
  it stays, for Python only with its modules when the user typed the folder in small letters. A program in the project has to
  spell its own paths right.
- The other reasons stay. What they can still hide is in the README.

Git needed a new note. `git checkout` of a branch with `file.txt` looks whether that name is free while `File.txt` is still there, and so does `git mv Dir dir` for each file.
A check counts as harmless when the same program then makes the file. If the old one stays, it is a second file and a mismatch.
With `--keep-going` such a checkout still stops, because Git hears that the new name is taken. That was so before, and 0.3.19 ended it.

To see whether the rules make false alarms, we set traps. In 27 projects on Linux we looked up which names a program misses in one folder and finds in
another, and put an empty file there with one letter changed, 6,688 in all. A compiler that searches for `config.h` now passes a `Config.h`.

| | Mismatches | Notes |
|---|--:|--:|
| 0.3.17 | 633 | 5,917 |
| 0.3.18 | 687 | 5,863 |

Many of the 633 are right. Python checks for `__init__.py`, and Windows would take our `__Init__.py`. So are most of the 54 new ones, for the same reason. In the
others Node, tsc and go look for many files at once, and there 0.3.17 does not agree with itself in two runs either. No search of a compiler
became a mismatch.

Random runs, compared with the two versions before. Each has 40 opens, checks, new files, folders, deletions and renames, some under the name of Git or debhelper:

| | Runs | Findings | 0.3.16 and 0.3.17 differ in | 0.3.17 and 0.3.18 differ in |
|---|--:|--:|---|---|
| Linux, half with `--keep-going` | 1,000 | 13,901 | the new notes for Git and debhelper | the first two rules above |
| Windows program under Wine | 180 | 2,414 | those for Git, and the same name in another folder | the first two rules above |

We changed 27 places in the new rules on purpose. Five went by unnoticed. One of them changes nothing, and there are tests for the other four now.

The seven known bugs gave the same counts, both ways.

## What the audit for 0.3.17 found

We looked for more programs that ask for files they can do without, ran them in small projects with odd names, and watched them with the tool.

- poetry, uv, hatch, flit, maturin, npm, pnpm, yarn, bun, mkdocs, sphinx, jekyll, hugo and `cmake --install` need no new rule. Most of them read the folder. What
  the tool reported there was right: Windows reads a `.NPMRC`, uses a `Content` for hugo and a `Tests` for cargo, and Linux leaves them out without a word.
- The builder of one Python tool checks for a folder `tests` to pack it, and a `Tests` is a mismatch. We left it. The folder is missing from the package on Linux.
- debhelper guesses the build system and looks for `configure` and `CMakeLists.txt`. OpenSSL has a `Configure`, and `dpkg-buildpackage` in its Ubuntu
  source ended with code 1. That is a note now. `debian/Copyright` stays a mismatch, because debhelper leaves it out of the package.
- `git log HEAD`, `git show HEAD` and `git log docs` look whether there is also a file of that name. We had left this alone in 0.3.16, but it is worse than a false
  alarm: with `--keep-going` Git got the file `head` and stopped with "both revision and filename". Now it is a note, and Git hears the truth.
  It has to be a check, before Git reads its index, for a name without an ending. After that it looks for the files in the index, and a wrong name
  among those stays a mismatch.
- On Windows Git itself refuses `git log HEAD` next to a file `head`. There the run ends with code 3 and shows the note.
- Windows: an open under a wrong name was a note when the program opened a file of the same name in another folder afterwards. A compiler searches like
  that on Linux, where the first open fails. On Windows the first open has the file, so there was nothing left to search for. The games below showed
  it: of the numbered pictures of an animation, such as `enemy/Idle/1.png` and then `player/Idle/1.png`, twelve of 39 came out as notes. Only a check
  or the open of a folder can be explained like that on Windows now.
- On Linux the same can happen without `--keep-going` when a game goes on after a missing picture. We cannot tell that from a search. With
  `--keep-going` the program has the file, and all of them are reported.
- We changed 15 places in the two new rules for Git and debhelper on purpose, and the tests noticed all of them.

## What the audit for 0.3.16 found

We looked for more programs that try several spellings, ran them under strace in small projects, and then under the tool.

- doxygen (`Doxyfile`, `doxyfile`), `docker build` (`Dockerfile`, `dockerfile`), Snakemake (`Snakefile`, `snakefile`), Capistrano (`capfile`,
  `Capfile`) and bmake (`makefile`, `Makefile`) do. just, jam, b2, buildah, Thor, Guard, fastlane, CoffeeScript's cake, plop, webpack and
  invoke do not, or read the folder.
- The old rule took both spellings in both directions. rake tries `rakefile` first, so whoever asks for `Rakefile` when there is a `rakefile`
  did not come from that search. Now the order counts. GNU make reads the folder, so `make -f makefile` with a `Makefile` stays a mismatch.
- `cargo build` checks for `README.md`, `README.txt` and `README`, and setuptools does something like it. A project with `readme.md` got
  exit code 1 for that, although the build is fine. None of our lists had shown it.
- GNU make, bmake and ninja check whether a target is a file. `make test` next to a folder `Test` was a mismatch. A target without an ending
  in its name is a note now. When it is something that make needs, make fails, and the run ends with code 3 and shows the note.
  On Windows make says "'test' is up to date" there and does nothing, so there it is the other way around.
- TeX Live (kpathsea) goes through the folder when a file is missing and takes one that differs only in case. We saw `Part` find `part.tex`
  with latex, pdflatex, xelatex, lualatex and bibtex, but `Chapters/one` did not find `chapters/one.tex`. LaTeX also tries `hero.png` before
  `hero.PNG`. We could not watch TeX itself with the tool, because on our machine it runs in a container. The tests ask for the same names
  under its name.
- Creating `NuGet.Config` next to `nuget.config` was excused by the rule for reading it. It is a second file.
- On GitHub's Windows machine gulp with a `Gulpfile.js`, grunt with a `gruntfile.js`, rake, cargo and make gave these notes and no mismatch.
- We changed 43 places in the rules of 0.3.15 and 0.3.16 on purpose. The tests did not notice nine. Two of these change nothing, and there are
  tests for the other seven now.
- The seven known bugs ran after the release, both ways, and gave the same counts.

## What the audit for 0.3.15 found

- `git mv File.txt file.txt` with `--keep-going` ended with "destination exists". Git looks at the new name first, and we answered that check
  with the old file. `git mv Dir dir` failed in the same way. Now a check gets the true answer when the program asked for the real name right
  before it, and also when the program asks again. A check that comes later is helped as before.
- `git mv Dir dir` was a mismatch without `--keep-going` too: Git opens the old folder afterwards to see whether anything is left. For
  a program that changed the letters of a name itself, a check of the old name is a note now, and so is an open when it is a folder. An
  open of the old name of a file is still a mismatch.
- rake looks for `rakefile` first and for `Rakefile` next. With `--keep-going` it had the file at the first try, and every project with
  a `Rakefile` was reported. We ran SCons, gulp, grunt, jake and task under strace, and each tries two or three spellings like
  that. For these names both spellings are accepted now, and the program hears the truth.
- Linux: does a run end too early when the command ends before the program that it left in the background has asked for anything? No. Five kinds
  of start, 300 runs each, both ways: the finding was there in all 3,000 runs. The kernel makes a new process ours before its parent goes on.
- The test about a process number that goes to another process had stopped working on GitHub's Windows machine, because it waited for each process to
  end. It goes through them fast again, and finds the number there.
- The seven known bugs gave the same counts with 0.3.14 and 0.3.15, both ways.
- 400 random runs with 30 calls each, half of them with `--keep-going`, gave the same mismatches as 0.3.14.

What stays (0.3.19 ended it for Git): `--keep-going` acts like a disk that ignores case. When `File.txt` was renamed to `file.txt` outside of Git, `git status` does
not show the old file as deleted, and `git add -A` then adds the new one next to it. The run reports the name. A tool that tries two spellings and is not on our
list is reported too.

## What the audit for 0.3.14 found

Programs that ask how the disk treats letters. We searched public code on GitHub for checks of a name with its letters turned.

- Most ask for a whole path in capitals, make a file of their own first, or use the real name as well. TypeScript, Vite, a plugin for ESLint
  and Mercurial were run here, and all of them were notes already.
- Some turn the name of a file or folder that was there before and never ask for the real one. That was a mismatch, and is a note now
  in three cases: the name has large and small letters and all of them are turned (`hERO.PNG` for `Hero.png`), the way to the project is
  turned too, or the program uses the folder under its real name.
- `HERO.PNG` for `hero.png` stays a mismatch when nothing else explains it. A game with old data asks like that by mistake.
- `--keep-going` gave the real file to these programs too. Git asks for `.git/CoNfIg`, believed that the disk ignores case, and wrote
  `ignorecase = true` into the new repository. The tests for it failed first.
- 600 random runs with 30 calls each, half of them with `--keep-going`, gave the same mismatches as 0.3.13 apart from these cases.

The Windows source, broken on purpose again under Wine:

| File | Broken versions | Noticed | With the new tests |
|---|--:|--:|--:|
| `watch_windows.cpp` | 80 | 45 | 51 |
| `outside_windows.cpp` | 24 | 9 | 9 |

- The new tests cover quotes in arguments, the reason when a program cannot start, a folder that only the command line or only the
  current folder spells in small letters, and a 32-bit program on GitHub's machine.
- Of the 44 that still go by, most change nothing that can be seen or only the time. Some need what Wine does not have, such as the owner of a
  TCP connection.
- The tests stopped for good in about every third run when two of them ran at a time under Wine. Wine asks a new process itself for
  memory in it, and waits for ever when that process is killed at this moment. The test now lets its processes end by themselves.

A program in the background on Windows. `cmd /c start /b mark.cmd` ran under the tool, and `mark.cmd` writes one line. Without the tool the line
was there in all of 120 runs, with it in 113 of 120. Windows tells a debugger about a new process when that one begins to run. The shell that
started it had ended by then, we saw nobody left and went, and Windows ends the programs of a debugger that goes. The run said "no mismatch"
with code 0. Now we look for such a process before we go. On GitHub's machine, two times 100 runs with each version:

| | The line was there |
|---|--:|
| 0.3.13 | 182 of 200 |
| 0.3.14 | 200 of 200 |

A daemon on Windows, and a program that holds thousands of connections. We expected that a daemon could be missed while we compare them all. It
was not: with 4,000 connections 0.3.13 noticed it in 10 of 10 runs, and so does this version. The comparison is one pass over the table now.

## What the audit for 0.3.13 found

This one was about the tests themselves, the workflows and `CMakeLists.txt`. We broke the source in one place at a time, built it and ran
the tests: a comparison turned around, a condition that is never true, a line left out, a number three times as large.

| Linux | Broken sources that could be built | Noticed by the tests of 0.3.12 | With the new tests |
|---|--:|--:|--:|
| All eight files in `src` that Linux uses | 1,623 | 1,046 | 1,278 |

The new tests check that the text and the JSON of a report are right to the last letter and that the fast way is used where the kernel offers
it. They also cover containers, 32-bit programs, Ctrl+C, `--json` to a full disk, long paths, and daemons with IPv6, with a socket that has no file, or
with a child that does the work. We read the list of the 345 that still go by. Most change nothing that can be seen: a limit that no
test reaches, a larger buffer, a shortcut that only saves time, a rule for Windows. Some are errors that we cannot cause, such as a failed `fork`.

For `watch_windows.cpp` we tried 16 broken versions under Wine, picked at random. The tests noticed 10. The others were a network path, a list that is
cleaned up twice, and limits that differ by one. That is a small sample, and Wine runs fewer of the tests than Windows.

What the new tests and the measurements turned up. The first three had a test that failed first.

- Both systems: a run ended with code 3 when one helper stayed in the background without work and another one worked for a moment and
  came to its end. Everything had been seen. Now only a program that was at work and had to be stopped counts, and the report names it.
  jsoncpp on Windows showed it, and ends with code 0 there now.
- Linux: when the program opens a pipe or connects to a socket, we go through all processes to find who holds the other end. Until that
  was done we did not look at the daemons that we knew already. With 300 processes of 150 open files each, a daemon that worked in
  the project for a tenth of a second was missed in 9 of 10 runs, and the run ended with "no mismatch". Now we look every ten milliseconds.
- The tests failed in a folder with a space in its name, when two of them ran at the same time (`ctest -j`), and when another user had
  run them on the same machine before.
- "Release files" would have put a program with the old number into a release when the number in `CMakeLists.txt` was forgotten. Now it
  stops. We tried the step by hand with both.
- The workflows show on the run page which tests a machine had to leave out. Ours has no IPv6, so its test only ran on GitHub's.
- On Windows for ARM the build stops with one clear line. We have no such machine to try it.

## What the audit for 0.3.12 found

This one was about the report, the options, the action and `tests/healthy.sh`. Each point was shown by a test or a run that failed
first, except where it says otherwise.

- GitHub shows ten marks for a step. With eleven mismatches or more we printed ten and then "n more in the log" as the eleventh, which
  nobody ever saw. Now the tenth says it.
- The table on the run page named the file behind a link and not the link. The report in the log always named both.
- On the run page a `|` got a backslash outside of tables too, where it is shown. We gave 18,000 random texts to cmark-gfm,
  GitHub's own Markdown program. 4,236 came out changed before, none after.
- `?` in `--ignore` took one byte, so `?.png` did not match `é.png`.
- When a daemon was started with the project's name in its command, the report mentions it. That did not work when the name went the
  other way to the project, through a link. And `/home/me/game(2)` counted as `/home/me/game`.
- The action built the tool with the flags the job had set for its own project. With `CXXFLAGS=-m32` or a toolchain for another
  system that cannot work, and with `DESTDIR` the finished program went somewhere else. The last one ended with code 127.
- The action took `keep-going: yes` for false without a word. Now it is an error. An empty `root` is the default.
- `tests/healthy.sh` with a folder of an earlier run measured builds that were done already: 351 requests inside a small project instead
  of 970. With `PLAIN` it deleted the project and measured nothing. When the tool could not start, it could have shown the numbers
  of the run before. A name with a typing mistake was left out silently. We do not know whether an earlier number in this file
  came from such a second run.
- Building for 32 bits stops with one clear line now. We have no machine to show the old one.

## What the audit for 0.3.11 found

Each of these had a test that failed first, except where it says otherwise.

- Linux: a process that is killed in the middle of a call leaves us with a path we cannot read. The report called that a gap and the
  run ended with code 3. 400 children that opened a file until they were killed did it every time. Now we ask the
  kernel whether the call still waits for an answer.
- Linux: with `--keep-going` one thread asks the other to stop the program behind a corrected call. When the program was killed right
  then, nobody was left to answer and the tool waited for ever. The moment is very short. We only saw it after we had made it 0.3 seconds
  longer in a copy of the source, so no test covers it.
- Linux: `/proc/self/cwd/Assets/Hero.png` and names below `/proc/self/fd/3` or `/dev/fd/3` went by. For us "self" is somebody else.
  `--keep-going` corrects them too.
- Linux: `--root /real/game` in a shell that stands in `/link/game` did not know the second way, so `$PWD/Assets/Hero.png` counted as
  outside.
- Linux: `linkat` and `name_to_handle_at` follow a link when they are told to, as `ln -L` does. `openat2` can treat a folder as
  "/", and then `/Hero.png` lies in it.
- Linux: `sendto` with the path of a socket was not compared. The kernel's filter lets every `send` without an address go by, so
  those cost nothing. 200,000 messages with an address took 0.8 to 1.1 seconds instead of 0.2 to 0.3.
- Linux: a daemon that takes single messages (`SOCK_DGRAM`) does not listen, and we looked only for sockets that do. A daemon behind
  a socket that was asked for under a wrong name was missed with `--keep-going`.
- When a daemon ended during the run and one of the program's own processes got its number, the report said that the daemon had worked in
  the project, with code 3. Now the start time has to be the same as well. The test needs root, because only root can choose a number. On
  Windows we changed the same, but no process got the number there under Wine.
- Linux: LeakSanitizer uses ptrace, as we do. A healthy program built with AddressSanitizer ended with code 1 under the tool. We
  put `detect_leaks=0` into `LSAN_OPTIONS`, unless the user wrote something about it there.

1,500 random runs with 40 calls each gave the same reports as 0.3.10, half of them with `--keep-going` and half with the slower method,
with 12,936 findings. 14 projects from `tests/healthy.sh` ran on Linux for up to 60 seconds each: 0 mismatches, 5 notes, 2,355,766
requests, 1,566,826 of them inside the projects. Three stopped with an error of their own.

## What the audit for 0.3.10 found

Each of these had a test that failed first.

- Windows: names that are missing under every spelling are kept in a list, and a program that starts later gets a copy. When the run
  made a file of that name in another case, the programs that were running learned it, but the name stayed in the list. So one
  program looked for `New.dat`, a second one made `new.dat`, and a third one opened `New.dat` without a finding. We compared random
  runs under Wine, each with four programs one after the other, with a build that remembers nothing. 0.3.9 had this mistake in one of
  40. The new version gave the same reports in all 80, with 1,255 findings.
- Windows: a search gives the handle of its folder, and we took the letters of the folder from the last request of that thread that
  had stopped. The open right before the search may have gone by without a stop, so a wrong name could get the excuse of an older path
  in small letters. Now only the open right before it counts.
- A link with a whole path that goes to the project by another way, such as a drive made with `subst` or a link to the folder, was
  not followed to its end.
- Linux: the kernel opens the program in the first line of a script itself. `#!tools/Shell` for `tools/shell` ended with code 3 or 0
  and without a finding. Now we read that line when the script starts, up to four scripts deep.
- Linux: `bind` and `connect` with the path of a socket count as requests, with `--keep-going` as well.
- Linux: `chown` through `fchownat` was taken for a call about the link itself.
- Linux: a name that differs only in the ending of .com, .exe, .bat or .cmd was a note there too. Nobody adds such an ending there, so
  the program has it wrong.
- With `--keep-going`, a file that the program got under a note took away the explanation of an earlier miss.
- A daemon that the program reaches at the machine's own address was not noticed, because we looked only for 127.0.0.1. On Linux we
  try to bind a socket of our own to the address, which works only when it belongs to this machine. On Windows both ends of such a
  connection have the same address.
- Linux: a pipe made with `mkfifo` was not noticed either. When the program opens one, we look for the process that has it open. Most
  daemons hang in `open` until a client comes, and then they have nothing open that we could see. So we remember who hangs there and
  how often it slept, and whoever is awake afterwards was reached.

Windows may give the number of the command to another process once the command has ended, and the exit code of that one would then
have been taken for the command's. We could not provoke it with 400 short processes, but only the first end counts now.

600 random runs on Linux gave the same reports as 0.3.9, with 8,043 findings. 16 projects from `tests/healthy.sh` ran there: 0
mismatches, 5 notes, 2,330,212 requests, 526,986 of them inside the projects. Four stopped with an
error of their own. On GitHub's Windows machine express, i18next, pdm, python-dotenv, tenacity and jc ran for up to 45 seconds each:
0 mismatches, 695 notes, 176,773 requests, 102,033 of them inside. Two stopped with an error of their own there.

The seven known bugs ran with it after the release, both ways, and gave the same counts.

## What the audit for 0.3.9 found

Each of these had a test that failed first, except the last one.

- Windows follows a link inside the kernel, whatever letters its target is written in. We had that among the limits, but the
  listing of a folder says which names are links, and a link can be read. So `Assets/link.png` that leads to `Hero.png` is reported
  when the file is `hero.png`. On GitHub's machine 0.3.8 failed the four new checks. Calls that ask about the link itself do not
  count, and neither do junctions, because Linux has none.
- Linux: the table of sockets was split at spaces, so a daemon with its socket in `my game/` was never noticed and the run ended with
  code 0. The same happened when the program went to the socket by a relative path or through a link, such as `/var/run`.
- Linux: `--keep-going` gave no help for `../game/Assets/Hero.png` from a folder outside the project.
- Linux: `open_tree` and `file_getattr` follow links. We treated them as if they did not.
- `--ignore "./Assets/*"` ignored nothing.
- The action looked for the program where one kind of build puts it. With `CMAKE_GENERATOR` set to another kind it was not there.
- Control characters in the name of a program, and those from U+0080 to U+009F in any name, went to the terminal.
- A job in a container was tried too, because the path of the action used to be wrong there. It works, before and after.

The report was checked with 400 runs on files and a program with random bytes in their names: the JSON always parsed, and the
table and the marks for GitHub had one line for each finding. 2,000 random runs gave the same reports as 0.3.8.

The rule for links could make false alarms on Windows. Seven projects ran on GitHub's machine for 60 seconds each: express, i18next,
python-dotenv, tenacity, crossbeam, flux2 and react-cosmos. The last five keep links in their repository. 0 mismatches, 134 notes, 936,224
requests, 744,015 of them inside the projects. Two hit the time limit and python-dotenv stopped at a missing module. We did not check
whether git made real links there.

## What the audit for 0.3.8 found

Each of these had a test that failed first. For Windows it failed on GitHub's machine.

- Windows opens the file of a new program inside the kernel. `CreateProcess` with a whole path asks for nothing before that, so
  `tools\Helper.exe` for `helper.exe` went by with "no mismatch". Now the tool reads the path from the new process and counts
  it as a request of the program that started it. The command the user typed is left out, since no program asked for it.
- `rspathcase -- npm test` is in the README and could not start on Windows, because npm is `npm.cmd` there and `CreateProcess`
  only adds `.exe`. Now we look for `.bat` and `.cmd` when the start fails, in the folders where Windows looks for programs.
- Linux: `Assets/link.png` leads to `Hero.png`, and the file is `hero.png`. The open fails, but the link is there, so the
  tool took the name for right. Now it follows such a link and judges the name behind it. We compared about 6,000 random trees with
  links, wrong letters and missing files against a second program that follows the links by itself. It expected 1,056
  findings, and the tool had them all. In four runs the tool reported one more: the name was wrong, and the link behind it was
  broken too. 273 trees with both mistakes in one path were left out.
- Linux: `statfs`, the calls for extended attributes, `name_to_handle_at`, `open_tree` and `file_getattr` were not watched.
  The last three got their test in 0.3.9.
- A program that ends without a line break had the first line of the report behind its last word. The report now starts
  with an empty line. We cannot know where the cursor is, so it always does.

200,000 checks of missing files inside the project take 1.5 seconds on Linux, before and after.

## A Gradle daemon that could not be reached, 0.3.6

In one run on GitHub's machine, before the release, the build of PeerBanHelper ended with "Could not connect to the Gradle
daemon". We could not make it happen again: 12 daemon starts one after the other and 17 with five at a time went through with
the same program, except for one that did not finish within 120 seconds on the crowded machine.

While looking for the reason we found a mistake in the filter. For a search it reads the folder's handle from the place where
the last open put it. That place can lie on the stack of a thread that has ended, and a new thread may have its guard page
there. Reading it takes the guard away, and that thread crashes when its stack grows. Now the filter reads only from the stack
of its own thread. The test for this failed before the change. With the change, 12 daemon starts and three whole builds went
through. We do not know that this was the reason for the failed run. It did not come back in the 13 builds with the tool that we
ran for 0.3.7.

## What the audit for 0.3.6 found

Each of these had a test that failed first.

- One of the seven known bugs was only a note on Windows, and the run ended with code 0. A module is loaded under a wrong name and
  then under the right one. On Linux that can be a second try. On Windows the first open had the file already, so it is a mismatch.
- A project folder reached through a link: `$PWD/Assets/Hero.png` in a shell went the way of the link, we only knew the real folder,
  and the run ended with "no mismatch". Windows has the same with junctions, `subst` drives and mapped network folders.
- `--root C:\` listed the current folder of that drive instead of its top, and found nothing.
- Windows: folders with more than 260 letters in their path could not be listed, and an open folder with more than 2,048 was unknown.
- Linux: `inotify_add_watch` was not among the watched calls.

The four LÖVE projects that need no change were run with the Windows program under Wine as well: a finding in all four before the
fix, none after it. With 0.3.5 the first of the points above made it three.

## Windows, the last three projects, 0.3.6

GitHub's Windows machine, one run of 25 minutes. The setups had been tried on Linux before.

| Project | Requests | Inside the project | False alarms |
|---|--:|--:|--:|
| Masendor | 10,134 | 8,957 | 0 |
| Recaf | 56,229 | 27,754 | 0 |
| ktlint | 30,899 | 769 | 0 |

So the list `games` has 20 projects that count on Windows as well, without a false alarm, and the goal is met there too. All three
were stopped by the time limit. python-dotenv, tenacity, pdm, jc, express and PeerBanHelper ran in the same hour because of the new
rule for opens. They gave 0 mismatches and 696 notes, nearly all of them for `.venv/lib`.

## Windows projects with more time, 0.3.3

The other eight of the 17 projects at the limit, with 480 seconds and three at a time: 0 mismatches, 1,939,778 requests,
1,168,539 of them inside the projects. DLX passed. BayesianOptimization, react-cosmos, stable-diffusion.cpp, warpgate and vibe
still hit the limit. Two ended with an error. Alone they ended with the same code, with and without the tool.

## Windows projects with more time, 0.3.2

Nine of the 17 projects that hit the limit of 60 seconds ran again with 240 seconds. 0 mismatches, 788,655 requests, 322,333 of
them inside the projects. Seven came to their end and two still hit the limit. Two of the seven ended with an error while
three projects ran at a time. Alone they passed, with and without the tool.

## Ruby on Windows, 0.3.2

The Ruby on GitHub's machine cannot compile gems, which is why nothing got ready before. `ruby/setup-ruby` brings a compiler.
With it and up to 15 minutes for the setup, 10 of 11 projects ran. The eleventh needs ImageMagick.

- 1,207,915 requests, 493,208 of them inside the projects. One false alarm, quiet after the fix.
- 3 ended normally, 2 hit the limit of 120 seconds, 5 ended with an error of their own. Three of the five were run without
  the tool as well and failed the same way.
- The false alarm: the gem `pg` needs `LIBPQ.dll`, so its import table says, and the file is `libpq.dll`. Windows itself opens it.

## GitHub machines

- ubuntu-24.04: all tests pass, the fast method works without extra rights, an ext4 folder that ignores case is refused.
- 0.3.1 was run again: the action on both, the folder that ignores case on Linux.
- windows-2025: all tests pass, `FindFirstFile` and `GetFileInformationByName` included.

## Slowdown on Linux

Middle of five runs, Linux 6.18, two processor cores. The two halves come from different hours, and the machine was
slower in the second one, so compare only inside a half.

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

The first two again with 0.3.18 on 27 December, middle of five and of three. These numbers were in the README until 0.3.20:

| Job | Without | 0.3.18 | `--keep-going` | ptrace |
|---|--:|--:|--:|--:|
| flask tests | 1.58 s | 1.68 s | 1.65 s | 2.25 s |
| googletest build | 6.18 s | 6.24 s | 6.00 s | |

Again with the second build on 31 December, middle of five and of three, on a slower machine with the same kernel. These are in the README now:

| Job | Without | Second build | `--keep-going` | ptrace |
|---|--:|--:|--:|--:|
| flask tests | 2.58 s | 2.96 s | 2.83 s | 4.52 s |
| googletest build | 8.88 s | 9.34 s | 9.93 s | |

0.1.0 stopped the program with ptrace. Since 0.2.0 the kernel hands over the calls (SECCOMP_RET_USER_NOTIF) and wakes us
on the same core. Without that last flag the new method is as slow as the old one (7.0 s against 7.3 s in a separate
test), so kernels before 6.6 should gain little. We have not tried one.

## What counts as a note

The report gives the reason with each note. `--strict` turns all of them into mismatches. In the first two rows an open is a mismatch on
Windows, because the program has the file already.

| Who asks | What for | Why it is a note |
|---|---|---|
| any program | a name that it then finds in another folder or with an extension | compilers and Node search like that |
| any program | a name, and the real one within four requests | it tries both |
| any program | a check with odd letters, such as `CoNfIg` or `hERO.PNG`, for a file the run made just before, or for `.HG` when it uses `.hg` too | it learns how the disk behaves |
| Linux only: any program | a check for its current folder, with the whole path in small letters | NuGet learns from it how the disk behaves |
| any program | a check for a name that it then makes, or whose letters it changed itself | `git checkout` and `git mv` do this |
| Linux only: Git, Mercurial, Subversion | a new name next to the old one, when the same process then deletes the old one | `git restore` and `hg mv` work in this order |
| rake, SCons, gulp, grunt, jake, task, doxygen, Docker, Snakemake, Capistrano, bmake | their own file, in the order in which they try the spellings | they take either one |
| make, ninja, bmake | a check for a target without an ending, such as `test` next to a folder `Test` | a target need not be a file |
| cargo, setuptools and others, but not automake | a check for `README`, `README.md`, `README.rst` or `README.txt` | nothing breaks without one |
| Git | a check for a branch or commit, such as `HEAD` or `docs`, before it reads its index | the word could mean a file as well |
| Debian's packaging tools | a check for `configure` and the like outside of `debian` | they guess the build system |
| TeX and BibTeX | a file name, but not a folder | TeX Live finds other spellings by itself |
| NuGet | `nuget.config`, `NuGet.config`, `NuGet.Config` | it takes all three on Linux too |
| Windows only: Microsoft's build tools, Python, programs outside of the project | whole paths in one case | they rewrite paths, the project does not |
| Windows only: Microsoft's build tools | files that they make for each other, such as .pdb and .obj | these do not exist on Linux |
| Windows only: any program | `npm.CMD` for `npm.cmd`, and a .dll that Windows itself loads | Linux never asks for these |

## Decisions

- `--keep-going` corrects a name in the memory of the program and puts the old letters back when the call is over. In shared memory it does not: when the
  memory is a file of the user, the file changes with it. A program that waits in `open` for a pipe, killed together with the tool by `kill -9`: in 27 of 40
  tries the right letters stayed in the file. The program gets no help there, and the report has the name as always.
- Windows: a script (`.cmd`, `.bat`) runs in cmd.exe, which reads the whole line before the script does. We start cmd.exe ourselves and write the line in
  the way that the standard library of Rust does since 2024: quotes around everything unusual, two quotes for one, and `%%cd:~,%` for `%`.
  The test for it failed on GitHub's Windows machine before the change.
- Git, Mercurial and Subversion get no help from `--keep-going`. They keep the names of files themselves, so a wrong one would end up in their records.

- A name that is missing under every spelling goes by without a look on Windows until something of that name appears. All processes of
  a run share this. Right names are kept per process, because a note can depend on who used the real name.
- An exception that Windows raises only because we are watching (0xC0000008 and 0xC0000235 from ntdll) never reaches the program.
- A check for a name in which every letter is turned, such as `CONFTEST.CIF` for `conftest.cif`, is a note when the run made
  that file within its last 20 requests. Scripts do this to learn how the disk behaves. The maker may be another process, for
  example `touch`. An open stays a mismatch, and so does a name with only some letters changed.
- Windows moves from 0.2 into 0.1. It uses the debugger interface with stops in seven ntdll calls, so there is no
  Detours and no other dependency.
- Microsoft's compiler, linker and MSBuild ask for paths rewritten in capitals or small letters. When even the way to the
  project folder was rewritten, the request becomes a note, because a wrong name in the project cannot cause that.
- A miss is a note when the same process finds the same name in another folder within its next 200 requests, or uses the
  real name within its next 4.
- A check that missed is also a note when the same process finds that name with an extension at any later time. An open that
  missed still has to be explained within 200 requests.
- On Windows a wrong name is a note when the path up to the last wrong part is in one case and starts the project folder
  differently than the disk does, if only by the drive letter. A program that was given this spelling from outside gets no
  such excuse, so we look for it in its command line, environment and current folder.
- A .dll opened by the Windows loader under another case is a note, because Linux never loads one. The loader uses NtOpenFile
  for reading, programs use NtCreateFile. A .NET assembly stays a mismatch, since .NET opens the same file on Linux.
- The watched program starts in the current folder as the disk spells it. After `cd c:\game` every relative path would
  carry the typed letters.
- An open under a wrong name on Windows is not excused when the real name comes next. A check still is.
- The root is the folder as the user reaches it on Windows and the real folder on Linux. Paths that go the other way are turned
  into this one before anything else looks at them.
- `--keep-going` corrects the letters in the program's own memory for one call and puts them back afterwards. While the call
  waits for our answer we ask ptrace for a stop, and it comes when the call returns. Only calls with a wrong name pay for it.
- A machine without notifications falls back to ptrace for every call.
- Every call is judged before it runs. Only then can we tell a new file from one that was there.
- A new name counts as a second file when the folder is spelled right and holds the same name in another case. It is a mismatch,
  because both files stay. Only Git, Mercurial and Subversion may delete the old one afterwards. A rename that only changes the case of a name is fine.
- `--keep-going` does not touch second files or deletions. Handing over the old file would overwrite or delete it.
- Deleting a file under a wrong name is a mismatch: Windows deletes it, Linux leaves it there. A program that removes both
  spellings gets a note.
- On Windows a rename gives its new name to `NtSetInformationFile`, which also runs for every change of a file position. A
  breakpoint there would be slow, so a detour of 44 bytes looks at the kind of call and stops only for renames and links.
- On Windows a search for one file opens the folder first. That opening counts only when the file exists under some name, or
  when the program lists the whole folder.
- On Windows a search that names one file counts as a check. Patterns are skipped, because Linux programs list the folder
  and compare names themselves, and we cannot know how.
- io_uring is switched off for the watched program, since its opens cannot be seen. Programs fall back to normal calls.
- A run that ends badly, asks for no project file, or has an unwatched part gives exit code 3, never 0.
- Releases carry a program for each system since 0.3.1. `release.yml` builds and tests them on GitHub's machines from the tag.
  The Linux one is linked statically, the Windows one has Microsoft's runtime inside.
- The action still builds from source. A ready file would save under a minute, but a project that pins the action to a
  commit has no tag to take the file from.
- GitHub's machines run our tests when we start them by hand. 0.3.19 never ran there on its own, only as a part of 0.3.20.

## Limits found so far

- Windows: a path that leaves the current folder and comes back in (`../assets/x.png` from inside `Assets`) loses the
  spelling of that folder before we see it. The file name is still checked.
- Windows: if the project folder is all small letters and the program was started with a small drive letter, a tool that
  rewrites paths in small letters cannot be told apart from a wrong name.
- Windows: a daemon that the program reaches through a socket it made more than two seconds earlier is noticed up to a second later, so a
  very short visit to the project can escape us.
- Windows: `os.path.normcase` on a relative path leaves no trace, so opening the result counts as a wrong name.
- Windows: a program that only asks for the attributes of a link gets those of the link, so a wrong target stays unseen there.
- Linux: the path of a socket is not compared when it is given to `sendmsg`. The kernel's filter cannot see whether there is one, so
  every message of every program would have to stop.
- Linux: with `--keep-going`, a program that waits in `open` for a pipe whose name it got wrong is woken every few milliseconds and asks again. It gets the
  pipe in the end, but the report counts hundreds of requests for it.
- Linux: a daemon behind a pipe made with `mkfifo` escapes us when it is busy with something else while the program opens the pipe. We
  would have to hold the program back until the daemon comes, and meanwhile it could not be woken by a signal.
- Linux: a program that installs its own seccomp listener fails under the watch, since the kernel allows one.
- What a process that was running before the watch opens is not seen. "Work given to a running daemon" says when the run
  tells you so and when it cannot.
- 32-bit programs, containers and chroots are not checked. The run says so. A `/proc` of another process namespace ends the run with code 2.
- Processes left in the background are stopped two seconds after the main program ends.
