# rsPathCase plan

Written 25 December 2026 and approved the same day. The 0.1 core is written; `NOTES.md` has the measurements and decisions.
Windows support works and moved into 0.1. The first three points of 0.2 are done.
0.3 added deletions, rights, Windows renames, a fast `--keep-going` and a second list of healthy projects.
0.3.1 fixed two kinds of false alarm, tried 38 more projects and added ready programs to the releases.
0.3.2 watches .NET builds that would use a running MSBuild, and measured Ruby on Windows.
0.3.3 says when a daemon that was already running did part of the work.
0.3.4 also finds daemons behind a named pipe on Windows, and was measured on projects with five more build systems.
0.3.5 no longer ends Gradle builds on Windows, and was measured on games.
0.3.6 stops Windows programs less often and knows links to the project.
0.3.7 halves the stops of a whole Gradle build on Windows and is fast in large folders.
0.3.8 sees programs that Windows starts by a whole path, broken links on Linux, and runs npm on Windows.
0.3.9 sees such links on Windows too, and its slower way for old kernels is tested.
0.3.10 checks the paths of sockets and the first line of scripts on Linux. 0.3.11 has the fixes of one more audit.
0.3.12 has those of an audit of the report, the options and the action.
0.3.13 has those of an audit of the tests: we broke the source on purpose and wrote tests for what nobody noticed.
0.3.14 leaves programs alone that only ask how the disk treats letters.
0.3.15 was the first to compare `--keep-going` with normal runs of real projects, and fixes what that showed.
0.3.16 accepts more names that build tools and TeX try on purpose, and compared `--keep-going` on games.
0.3.17 lets `git log HEAD` work with `--keep-going` when a file is called `head`, sees more wrong names in games on Windows, and was measured on projects with
names that could trip a build tool. 0.3.18 looks for real mistakes that came out as notes.
0.3.19 tells Git, Mercurial and Subversion the truth with `--keep-going`. 0.3.20 no longer reports three harmless commands of theirs. 0.3.21 has the fixes of
four audits: harm to files of the user, how the tool itself is started, what the longer lists of projects showed, and a last look for harm.

## Version numbers

1.0.0, 2.0.0 and 3.0.0 come in this order, and each brings one large thing that people who use the tool will notice. Fixes, audits and documents get small numbers.
Since 1 January 2027 the three come out as soon as the large thing works on real projects, the tests are green, the package runs in a clean place and nothing is harmed. Other faults wait for 3.1.

## 1.0.0: names in files that the run never opened

Out since 31 December 2026 as `rspathcase --read`.

The first limit in the README is that a run says nothing about files it did not touch. If the test never enters level two, a wrong name in there stays. So 1.0.0
has a second way to look, without running anything: it reads the text files of the project, takes the strings that look like paths, and reports those that name a
file of the project in other letters. It only reads. A run stays the stronger proof, because it also sees names that a program puts together.

What other tools do, looked up on 31 December 2026:

| Tool | Reads | Leaves out |
|---|---|---|
| exactcase | imports, `url()`, HTML and Markdown links, and in other languages quoted paths that start with `./` or `../` | `"assets/Hero.png"`, `"Hero.png"`, `Assets\Hero.png`, folders and names in separate strings, files that git does not track |
| godot-refcheck, godot-path-audit, godot-project-check, GamePack Doctor and more | `res://` in Godot projects | every other engine and language |
| AssetGuard | `src` and `url()` in `.ui`, `.html` and `.css` | everything else |
| site-refguard | links in finished HTML and CSS | everything else |
| tmx-preflight | maps of Tiled | everything else |
| casetrap, import-case-guard, TypeScript | imports | names of pictures, sounds and data |
| CaseRePort | source trees; registered on SourceForge in 2005 | we did not try it |

exactcase comes closest. It had one commit, nine days old, when we looked. We read its source and did not run it on projects. A game that loads `"images/Hero.png"`
gets nothing from any of them unless it is made with Godot. That is the gap `--read` fills. A plain import checker would still add nothing.

How it decides:

- A written name counts when the project has a file or folder that ends in the same words in other letters. If any file ends in them exactly, the name is right, even
  when it may have meant another one. So a name that two folders could mean is only wrong when it fits neither. That misses some mistakes and saves many false alarms.
- A name in a comment, in the text of a document or in a test is a note. Nothing opens the first two. Tests write wrong names on purpose, and running them shows more.
- A picture, a sound or a font may lie anywhere in the project. Any other file has to be where the name leads from the folder of the text or one above it.
- Web addresses, and what lies in `.git`, `node_modules` and virtual environments, are not read.
- `docs/NOTES.md` has the projects and the number of false alarms we allow, written down before the first run.

The workflows for Linux and Windows, `tests/harmless.sh`, the files of the release and the action in
[rsPathCase-example](https://github.com/Revengesuzuki/rsPathCase-example) passed with 1.0.0. The seven known bugs are still to be tried with `--read`.

## 2.0.0: a patch that corrects the names

Out since 1 January 2027 as `rspathcase --read --patch FILE`, for Linux and Windows.

`--read` says where a wrong name stands, and then somebody has to go through every line. 2.0.0 writes these corrections as a patch, to be read and then applied with `git apply`.

- The tool still changes no file of the project. The patch is a new file and replaces nothing but an older one of its own.
- Only mismatches with one possible spelling go in. No notes, and no name whose wrong letters stand nowhere in the line.
- Line ends, encodings and everything else on the line stay as they are.
- We looked again on 31 December 2026, with two more searches. godot-refcheck repairs such names in Godot projects, in place. The Spring engine has a script of twelve lines for its own
  `#include` lines, also in place. git-unite corrects the names in git's index and touches no text. We found nobody who does it for text files in general.
- `docs/NOTES.md` has the rule for the measurement, written before the first run, and what came out.

## 3.0.0: a patch that renames files after a run

Out since 1 January 2027 as `rspathcase --patch FILE -- command`, for Linux and Windows. It also brought Linux on ARM.

`--patch` with `--read` corrects names that stand in a text. Many do not. A program builds `drop_1.ogg` out of `drop_` and a number, and there is no line to correct. A run sees such names, and it sees something that no text
shows: under which spelling the program really asks for each file. When it always asks for `drop_1.ogg` and the disk has `Drop_1.ogg`, renaming the file ends the matter.

- The tool itself renames nothing.
- A file goes in only when the run asked for it under one single spelling, no text and no link of the repository names it or a part of it as it is on the disk, and nothing else has the new name. Otherwise the report says why it stays out.
- Folders, program code and files without an ending stay out.
- Git on Windows refuses such a rename in the folder itself, but does it in the index. So the report prints another command there.
- `docs/NOTES.md` has the rule for the measurement, written before the code ran, and what came out.

In 41 games with renamed files 958 of 1,072 got their old name back and none got a wrong one. The rest stays out because a text may need the name on the disk.

Two other ideas are dropped. The second was to show in which text the name of a run is written. A small trial on 15 games found the place of 7 in 61 names that `--read` misses, and 6 of 249 places were wrong. `docs/NOTES.md` has it.

The first idea was to look into finished packages such as `.love`, `.jar` and `.pck`, because names in there are compared letter by letter on every system. We tried it by hand on ten real ones on
31 December 2026: four `.love`, four `.jar`, a Godot game with its `.pck`, and a Python wheel. We unpacked them, took the strings out of the Java classes, and let `--read` look at all of it.
It read about 36,500 texts with 5,556 names of files in them and found no mismatch. The strings in a package are those of the source, so `--read` on the project says the same and says it earlier.

## 3.1 and 3.2: only fixes, and the end

Both out since 1 January 2027. For 3.1.0 the whole source was read once more. 3.2.0 has what a second look found afterwards. `docs/NOTES.md` has the lists. No new features come after this.

What was on the list and stays as it is, so these are limits:

- A word such as `'Golem'` keeps `Golem.png` out of the patch, whatever it stands for. In one group of new games 82 of 100 reported files got into the patch.
- Names in archives, and in files over 8 MB, are not looked at. A text that has only one or two letters of a name, without a sign that something is added, does not count.
- The lists of healthy projects did not run on ARM, and nobody tried a Raspberry Pi itself.
- The renaming patch was not tried on real games on Windows. Our tests and `tests/harmless.sh` run there.
- `pdm`, one of the measured programs, ran into its time limit. The seven known bugs were not tried with `--read`.

## The job

A program asks for `Hero.png`. The file on disk is `hero.png`. Windows opens it, Linux does not.
rsPathCase runs the program, watches the paths it asks for, and reports every one that is wrong only in letter case.

## What already exists

Checked on 25 December 2026.

| Tool | Looks at | Watches a running program |
|---|---|---|
| casetrap | JS, TS, Vue, Svelte, Astro and CSS imports, names that differ only by case, renames git missed | no |
| exactcase | relative paths written in text files, name collisions; its README says paths built at run time are not seen | no |
| import-case-guard | JS and TS imports, inside VS Code | no |
| casecheck | a folder on Linux that will move to Windows | no |
| Godot on Windows | files opened through the engine; prints a warning | yes, Godot only |
| TachyonUI | its own theme, font, icon and shader files | yes, that library only |
| fsatrace | file access in general; does not compare spelling | yes, but a different job |

We found no maintained general tool that does this job. Three differently worded searches for one came back empty.
That is not proof that none exists. Unity, Wine and Process Monitor were not checked.

A second import checker would add nothing, so rsPathCase 0.1 did not read source code. For 1.0.0 we looked again, see above.

## What the prototype showed

Linux x86_64, about 220 lines of C++, using ptrace with a seccomp filter.

Real bugs. We took five public projects at the commit before their owners fixed a letter-case bug, and again at the fix.

| Project type | Before the fix | With "keep going" | After the fix |
|---|---|---|---|
| Python game | 1 file | 8 files | 0 |
| Python game | 1 | 1 | 0 |
| C++ SDL game | 1 | 4 | 0 |
| LÖVE library | 1 | 1 | 0 |
| C++ OpenGL game | crashes on start, also without the tracer | not run | crashes |

So four of the five could be judged, and all four were caught. The projects are not named here.

Programs often stop at the first missing file, which hides the rest. With "keep going" the tracer repeats the failed
call with the real name, so one run shows all of them. The Python game went from 1 file to the 8 its owner fixed.

False alarms. 16 runs of healthy software gave 0 reports: 428,754 path calls, 90,839 of them "not found".
They cover test suites (flask, jinja, requests, express, lodash, pygame-ce), builds (zlib, lua, fmt, googletest,
raylib, ripgrep), a pygame example, and one-line Ruby, PHP and Java programs. A 17th run (hugo) hit our time limit and
does not count. The requests run stopped at its first failing test, which fails without the tracer too.

Three commands written to provoke false alarms did provoke them:

- `git init` asks for `.git/CoNfIg` on purpose
- Node asks for `./Foo` before `./Foo.js` when a folder `foo` exists
- gcc looks for `Config.h` in a folder that has `config.h`, then finds the right one in the next folder

The prototype labels all three correctly. The first version must turn those labels into notes that do not fail the run.

Speed, traced against untraced: flask tests 3.3 s against 1.7 s, googletest build 11.7 s against 7.5 s, express tests
3.7 s against 2.6 s.

## 0.1, Linux and Windows

`rspathcase [options] -- command args...`

- Follows child processes and threads. Compares every folder in the path, not only the file name.
- Each finding shows the requested path, the real path, the system call, the program that asked and how many times.
- A finding is a failed request whose real name differs only in case. It becomes a note when the program finds the same
  name in another folder or with an extension, or when it only checks for existence and uses the real name elsewhere.
- Only files under the project folder count (`--root`, default the current folder).
- `--keep-going` is opt-in, because it changes what the program sees. Linux only.
- `--time-limit` stops games and servers that never exit.
- Text and JSON output, and a GitHub Action.

Exit codes:

| Code | Meaning |
|---|---|
| 0 | the run ended normally and no mismatch was seen |
| 1 | at least one mismatch |
| 2 | wrong usage, or the tool could not watch the program |
| 3 | no mismatch, but the program failed or part of it could not be checked |

The summary says "no mismatch in the files this run asked for". It never says "passed".

## 0.2

1. Files created next to a twin that differs only in case. Nothing fails on Linux, but there are now two files.
2. File searches on Windows.
3. Less slowdown on Linux.
4. Linux arm64, only if we can test it.

No macOS version in this schedule.

## Limits the README has to state

- It sees only the files opened in that run.
- Files inside packed archives (.pck, .pak, .zip, .love) are invisible.
- The watched program cannot use io_uring. 32-bit programs are not supported in 0.1 and must give exit code 3.
- On a case-insensitive disk (a Windows drive in WSL, an ext4 casefold folder) the open succeeds, so 0.1 cannot judge it
  and must say so.
- Only A to Z are compared without case at first.
- Programs that need sudo or setuid inside the run will not get those rights.

## Dates

| Until | Work |
|---|---|
| 28 Dec | research, prototype, this plan |
| 5 Jan | 0.1 core, own tests for every rule above, the three false alarm cases as tests |
| 10 Jan | 0.1 with Action and README, repeated on at least 20 healthy projects and 8 known bugs |
| 16 Jan | the 0.2 list above |
| 20 Jan | 0.2 |
| 21 to 23 Jan | bug fixes only, final release ready on the 23rd |
| 25 Jan | deadline |

0.1 does not ship if more than 1 in 20 healthy projects gives a false finding.

Tests run in our own environment first. CI on GitHub is one short Linux job. Windows jobs are started by hand.

## Small decisions made

- ptrace rather than LD_PRELOAD: it also sees Go and static programs, which the prototype confirmed.
- No runtime dependencies on Linux.
- GPL-3.0-or-later with a NOTICE that keeps the author's name.
