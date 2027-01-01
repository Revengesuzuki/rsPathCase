# Changelog

Dates without a year are from 2026. [docs/NOTES.md](docs/NOTES.md) has the measurements behind each entry.

## 3.2.0, 1 January 2027

The last planned version. Only fixes, all in `--read`. They came out of one more audit after 3.1.0.

- Files in `latest/` and `contest/`, or called `testimonials.html`, counted as tests, so wrong names in there were only notes and did not go into the patch.
- A line with `draw_flower(` or `follower(` was taken for one that makes small letters, because `lower(` is in there. Wrong names on such lines were only notes too.
- The opposite was missing: a name on a line with `.toLowerCase()`, `.lowercase()` or `.ToLowerInvariant()` is a note now.
- Three ways to write a name were not read: `<img src=Hero.png>` without quotes, `[text]: Hero.png` in Markdown, and `image: Hero.png # a comment` in YAML and similar files.

If you use `--read` in a workflow, it may now fail for a wrong name that it did not count before. In 31 packages from PyPI and npm the report is the same as with 3.0.0.

## 3.1.0, 1 January 2027

Only fixes. One of them is about your files: `--json` could replace a file that is not ours.

- `--json FILE` took any file for an older report that starts with `"version"` in the same layout, such as a `tasks.json` of VS Code, and wrote over it. Now the next line has to be ours too.
- When `--patch` was refused, an older report named with `--json` had already been emptied. Now both are checked first. The same file for both is refused before anything is created.
- The patch that renames files missed some ways to name a file, and then renamed it although a text may need the old name: `%(n)s`, `%zu`, `%hhu`, `%*d`, `%2$s`, Qt's `%1` in the middle of a name, `@n`, `@N@`, `!n!`,
  search patterns such as `Drop_[0-9]+\.ogg` and `Drop_.*\.ogg`, also as `/.../` in JavaScript, `@(1|2)` of bash, the second name in `\bibliography{one,two}`, `\input name`, the words in `qw(...)` of Perl
  and `%w[...]` of Ruby, and patterns without quotes in `MANIFEST.in`, `Dockerfile`, `.npmignore` and a few more. Such files stay out now.
- `--read --json` with the report in the project counted that empty file as a text. In a folder without texts the exit code was 0 instead of 3.
- The `git apply` command in the report works when the name of the patch has signs such as `$`, `(` or `'` in it, or starts with `-`.
- A project under a folder with `\` in its name, which Linux allows, was treated as if it lay in no git repository.

`--read` gives the same result as 3.0.0 on 15 packages from PyPI and npm. No new features are planned after this. What the tool does not do is in the README under "What it cannot see".

## 3.0.0, 1 January 2027

New: `rspathcase --patch FILE -- command` writes a patch that gives files the names under which the run asked for them. That helps where no text holds the wrong name, because the program puts it together
out of pieces such as `drop_` and a number.

- The tool renames nothing itself. The patch is for `git apply`, on Windows for `git apply --cached`.
- A file stays out when the run used two names for it, when a text or a link names it as it is on the disk, when a file next to it belongs to the old name, or when the way there differs in a folder. So do
  program code and files without an ending. The report and `--json` say why.
- Texts are searched in the whole repository, also with `--root`. A part of the name counts, such as `"Drop_" + n`, `{folder}/Drop_{n}.ogg`, `Drop_*` or `my%20Drop.ogg`, and so does a name in a file that is no text.
- A file stays out when Git LFS looks after only one of the two names, or when `.gitignore` leaves out the new one.
- A word such as `"neco"` does not keep `neco_1.wav` out when a text has the new name in full and nothing in the project could add the rest to the word.
- In the action `patch` now works with `run` alone.
- The tool also runs on Linux on 64-bit ARM, such as a Raspberry Pi with a 64-bit system, an ARM server or GitHub's `ubuntu-24.04-arm`. The release page has a file for it. Programs for 32-bit ARM are not watched, and the report says so.

In 41 games with renamed files 958 of 1,072 files got their old name back, and none got a wrong one. The other 114 stay as they are, mostly because a text may need the name on the disk. That was on Linux. On Windows our tests run, but not those games.

## 2.0.0, 1 January 2027

New: `rspathcase --read --patch FILE` writes the corrections as a patch for `git apply`. Until now somebody had to go through every line of the report by hand.

- The tool changes no file of the project. It writes one new file and replaces nothing but an older patch of its own.
- Only the case of letters changes. Line ends, UTF-16 and everything else on the line stay.
- Notes stay out, and so does a name that fits files with different spellings. The report and `--json` say what is not in the patch.
- The action has a new input `patch`.
- `--read` no longer reads the reports and patches that the tool wrote into the project earlier. They repeat the wrong names.
- With `--patch` the report warns when `core.autocrlf` or an `eol` attribute will make git change line ends too. Names in files that git changes before it compares, because of a `working-tree-encoding`, a filter such as Git LFS or `ident`, stay out of the patch.
- `--read` understands `@assets/Hero.png`, `avares://Tool/Assets/Hero.png` and `-r base.txt`. Names between commas in the running text of a `.txt` file are notes now.
- `--read` took everything behind `/\/*$/` in JavaScript for a comment, so wrong names there were only notes.

In 83 projects with renamed files and folders 14,350 of 14,355 wrong lines were corrected, and nothing else changed. That was before the last point above. Without it the findings of `--read` are the same as in 1.0.0, and watching a program works as before.

## 1.0.0, 31 December

New: `rspathcase --read` looks for wrong names without running anything. A run only sees the files it opens, so a wrong name in level two stays hidden until somebody
plays level two. `--read` goes through the text files of the project and reports every name that fits a file there in other letters only, with the file and the line.

- It reads code in any language, level files, web pages, project files and documents, and also puts `join("Assets", "hero.png")` together.
- Names in comments, in running text and in tests are notes.
- On GitHub the mark stands at the line itself. The action has a new input `read`, and `run` may be left out with it.
- `--ignore`, `--root`, `--json`, `--strict` and `--github` work with it. `--ignore` also skips text files.
- It opens files for reading only and starts no program. It does not follow links and does not look into `.git`, `node_modules` and virtual environments.

In 65 projects that we had never looked at it had one false alarm, and it found names in six of them that Linux cannot open. A run is still the stronger proof, because it also sees names that a program
puts together.

Watching a program works as in 0.3.21.

## 0.3.21, 31 December

These fixes were out for a few hours as 3.0.0 to 3.0.3. If you use one of those, please change to this version. If you use the action, please update it.

The action and what the tool writes:

- The action builds the tool in the runner's folder for temporary files now, apart from your project.
- `--json` replaces nothing but an older report. `rspathcase --json ./game --level 2`, where the file was forgotten, wrote the report over the game.
- Line breaks in options and in the inputs of the action no longer reach the log.

Linux:

- Every `dotnet build` in a folder such as `/home/me/MyApp` was a mismatch. NuGet asks for the folder it stands in, in small letters, to learn how the disk
  treats them. That is a note now. It stayed hidden when the way to the project had three or more capital letters.
- `server & exec rspathcase -- ./test` never ended while the server ran, and `--time-limit` did not help. `bash -c 'rspathcase --json >(jq .) -- ./test'`
  hung in the same way. The tool waited for processes that the shell had started before it. It leaves those alone now.
- When whoever starts the tool has blocked SIGALRM, `--time-limit` did nothing and processes in the background were not stopped.
- Under `unshare -p` without `--mount-proc`, `/proc` shows the processes of another namespace. The tool found nothing and said "no mismatch" with exit
  code 0. Now it stops with code 2 and says why.
- The source did not compile on Alpine, because musl has no type `__ptrace_request`. The program from the release page ran there all along.

Windows:

- `rspathcase -- python game.py` takes `python` from `PATH`. A `python.exe` in the current folder comes last, as in a Linux shell it would not count at all.
  Write `.\python.exe` to get that one. A program that is only in the current folder still starts under its bare name.
- The tool loads its libraries from the system folder only.

Tests:

- `tests/harmless.sh` checks that a run leaves the project, the home folder and the temporary files as they were.
- `tests/healthy.sh` takes only a new folder or one of its own, because it deletes folders in there.
- The workflow that tries a release also runs the commands of the README, looks into the files, and uses the action on the tests of another project.

## 0.3.20, 31 December

Three commands that are fine on Linux were mismatches. They are notes now:

- `git restore --source=... --staged --worktree .` makes `dir` while `Dir` is still there, and removes that at the end.
- `hg mv File.txt file.txt` copies the file and then deletes the old one. When the old name stays, both are still a mismatch.
- `git checkout` with `checkout.workers`: one process of Git looks whether the new name is free, and another one makes the file.
  A large `hg update` works like that without any setting.

Mercurial also turns the letters of the project folder to learn how the disk behaves. For a folder with a name of one or two letters that was a mismatch.
`hg backout` and `hg qpush` were false alarms too.

`--keep-going` no longer corrects a name that lies in memory shared with a file or another process. The right letters were in that file
until the call was over, and stayed there when rsPathCase was killed with `kill -9` at that moment. The name is still reported.

Windows: when the command is a script, such as `npm`, an argument with `&` started a second command. `rspathcase -- npm run "a&b"` ran `b`.
Now the script gets the argument as it was typed, `%` included. An argument with a line break is refused, with exit code 2.

`rspathcase --json -- ./game` wrote its report to a file called `--`, and `--ignore -- ./game` skipped that name. Both say now that the value is missing.

A real mistake that was only a note: a program that changes the letters of a folder and then makes the old one again. On Linux there are two folders then.

## 0.3.19, 27 December

- `--keep-going`: Git, Mercurial and Subversion now hear the truth about every name. They got the real file before. So `git checkout`, `merge`,
  `rebase` and `stash` stopped with "untracked working tree files would be overwritten" when only letters differed between two branches,
  and `git add new.txt` put a name into the index that no file has. The report still names the wrong spellings.
- The list of what counts as a note moved from the README to [docs/NOTES.md](docs/NOTES.md#what-counts-as-a-note).

## 0.3.18, 27 December

Real mistakes that were only notes, with exit code 0:

- A program that only checks whether `Door.png` exists, and opens `door.png` somewhere else. A game does that when it loads a whole folder and
  then looks for the names in its level file. It is a mismatch now, unless every letter is turned (`.HG` for `.hg`).
- Linux: a game that goes on without a missing picture. When it opened a picture of the same name in another folder soon after, the first one
  counted as a search. Now that ends as soon as the main thread reads another file of the project. It is so for pictures, sounds, fonts, models
  and shaders.
- Windows: a program that turns whole paths into small letters. Python and Microsoft's build tools do that without harm. When the program lies in
  the project itself, or when the user typed the folder in small letters (`python d:\game\main.py`), the names are mismatches now.

A new note: `git checkout` and `git mv` look whether the new name is free before they make it.

## 0.3.17, 27 December

- Windows: when a program opened a file under a wrong name and later a file of the same name in another folder, such as `enemy/1.png` and then
  `player/1.png`, the wrong name was only a note. It is a mismatch now, because Windows had given the program the first file already.
- `--keep-going`: `git log HEAD` in a project with a file `head` stopped with "both revision and filename", because the tool gave Git the file.
  Git only looks whether a branch or commit has the name of a file. That is a note now, also for `git log docs` next to a folder `Docs`.
- Debian's packaging tools look for `configure` to guess the build system. OpenSSL has a `Configure`, and its package was reported. It is a note now.
  A wrong name in the folder `debian` stays a mismatch.

## 0.3.16, 27 December

- `cargo build` and Python's setuptools check for a `README.md`. With a `readme.md` on the disk every build of such a project failed under
  the tool. It is a note now. automake does insist on its `README`, so there it stays a mismatch.
- `make test` next to a folder `Test`, or `make install` next to a file `INSTALL`, is a note. The same for ninja and bmake.
- TeX Live finds a file under any letter case on Linux too, so a file name in a document is a note. A wrong folder name is not.
- doxygen, Docker, Snakemake, Capistrano and bmake try two spellings of their file as well, and get the note that rake has.
- The spellings count only in the order in which the program tries them. `rake -f Rakefile` with a `rakefile` on the disk was a note, and
  is a mismatch now.
- A new `Rakefile` next to a `rakefile`, or a new `NuGet.Config` next to a `nuget.config`, is reported as a second file.

## 0.3.15, 27 December

- `--keep-going`: a program that changes only the case of a name is no longer told that the new name is taken. `git mv File.txt file.txt`
  and `git mv Dir dir` failed because of it.
- `git mv Dir dir` was reported as a mismatch without `--keep-going` too, because Git opens the old folder afterwards to see what is left.
- Build tools that try two spellings of their file get a note: rake, SCons, gulp, grunt, jake and task. With `--keep-going` every
  project with a `Rakefile` was reported.

## 0.3.14, 27 December

- Linux: with `--keep-going`, `git init` and `git clone` wrote `ignorecase = true` into the new repository, because the tool gave Git the
  real file for `.git/CoNfIg`. A program that asks how the disk treats letters now hears the truth. When you made a repository that way,
  run `git config core.ignorecase false` in it.
- Such a question is a note and no mismatch when nobody could write the name by mistake: every letter turned in `Hero.png`, in the way to the
  project, or in a folder that the program uses under its real name.
- Windows: a program that `start /b` or a script leaves in the background was sometimes stopped before it began, and the run ended with "no
  mismatch". This happened in 25 of 320 tries on GitHub's machine.

## 0.3.13, 26 December

- A run is no longer called incomplete when a background program worked for a moment, ended by itself, and another one that did nothing had
  to be stopped.
- When a background program had to be stopped at work, the report names it.
- Linux: a daemon is noticed on machines with many processes and open files too. Before, a short visit to the project could go by while the
  tool searched them.

## 0.3.12, 26 December

- GitHub: with more than ten mismatches, the last mark says how many are left. Before, GitHub dropped that one.
- GitHub: the table on the run page names the link that led to a wrong name, and shows `|` without a backslash.
- The action does not take over compiler flags, a toolchain or `DESTDIR` that the job has set for its own project.
- The action stops when `keep-going` is neither true nor false. Before, `yes` meant no.
- `?` in `--ignore` stands for one letter, also when it is not from A to Z.
- A daemon that was started with the project's name in its command is mentioned when that name goes through a link.

## 0.3.11, 26 December

- Linux: a run is no longer called incomplete when a process is killed while it asks for a file. Test runners and `timeout` do that.
- Linux: with `--keep-going` the tool could hang for good when a process was killed at the wrong moment.
- Linux: paths such as `/proc/self/cwd/Assets/Hero.png` and `/proc/self/fd/3/Hero.png` are checked.
- Linux: with `--root` and the real folder, paths through the link that the shell stands in are recognized.
- Linux: `ln -L` follows links, and `openat2` can treat a folder as "/". The tool knows both now.
- Linux: `sendto` with the path of a socket is checked, and a daemon that takes single messages is noticed.
- A daemon that ends during the run is no longer mixed up with a later process that got its number.
- Linux: programs built with AddressSanitizer no longer end with an error. Their leak check is switched off, because it cannot work in
  a watched program.

## 0.3.10, 26 December

- Windows: a name that was missing at first is checked again in programs that start later. Before, a file made under another case in
  between went by with "no mismatch".
- Windows: a wrong name in a folder search is no longer excused by an earlier search that had the whole path in small letters.
- Windows: a link that names its target by another way to the project is followed. The same on Linux.
- Linux: the path of a socket is compared, for `bind` and `connect`, and so is the program in the first line of a script.
- Linux: a daemon behind a pipe made with `mkfifo` is noticed. On both systems, so is one that is reached at the machine's own address
  and not at 127.0.0.1.
- Linux: `tool.CMD` for `tool.cmd` is a mismatch. Only on Windows is it a note.

## 0.3.9, 26 December

- Windows: a link that names its target in the wrong case is reported, as on Linux since 0.3.8.
- Linux: a daemon is noticed when the way to its socket has a space, goes through a link or is a relative one. Before, the run
  could end with "no mismatch".
- Linux: `--keep-going` works for a path that comes back into the project from outside, such as `../game/Assets/Hero.png`.
- Linux: `open_tree` and `file_getattr` follow links, and the report knows that now.
- `--ignore ./old/*` works like `--ignore old/*`.
- The action works when `CMAKE_GENERATOR` is set for the whole job.
- Program names with control characters no longer reach the terminal as they are. The summary on GitHub says when the time limit
  stopped the program, and a mark there names the link that led to a wrong name.

## 0.3.8, 26 December

- Windows: a program that is started under a wrong name is reported. When its whole path was given, nobody saw it before.
- Windows: scripts such as `npm` can be the command. Before, `rspathcase -- npm test` could not start.
- Linux: a link that names its target in the wrong case is reported. Before, the run could end with "no mismatch".
- Linux: `statfs` and the calls for extended attributes are watched.
- The report starts on a line of its own when the program left its last line open.

## 0.3.7, 26 December

- Many new files in one folder no longer slow the tool down: 20,000 of them on Linux took 89 seconds and take 0.4 now.
- Windows: about half as many stops in a large Gradle build. Names that are no files, and names that are missing under every
  spelling, go by.
- Linux: the tool ends on time when the program keeps starting new processes.
- Windows: `--ignore` takes patterns with backslashes.
- Linux: a path with `..` in front of a link to the project is recognized.

## 0.3.6, 26 December

- Windows: requests outside the project, and names that were right before, no longer stop the program. 100,000 opens of one file
  in the project take 1.8 seconds instead of 15.9, the same as without the tool.
- Windows: opening a file under a wrong name and then under its right name was only a note. It is a mismatch now, because
  Linux would have failed at the first of the two.
- A project folder that is reached through a link, a junction or a `subst` drive is recognized. Before, whole paths that went
  the other way were not checked, and the run could end with "no mismatch".
- Windows: `--root C:\` and paths of more than 260 letters are checked.
- Linux: watching a folder for changes under a wrong name counts.
- A crash on Windows is shown as `0xc0000005` instead of a negative number.

## 0.3.5, 26 December

- Windows: a Gradle build with a daemon of its own runs to the end. Before, the daemon died as soon as it was watched.

## 0.3.4, 26 December

- Windows: a daemon behind a named pipe is noticed like one behind a TCP port.
- Two false alarms are gone: configure scripts that test the disk with a name in capitals, and searches on Windows for a file
  that does not exist.

## 0.3.3, 26 December

- The run says when a daemon that was already running did part of the work, and ends with code 3.

## 0.3.2, 25 December

- .NET builds start their own MSBuild and compiler, so nothing escapes to processes from an earlier build.
- A library that Windows loads under another case is a note.

## 0.3.1, 25 December

- Two false alarms are gone: Python's `pkg_resources` in a virtual environment on Windows, and webpack on Linux.
- Releases have a ready program for each system.

## 0.3.0, 25 December

- Deleting a file and changing its rights are watched on Linux, renames on Windows.
- `--keep-going` costs about as much as a plain run.

## 0.2.0, 25 December

- A new file next to one that differs only in case is reported.
- Searches for one file on Windows are checked.
- Less slowdown on Linux.

## 0.1.0, 25 December

- First version, for Linux and Windows.
