<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/banner-light.webp"><img width="100%" src="docs/images/art/banner-dark.webp" alt="rsPathCase. Opens on Windows, missing on Linux. A key shaped like a small d beside a keyhole shaped like a capital D."></picture>

The level file says `door`. The picture is called `Door.png`. Windows opens it anyway, so nobody notices until the game
runs on Linux with a door that isn't there.

rsPathCase runs your program, watches every file it asks for, and tells you which names have the wrong letter case.
It is for people who write games, apps or tests on Windows or macOS that also have to run on Linux. To try it on Linux, put your
own command after the `--`:

```sh
curl -sL https://github.com/Revengesuzuki/rsPathCase/releases/download/v3.2.0/rspathcase-3.2.0-linux-x86_64.tar.gz | tar xz
rspathcase-3.2.0-linux-x86_64/rspathcase -- npm test
```

For Linux on ARM and for Windows there are files on the [release page](https://github.com/Revengesuzuki/rsPathCase/releases). This is what a run looks like:

```console
$ python3 game.py
$ rspathcase -- python3 game.py

mismatch  asked for  assets/Tree.png
          on disk    assets/tree.png
          openat by python3, 1 time
mismatch  asked for  assets/door.png
          on disk    assets/Door.png
          openat by python3, 1 time
rspathcase: 2 mismatches (9 requests under /home/me/game)
rspathcase: the program may have stopped asking after this, --keep-going shows more
```

The game above builds its file names from a text file and ignores missing pictures, so it ends without any error. Nobody
can find those names by searching the source code. They exist only while the program runs, which is also why it
does not matter what language the program is written in.

It also catches the opposite problem. A program that saves `Save.dat` next to an existing `save.dat` overwrites it on
Windows and ends up with two files on Linux.

```console
$ rspathcase -- python3 save.py

mismatch  asked for  Save.dat
          on disk    save.dat
          openat by python3, 1 time
          on Linux this makes a second file
rspathcase: 1 mismatch (7 requests under /home/me/game)
```

It works on 64-bit Linux, where the open fails, and on 64-bit Windows, where it succeeds and hides the problem. Linux may also run on ARM, as on a Raspberry Pi with a 64-bit system.

## Look without running

A run only sees the files it opens. If nobody plays level two, a wrong name in there stays. `--read` runs nothing. It goes through the text files of
the project and reports the names that fit a file there, but in other letters:

```console
$ rspathcase --read

mismatch  written    assets/Tree.png
          on disk    assets/tree.png
          in         levels/two.json:3
rspathcase: 1 mismatch (3 names of files in 5 text files under /home/me/game)
rspathcase: nothing was run, so names that the program puts together were not seen
```

It reads code in any language, level files, web pages, project files and links in documents, and it understands `os.path.join("Assets", "tree.png")`.
Names in comments, in running text and in tests are only notes. It cannot see the `door` from the first sentence, because the ending is missing there. A run
can. So use both: `--read` for the whole project, and a run for the names that exist only while the program runs.

## Let it write the corrections

`--patch` turns what `--read` found into a patch. The tool changes no file of your project. You read the patch, and git applies it:

```console
$ rspathcase --read --patch names.patch

mismatch  written    assets/Tree.png
          on disk    assets/tree.png
          in         levels/two.json:3
rspathcase: 1 mismatch (3 names of files in 5 text files under /home/me/game)
rspathcase: corrections of 1 name in 1 file are in names.patch
rspathcase: read it, then run in /home/me/game: git apply -p1 --whitespace=nowarn names.patch
rspathcase: nothing was run, so names that the program puts together were not seen
$ git apply -p1 --whitespace=nowarn names.patch
```

Only the case of letters changes. Windows line ends, UTF-16 and a missing line end at the end of a file stay as they are. Notes never go in, and neither does
a name that fits two files with different spellings, such as `tree.png` next to `one/Tree.png` and `two/TREE.png`. The report says what was left out. If the patch file
exists already and is not an older patch of the tool, it stops and leaves the file alone.

`git apply` works without a repository too. It writes the files anew, so your git settings count: with `core.autocrlf` or an `eol` attribute git may
also turn the line ends of these files into the kind you asked for, and the report warns you when that will happen. A file that only you could read gets the usual rights. One
text file that git changes before it compares can make it refuse the whole patch. These are files with a `working-tree-encoding`, a filter such as Git LFS, or `$Id$` and the attribute
`ident`. Names in there stay out, and the report names the files.

## Or let it rename the files

Some names stand in no text, because the program puts them together out of `drop_` and a number. Then there is no line to correct, but the run shows under which name the program wants each file.
With `--patch` a run writes a patch that gives the files these names. Again you read it, and git applies it:

```console
$ rspathcase --keep-going --patch names.patch -- python3 rain.py

mismatch  asked for  sounds/drop_1.ogg
          on disk    sounds/Drop_1.ogg
          openat by python3, 1 time
rspathcase: 1 mismatch (7 requests under /home/me/rain)
rspathcase: 1 file gets its new name in names.patch
rspathcase: read it, then run in /home/me/rain: git apply -p1 --whitespace=nowarn names.patch
$ git apply -p1 --whitespace=nowarn names.patch
```

A file stays as it is when anything speaks for its old name, and the report says what: the run asked for it under two names, a text or a link of the project names it as it is on the disk, or another file
such as `Drop_1.ogg.import` belongs to it. A part of the name is enough, such as `"Drop_" + n`, `Drop_{n}.ogg` or `Drop_*`. Folders, program code and files without an ending are never renamed, and neither
is a file when Git LFS or `.gitignore` treats the new name in another way. A plain word such as `"Golem"` can keep `Golem.png` out, whatever it stands for. In one group of games
that left 18 of 100 files as they were, and you would have to rename those yourself. The run says nothing about parts of the program that it did not reach, so start the program again afterwards.

On Windows `git apply` refuses to change only the case of a name. There the report prints `git apply --cached -p1 names.patch`, which needs a repository. It corrects the names in what you commit. The
files on your own disk keep their letters, and Windows opens them either way.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/divider-light.webp"><img width="100%" src="docs/images/art/divider-dark.webp" alt=""></picture>

## Get it

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/install-light.webp"><img align="right" width="110" src="docs/images/art/install-dark.webp" alt=""></picture>

The [release page](https://github.com/Revengesuzuki/rsPathCase/releases) has the program ready to run. Unpack the file
for your system and start `./rspathcase` in that folder, or put it on your `PATH`. The Linux file needs no libraries. We
ran it on Ubuntu 24.04 and Alpine 3.25. The Windows file is not signed, so Windows may ask before it starts it.

To build it yourself you need CMake 3.20 and a C++20 compiler. We build it with GCC 13 on Ubuntu 24.04, GCC 15 on Alpine 3.25
and Visual Studio on GitHub's `windows-2025` machine. Alpine also needs its package `linux-headers`.

```sh
cmake -S . -B build
cmake --build build --config Release
```

The program is `build/rspathcase`, or `build\Release\rspathcase.exe` with Visual Studio. Put it in front of the command
you already use:

```sh
rspathcase -- npm test
rspathcase --time-limit 30 --keep-going -- ./mygame
```

`--time-limit` stops programs that never end by themselves. `--keep-going` hands the program the real file each time, so
a program that quits at the first missing file still shows you the rest. As on Windows, it can then also rename or empty that file. Leave it off for compilers, because a header
search would then stop in the wrong folder. Git, Mercurial and Subversion still hear which names are missing, since they would
write down the wrong ones. `--keep-going` works on Linux only; Windows does not need it.

It also finds a link whose target is spelled wrong, and names the link in the report.

By default only files under the current folder count. `--root DIR` picks another folder, `--ignore "old/*"` skips paths,
`--json FILE` writes the report for other programs and replaces nothing but an older report or an empty file, and `--help` lists everything.

## In GitHub Actions

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/action-light.webp"><img align="right" width="110" src="docs/images/art/action-dark.webp" alt=""></picture>

```yaml
- uses: actions/checkout@v7
- uses: Revengesuzuki/rsPathCase@v3.2.0
  with:
    run: python3 game.py
```

The step fails when a name is wrong and lists the names on the run page. It also fails when your program does. Other inputs
are `root`, `working-directory`, `keep-going`, `time-limit`, `ignore` and `json`. The action builds the tool first, so the
machine needs a compiler; `ubuntu-24.04` and `windows-2025` have one.

With `read: true` it also looks through your files, and the mark stands at the line with the wrong name. That needs no `run`:

```yaml
- uses: Revengesuzuki/rsPathCase@v3.2.0
  with:
    read: true
```

From 2.0.0 on, add `patch: names.patch` and the corrections are in that file after the step, for example for `actions/upload-artifact`.

With `run` alone `patch` renames files.

[rsPathCase-example](https://github.com/Revengesuzuki/rsPathCase-example) is a small game with two wrong names. Its workflow uses both ways, and its runs show what the
report looks like.

## Exit codes

| Code | Meaning |
|--:|---|
| 0 | the run ended normally or at your `--time-limit`, or `--read` could read everything, and no wrong name was seen |
| 1 | at least one wrong name |
| 2 | the command or the tool could not start |
| 3 | no wrong name was seen, but the program failed, or something could not be watched or read |

Code 3 is there so that a crash on the first line never looks like a clean result.

## Notes

Some programs ask for a wrong name on purpose. Git checks for `.git/CoNfIg` to learn how the disk behaves, compilers look for a header in
several folders, and rake tries `rakefile` before `Rakefile`. rsPathCase prints these as notes, says why, and does not fail. `--strict` turns
notes into mismatches. [What counts as a note](docs/NOTES.md#what-counts-as-a-note) has the whole list.

Read the notes once, because a real mistake can end up there. It happens when the program opens the same file under its right name within the
next four requests. On Linux it also happens when the program soon opens the same name in another folder, such as `player/config.txt` after
`enemy/config.txt`, because compilers search like that. For pictures, sounds, fonts and models that counts only when the main thread has read
no other project file in between. `--keep-going` reports the opens among these.

## What it cannot see

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/limits-light.webp"><img align="right" width="110" src="docs/images/art/limits-dark.webp" alt=""></picture>

- Files your run did not touch. If the test never enters level two, level two is unchecked. `--read` sees the names that are written out there.
- With `--read`: names without an ending, such as `door` or `"Images/Hero"`, names that the program puts together, the folder behind an alias of a build tool such as `@assets/`, and text files over 8 MB.
  When any file of the project has exactly the written name, it counts as right, even if another one was meant.
- With `--patch` after a run: a text that names a file inside an archive or in a text file over 8 MB. The report says when there was such a large file. Of the settings of git it does not follow
  `[includeIf]`, `config.worktree`, `GIT_DIR` and `GIT_CONFIG_COUNT`, so a warning about line ends can be missing.
- Names inside packed archives such as `.zip`, `.pak`, `.pck` or `.love`.
- Work given to a program that was running before, such as a Gradle daemon. When we see it come to the project, the run ends
  with code 3 and names it, so stop it and run again. If it was sitting in the project all along, the report only mentions
  it. A very short visit can escape us. MSBuild and the C# compiler do this too, so rsPathCase tells them to start their own
  processes, which makes a second .NET build slower.
- 32-bit programs, and anything inside a container or chroot. The report says so and the exit code is 3.
- Letters outside A to Z. `É.png` and `é.png` count as different files.
- Searches with a pattern, such as `*.PNG` on Windows. A search for one name is checked.
- On Windows, the name of the command you give to rsPathCase itself. The programs that it starts are checked. A bare name such as
  `python` is looked for in `PATH` first and then in the current folder.
- On Windows, the folder part of a path that leaves the current folder and comes straight back in.
- On Linux, a disk that ignores letter case. The tool stops with code 2 there. It also does when `/proc` is missing or shows the
  processes of another namespace, as after `unshare -p` without `--mount-proc`.

There is no macOS version. The renaming patch was tried on real games only on Linux; on Windows our tests cover it. We have not tried it on a Steam Deck, on a Raspberry Pi itself, on Windows for ARM, on Linux systems other than Ubuntu 24.04 and
Alpine 3.25, or on any Windows but GitHub's `windows-2025` machine.

## What it changes for your program

Watching costs time. With Linux 6.18 the flask tests took 3.0 seconds instead of 2.6, and a googletest build 9.3 instead
of 8.9. `--keep-going` costs about the same. Opening the same file again costs next to nothing on Windows: 100,000 opens took 1.8
seconds with and without the tool. Whole Gradle builds on GitHub's Windows machine took 74 to 97 seconds without the tool and 79 to 113 with it, twice
even more than two minutes. The machine itself varies too much to say how much of that is ours. Linux kernels before 5.19 need a
slower method. We have no such machine, but with that method switched on here the flask tests took 4.5 seconds.

While a program is watched on Linux it cannot gain extra rights through `sudo`, and io_uring is switched off for it.
Programs that filter system calls for others with seccomp notifications fail under it, and so do gdb and strace.
LeakSanitizer cannot work there either, so its leak check is switched off. Run that one without rsPathCase.
Processes that your program leaves in the background are stopped two seconds after it ends. If they were still working, the exit
code is 3.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/divider-light.webp"><img width="100%" src="docs/images/art/divider-dark.webp" alt=""></picture>

## How often is it wrong

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/measured-light.webp"><img align="right" width="110" src="docs/images/art/measured-dark.webp" alt=""></picture>

A false alarm is a wrong name reported in a program whose names are fine. We looked for them in the builds and tests of
healthy open-source projects. Some of them stopped at a missing library or a test server, or at our time limit.

| | Runs | Requests inside the projects | Runs with a false alarm |
|---|--:|--:|--:|
| Linux | 167 | 9,478,780 | 2 |
| Windows | 97 | 1,736,439 | 6 |
| Linux with `--keep-going`, the same projects | 36 | 704,499 | 2 |
| Linux, the same projects with version 0.3.21 | 130 | 6,904,785 | 1 |
| Windows, the same projects with versions 0.3.12 to 0.3.21 | 86 | 4,703,786 | 0 |

They are games, libraries, apps and build tools in Python, JavaScript, Lua, C, C++, Rust, Go, Ruby, PHP, Java, Kotlin and C#. A fixed rule
picked most of them from GitHub's search, so that we could not choose the easy ones. [docs/NOTES.md](docs/NOTES.md) has every list.

We changed the rules for those eleven, and all eleven are quiet now. Version 0.3.1 also fixed a false alarm that these runs did
not show: Python's `pkg_resources` in a virtual environment on Windows.

The games only showed their first screen or their demo, because nobody played them. We also gave 405 of their pictures, sounds and other
files a wrong first letter. With `--keep-going` all 405 were reported and nothing else, and the games printed the same as before. Without
it each of the 15 games met one missing file, reported as a mismatch, and got no further. On Windows, where the games open the files
anyway, all 274 that we renamed in ten of them are reported since 0.3.17. In one more program, which is not in the table, the tool found a
real mistake: it asks for a picture whose name has capital letters on the disk.

In seven games and libraries with a letter-case bug their owners had already fixed, version 0.3.21 found the bug before
the fix and stayed quiet after it. Watching has not changed since. `tests/healthy.sh` repeats the runs on healthy projects.

`--read` was measured on its own. In 65 projects that we had never looked at, picked by a fixed rule, it reported 13 names. 11 of them are wrong for Linux, two were false alarms in
one text file. Two earlier groups had too many false alarms, 6 in 71 projects and 4 in 72, so we changed the rules after each of them. In 19 games we gave 798 files whose names stand in some text another first letter, and 777 were
reported. We did not try `--read` on the seven known bugs above.

For `--patch` we took 83 games, libraries and apps and gave 2,472 of their files another first letter, and in a second round 2,225 folders. `--read` found 14,355 lines with a wrong
name in them, and 14,350 were in the patches. The other five fit two files that are spelled differently. `git apply` took every patch, nothing but the case of letters in these
names had changed, and a second `--read` found only the five. We looked for differences byte by byte, but we did not build or start the projects afterwards.

## License

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/license-light.webp"><img align="right" width="110" src="docs/images/art/license-dark.webp" alt=""></picture>

GPL-3.0-or-later. Copies and changed versions keep the name Revengesuzuki, as [NOTICE](NOTICE) says.
