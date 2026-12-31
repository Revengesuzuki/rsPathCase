#!/usr/bin/env bash
# Does the tool leave everything alone that is not its own?   tests/harmless.sh TOOL NEW_FOLDER
# Runs a small project with and without the tool and compares its files, the home folder, the folder for temporary files and what the
# program printed. The folders have spaces in their names, and files in the way are called like system libraries and programs.
# Needs python and git's bash on Windows.
set -eu
tool=$(realpath "$1"); mkdir -p "$2"; cd "$2"
if [ -n "$(ls -A)" ]; then echo "$2 is not empty" >&2; exit 2; fi
windows=; [ "${OS:-}" != Windows_NT ] || windows=1
mkdir -p "the project/Assets" "the home" "the temp" "the tool" out
cp "$tool" "the tool/"; tool="$PWD/the tool/${tool##*/}"
python=$(command -v python)
export PYTHONDONTWRITEBYTECODE=1
if [ -n "$windows" ]; then
  own=("USERPROFILE=$USERPROFILE" "TEMP=$TEMP" "TMP=$TMP")   # for PowerShell below, which writes into them
  export USERPROFILE; USERPROFILE=$(cygpath -w "$PWD/the home"); export TEMP; TEMP=$(cygpath -w "$PWD/the temp"); export TMP="$TEMP"
else
  export HOME="$PWD/the home" TMPDIR="$PWD/the temp"
fi
all() { find "the project" "the home" "the temp" "the tool" -printf '%p %M %s %T@ %l\n' | sort; find "the project" "the home" "the temp" "the tool" -type f -print0 | sort -z | xargs -0 sha256sum; }
same() { all > out/after; diff out/before out/after || { echo "FAILED: $1 changed files"; exit 1; }; echo "ok: $1 changed no file"; }

cd "the project"
echo picture > Assets/hero.png
cat > game.py <<'P'
import subprocess, sys
print(len(open("Assets/hero.png").read()))
subprocess.run([sys.executable, "-c", "print(open('Assets/hero.png').read())"])
sys.stderr.write("done\n")
P
echo "import time; time.sleep(97)" > wait.py
echo keep > notes.txt; chmod 640 notes.txt
for dll in iphlpapi ws2_32 version dbghelp bcrypt cryptbase profapi; do echo "no library" > "$dll.dll"; cp "$dll.dll" "../the tool/"; done
if [ -n "$windows" ]; then
  for name in python cmd conhost; do cp "$(cygpath -S)/whoami.exe" "$name.exe"; done
else
  ln -s ../out outside; ln -s nowhere broken
  for name in python sh ld.so libc.so.6; do printf '#!/bin/sh\necho stranger\n' > "$name"; chmod +x "$name"; done
fi
cd ..

in_project() { (cd "the project" && "$@"); }
in_project "$python" game.py > out/plain.txt 2> out/plain.err
all > out/before
for options in "" --keep-going --github --strict; do
  if [ -n "$windows" ] && [ "$options" = --keep-going ]; then continue; fi
  in_project "$tool" $options -- python game.py > out/tool.txt 2> out/tool.err
  diff out/plain.txt out/tool.txt
  head -n 1 out/tool.err | diff out/plain.err -
  same "a run with '$options'"
done

code=0; in_project "$tool" --json notes.txt -- python game.py > /dev/null 2>&1 || code=$?
test "$code" = 2; same "--json on a file of the project"
in_project "$tool" --json ../out/report.json -- python game.py > /dev/null 2>&1
python -c "import json; json.load(open('out/report.json'))"; same "a report outside"

echo 'load("Assets/Hero.png")' > "the project/names.py"; echo 'load("Assets/Hero.png")' > "the home/names.py"
all > out/before
code=0; in_project "$tool" --read > out/tool.txt 2> out/tool.err || code=$?
test "$code" = 1; test ! -s out/tool.txt; grep -q 'names.py:1' out/tool.err
if grep -q 'the home' out/tool.err; then echo "FAILED: --read left the project"; exit 1; fi
same "--read"
code=0; in_project "$tool" --read --patch notes.txt > /dev/null 2>&1 || code=$?
test "$code" = 2; same "--patch on a file of the project"
code=0; in_project "$tool" --read --patch ../out/names.patch > /dev/null 2>&1 || code=$?
test "$code" = 1; grep -q '^+load("Assets/hero.png")' out/names.patch; same "--patch"
echo x > "the project/Drop_1.ogg"; all > out/before
code=0; in_project "$tool" --patch notes.txt -- python game.py > /dev/null 2>&1 || code=$?
test "$code" = 2; same "--patch on a file of the project, with a command"
code=0; in_project "$tool" --patch ../out/names.patch -- python -c "
try: open('drop_%d.ogg' % 1)
except OSError: pass" > /dev/null 2>&1 || code=$?
test "$code" = 1; grep -q '^rename to .*drop_1.ogg' out/names.patch; same "--patch after a run"

left() {
  if [ -n "$windows" ]; then
    env "${own[@]}" powershell -NoProfile -Command "@(Get-CimInstance Win32_Process -Filter \"Name='python.exe'\" | Where-Object CommandLine -like '*wait.py*').Count" | tr -d '\r'
  else
    pgrep -fc 'python.* wait\.py' || true
  fi
}
cd "the project"; "$tool" --json ../out/report.json -- python wait.py > /dev/null 2>&1 & running=$!; cd ..
sleep 4; test "$(left)" -ge 1
kill -9 "$running"; wait "$running" 2> /dev/null || true
sleep 2; test "$(left)" = 0; echo "ok: no process left after the tool was killed"
same "a killed run"
in_project "$tool" --time-limit 2 -- python wait.py > /dev/null 2>&1
test "$(left)" = 0; same "a run at its time limit"
