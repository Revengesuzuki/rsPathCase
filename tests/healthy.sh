#!/usr/bin/env bash
# Runs the tool on healthy open-source projects. Any mismatch here is a false alarm.
#   tests/healthy.sh TOOL WORKDIR [NAME...]
# Projects named in the variable PLAIN also run without the tool, to compare the time.
# WORKDIR gets table.md and details.txt.
# Needs git, cmake, ninja, python, node, cargo, go and ruby for the full list.
set -u
tool=$(realpath "$1"); mkdir -p "$2"; work=$(realpath "$2"); shift 2
wanted=" $* "
export PIP_BREAK_SYSTEM_PACKAGES=1 PIP_DISABLE_PIP_VERSION_CHECK=1 SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
table="$work/table.md"
details="$work/details.txt"
: > "$table"
: > "$details"
shell=$BASH
if command -v cygpath > /dev/null; then shell=$(cygpath -w "$BASH"); fi   # plain "bash" would start WSL

say() { echo "$1" | tee -a "$table"; }

# project NAME REPO TAG SETUP COMMAND [LIMIT]
project() {
  local name=$1 repo=$2 tag=$3 setup=$4 command=$5 limit=${6:-150} dir="$work/$1" code
  if [ "$wanted" != "  " ] && [[ "$wanted" != *" $name "* ]]; then return; fi
  if [ ! -d "$dir" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" "https://github.com/$repo" "$dir" ||
      { say "| $name $tag | could not download | | | | |"; return; }
    (cd "$dir" && bash -c "$setup") > "$work/$name.setup.log" 2>&1 ||
      { say "| $name $tag | setup failed | | | | |"; tail -n 5 "$work/$name.setup.log"; rm -rf "$dir"; return; }
  fi
  cd "$dir" || return
  local begin=$SECONDS plain=""
  if [[ " ${PLAIN:-} " == *" $name "* ]]; then
    "$BASH" -c "$command" > "$work/$name.plain.log" 2>&1
    code=$?
    plain=", without the tool $((SECONDS - begin)) s and exit code $code"
    rm -rf out
    begin=$SECONDS
  fi
  "$tool" --time-limit "$limit" --json "../$name.json" -- "$shell" -c "$command" > "$work/$name.out.log" 2> "$work/$name.err.log"
  code=$?
  local took=$((SECONDS - begin))
  say "$(python -I - "$name $tag" "../$name.json" "$code" "$took s$plain" "$details" <<'P'
import json, sys
name, file, code, took, details = sys.argv[1:]
try: r = json.load(open(file, encoding="utf-8"))
except Exception: print(f"| {name} | {code}, no report | | | | |"); sys.exit()
kinds = [f["kind"] for f in r["findings"]]
print(f"| {name} | {code} | {kinds.count('mismatch')} | {kinds.count('note')} | {r['requests']} ({r['requests_under_root']}) | {took} |")
with open(details, "a", encoding="utf-8") as out:
    for f in r["findings"][:12]:
        print(f"{name} {f['kind']}: {f['asked']} -> {f['on_disk']}, {f['call']} by {f['program']}, {f['times']}x {f.get('why', '')}", file=out)
    for why in r["incomplete"]: print(f"{name} incomplete: {why}", file=out)
P
)"
  cd "$work" || exit
}

say "| Project | Exit code | Mismatches | Notes | Requests (inside) | Time |"
say "|---|--:|--:|--:|--:|--:|"

py='python -m pip install -q pytest==8.4.2'
project flask pallets/flask 3.1.2 "$py -e .[async]" 'python -m pytest -q'
project click pallets/click 8.3.1 "$py -e ." 'python -m pytest -q'
project jinja pallets/jinja 3.1.6 "$py trio -e ." 'python -m pytest -q'
project pygame-ce pygame-community/pygame-ce 2.5.6 'python -m pip install -q pygame-ce==2.5.6' 'python examples/aliens.py' 15
project express expressjs/express v5.1.0 'npm install --no-audit --no-fund' 'npm test'
project commander.js tj/commander.js v14.0.2 'npm ci --no-audit --no-fund' 'npm test'
build='cmake --build out --config Debug --parallel 4'
project zlib madler/zlib v1.3.1 true "cmake -S . -B out && $build"
project googletest google/googletest v1.17.0 true "cmake -S . -B out && $build"
project zstd facebook/zstd v1.5.7 true "cmake -S build/cmake -B out && $build"
project raylib raysan5/raylib 5.5 true "cmake -S . -B out -DBUILD_EXAMPLES=OFF && $build"
project fmt fmtlib/fmt 12.1.0 true "cmake -S . -B out -G Ninja -DCMAKE_CXX_COMPILER=g++ && $build" 200
project ripgrep BurntSushi/ripgrep 14.1.1 'cargo fetch' 'cargo build --offline' 200
project cobra spf13/cobra v1.10.1 'go mod download' 'go test ./...' 200
project rake ruby/rake v13.3.1 'gem install minitest -v 5.25.5' "ruby -Ilib -Itest -e 'Dir[%q(./test/test_*.rb)].sort.each { |f| require f }'"
cat "$details"
