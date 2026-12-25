# rsPathCase

**Opens on Windows, missing on Linux.**

The level file says `door`. The picture is called `Door.png`. Windows opens it anyway, so nobody notices until the game
runs on Linux with a door that isn't there.

rsPathCase runs your program, watches every file it asks for, and tells you which names have the wrong letter case.

```console
$ python3 game.py
$ rspathcase -- python3 game.py
mismatch  asked for  assets/Tree.png
          on disk    assets/tree.png
          openat by python3, 1 time
mismatch  asked for  assets/door.png
          on disk    assets/Door.png
          openat by python3, 1 time
rspathcase: 2 mismatches (10 requests under /home/me/game)
```

The game above builds its file names from a text file and ignores missing pictures, so it ends without any error. Tools
that search source code for paths cannot see those names. They exist only while the program runs, which is also why it
does not matter what language the program is written in.

It also catches the opposite problem. A program that saves `Save.dat` next to an existing `save.dat` overwrites it on
Windows and ends up with two files on Linux.

```console
$ rspathcase -- python3 save.py
mismatch  asked for  Save.dat
          on disk    save.dat
          openat by python3, 1 time
          on Linux this makes a second file
```

It works on 64-bit Linux, where the open fails, and on 64-bit Windows, where it succeeds and hides the problem.

## Get it

You need CMake 3.20 and a C++20 compiler. We build it with GCC 13 on Ubuntu 24.04 and with Visual Studio on GitHub's
`windows-2025` machine. There is nothing else to install.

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
a program that quits at the first missing file still shows you the rest. Leave it off for compilers, because a header
search would then stop in the wrong folder. It works on Linux only; Windows does not need it.

By default only files under the current folder count. `--root DIR` picks another folder, `--ignore "old/*"` skips paths,
`--json FILE` writes the report for other programs, and `--help` lists everything.

## In GitHub Actions

```yaml
- uses: actions/checkout@v7
- uses: Revengesuzuki/rsPathCase@v0.2.0
  with:
    run: python3 game.py
```

The step fails when a name is wrong and lists the names on the run page. Other inputs are `root`, `working-directory`,
`keep-going`, `time-limit`, `ignore` and `json`. The action builds the tool first, so the machine needs a compiler;
`ubuntu-24.04` and `windows-2025` have one.

## Exit codes

| | |
|--:|---|
| 0 | the run ended normally and no wrong name was seen |
| 1 | at least one wrong name |
| 2 | the command or the tool could not start |
| 3 | no wrong name was seen, but the program failed or part of it could not be watched |

Code 3 is there so that a crash on the first line never looks like a clean result.

## Notes

Some programs ask for a wrong name on purpose. Git checks for `.git/CoNfIg` to learn how the disk behaves, and compilers
look for a header in several folders. Microsoft's build tools pass paths around in capitals. rsPathCase prints these as
notes and does not fail. `--strict` turns notes into mismatches.

A real mistake can end up as a note when the program opens the same file under its right name within the next four
requests. Read the notes once.

## What it cannot see

- Files your run did not touch. If the test never enters level two, level two is unchecked.
- Names inside packed archives such as `.zip`, `.pak`, `.pck` or `.love`.
- 32-bit programs, and anything inside a container or chroot. The report says so and the exit code is 3.
- Letters outside A to Z. `É.png` and `é.png` count as different files.
- On Linux, deleting a file or changing its rights. On Windows, the new name in a rename.
- Searches with a pattern, such as `*.PNG` on Windows. A search for one name is checked.
- On Windows, the folder part of a path that leaves the current folder and comes straight back in.
- On Linux, a disk that ignores letter case. The tool stops with code 2 there.

There is no macOS version. We have not tried it on a Steam Deck, on ARM, or on Linux systems other than Ubuntu 24.04.

Watching costs time. With Linux 6.18 the flask tests went from 1.5 to 1.7 seconds and a googletest build from 5.5 to
5.9. `--keep-going` uses a slower method, 2.4 and 6.8 seconds for the same two. Older kernels may fall back to it too.
On GitHub's Windows machine the tests took 5 seconds instead of 4, and the build 29 instead of 24.

While a program is watched on Linux it cannot gain extra rights through `sudo`, and io_uring is switched off for it.
Programs that filter system calls for others with seccomp notifications fail under it.
Processes left in the background are stopped two seconds after the main program ends.

## How often is it wrong

We ran it on 25 healthy open-source projects on Linux, 686,225 file requests inside them, and it reported no mismatch.
In seven games and libraries with a letter-case bug their owners had already fixed, it found the bug before the fix and
stayed quiet after it. Those runs used version 0.1.0; 19 runs on Linux with 0.2.0 were clean too.

On Windows we ran 14 healthy projects, 186,746 requests inside them. The first round gave false alarms in three of them.
We changed the rules, and those three are quiet now. `tests/healthy.sh` repeats the runs, and
[docs/NOTES.md](docs/NOTES.md) has the numbers.

## License

GPL-3.0-or-later. Copies and changed versions keep the name Revengesuzuki, as [NOTICE](NOTICE) says.
