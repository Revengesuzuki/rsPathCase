#!/usr/bin/env bash
# Runs the tool on healthy open-source projects. Any mismatch here is a false alarm.
#   tests/healthy.sh TOOL WORKDIR [NAME...]
# NAME may also be "first" or "picked" for one of the two lists below.
# JOBS=3 measures three projects at a time. PLAIN="NAME..." also runs those without the tool, to compare the time.
# WORKDIR gets table.md and details.txt.
# Needs git, cmake, ninja, python, node, cargo, go, ruby, dotnet and maven for the full list.
set -u
tool=$(realpath "$1"); mkdir -p "$2"; work=$(realpath "$2"); shift 2
wanted=" $* "
export PIP_BREAK_SYSTEM_PACKAGES=1 PIP_DISABLE_PIP_VERSION_CHECK=1 SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
export CI=1 GIT_TERMINAL_PROMPT=0 DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
shell=$BASH
if command -v cygpath > /dev/null; then shell=$(cygpath -w "$BASH"); fi   # plain "bash" would start WSL
names=() repos=() versions=() setups=() commands=() limits=()

# project NAME REPO VERSION SETUP COMMAND [LIMIT]
project() {
  if [ "$wanted" != "  " ] && [[ "$wanted" != *" $1 "* && "$wanted" != *" $list "* ]]; then return; fi
  names+=("$1") repos+=("$2") versions+=("$3") setups+=("$4") commands+=("$5") limits+=("${6:-150}")
}

prepare() {
  local dir="$work/${names[$1]}"
  if [ -e "$dir.ready" ]; then return; fi
  rm -rf "$dir"
  { git init -q "$dir" && cd "$dir" &&
      timeout 200 git fetch -q --depth 1 "https://github.com/${repos[$1]}" "${versions[$1]}" &&
      git -c advice.detachedHead=false checkout -q FETCH_HEAD &&
      { [ ! -e .gitmodules ] || timeout 200 git submodule update -q --init --recursive --depth 1; } &&
      timeout 400 bash -c "${setups[$1]}"; } > "$dir.setup.log" 2>&1 < /dev/null
  echo $? > "$dir.ready"
}

measure() {
  local name=${names[$1]} command=${commands[$1]} dir="$work/${names[$1]}" code
  if [ "$(cat "$dir.ready")" != 0 ]; then
    echo "| $name | setup failed | | | | |" > "$dir.row"
    tail -n 3 "$dir.setup.log" | cut -c1-200 | sed "s/^/$name setup: /" > "$dir.why"
    return
  fi
  cd "$dir" || return
  local begin=$SECONDS plain=""
  if [[ " ${PLAIN:-} " == *" $name "* ]]; then
    "$BASH" -c "$command" > "$dir.plain.log" 2>&1 < /dev/null
    code=$?
    plain=", without the tool $((SECONDS - begin)) s and exit code $code"
    rm -rf out
    begin=$SECONDS
  fi
  "$tool" --time-limit "${limits[$1]}" --json "../$name.json" -- "$shell" -c "$command" > "$dir.out.log" 2> "$dir.err.log" < /dev/null
  code=$?
  python -I - "$name" "../$name" "$code" "$((SECONDS - begin)) s$plain" <<'P'
import json, sys
name, file, code, took = sys.argv[1:]
row, why = open(file + ".row", "w"), open(file + ".why", "w", encoding="utf-8")
try: r = json.load(open(file + ".json", encoding="utf-8"))
except Exception: print(f"| {name} | {code}, no report | | | | |", file=row); sys.exit()
kinds = [f["kind"] for f in r["findings"]]
print(f"| {name} | {code} | {kinds.count('mismatch')} | {kinds.count('note')} | {r['requests']} ({r['requests_under_root']}) | {took} |", file=row)
seen = {}
for f in r["findings"]:
    reason = f.get("why", "mismatch")
    seen[reason] = seen.get(reason, 0) + 1
    if f["kind"] == "note" and seen[reason] > 3: continue
    second = ", second file" if f.get("second_file") else ""
    print(f"{name} {f['kind']}: {f['asked']} -> {f['on_disk']}, {f['call']} by {f['program']}, {f['times']}x {f.get('why', '')}{second}", file=why)
for reason in r["incomplete"]: print(f"{name} incomplete: {reason}", file=why)
if r["time_limit_reached"]: print(f"{name}: time limit", file=why)
P
}

# in_turn JOBS FUNCTION: one call per project, a few at a time
in_turn() {
  local i
  for i in "${!names[@]}"; do
    while [ "$(jobs -rp | wc -l)" -ge "$1" ]; do sleep 0.2; done
    "$2" "$i" &
  done
  wait
}

# The first list, chosen by hand.
list=first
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

# The second list. The first three search results per language on GitHub, by stars, with 3,000 to 9,000 of them, a push
# since June 2026 and the usual build file. Attack tools, bots, link lists and courses were left out. It was fixed
# before the first run, and nothing was taken off it afterwards.
list=picked
pick() {
  local setup command
  case $1 in
    python) setup='python -m venv .venv; . .venv/bin/activate 2> /dev/null || . .venv/Scripts/activate
                   python -m pip install -q -e . && python -m pip install -q pytest pytest-mock pytest-asyncio
                   for g in test tests dev; do python -m pip install -q --group $g || python -m pip install -q -e ".[$g]"; done; true'
            command='. .venv/bin/activate 2> /dev/null || . .venv/Scripts/activate; python -m pytest -q' ;;
    node)   setup='npm install --no-audit --no-fund' command='npm test' ;;
    cmake)  setup=true command="cmake -S . -B out && $build" ;;
    rust)   setup='cargo fetch' command='cargo build --offline' ;;
    go)     setup='go mod download' command='go test ./...' ;;
    ruby)   setup='export BUNDLE_USER_HOME=$PWD/.bundle/home; bundle config set --local path .bundle/gems; bundle install' command='bundle exec rake' ;;
    dotnet) setup='dotnet restore' command='dotnet build --no-restore' ;;
    maven)  setup='mvn -B -q test-compile && mvn -B -q clean' command='mvn -B -o test-compile' ;;
  esac
  project "${2#*/}" "$2" "$3" "$setup" "$command" 60
}
pick python theskumar/python-dotenv 4fbc6ff07215367ece731006855e732d1405992c
pick python jd/tenacity 72a0d432ffbd14ef7f5d8d41798a3c296db53cfd
pick python pdm-project/pdm ce3973e925da47f16ad686c75a2082d81ac0984a
pick node porsager/postgres ea2eacbfee43b0774ce81131f15808539d22a119
pick node GoogleChrome/web-vitals 94b3b4bced9d63b4ff6bfb8290bf1f505daa00bb
pick node haydenschmitty/floorplan 94f81b463b7617e06d873ac71323ce71644c8399
pick node kelektiv/node-cron 92ebe07affd513f49df501362e17aa5e39cbd1f9
pick node emilkowalski/vaul 3e97aac6a38e4481bade71d7233ed6002e80f9b0
pick node isaacs/node-glob bbe5fd38059728de7b7b581864e0fb7536b38c0e
pick cmake wasm3/wasm3 28ecb9af6d2040e474a70f7cb7f43666740141fb
pick cmake merbanan/rtl_433 3bb467f26d64478ef4501a0196c84848fbaae4c9
pick cmake hrvach/deskhop 7c1e7b2171849115a1e2062cd810a8de6c370083
pick cmake gperftools/gperftools ce512cb00c7cf484235b32771349e2b33ac5c2c5
pick cmake open-source-parsers/jsoncpp b4599d326dc9a7657b864ed5e84af199e2f48757
pick cmake TheAssassin/AppImageLauncher 589f7176db127f3836a99a1e2d24cb2668033462
pick rust awslabs/llrt bd17ca0488db7073acd1bf2bc012fbad9a7f2494
pick rust vi/websocat c8d9185087cf6b607633147912bb2ccdc103b4b7
pick rust crossbeam-rs/crossbeam 2a23da62714c3cc5a068941ca6cf7e5a73a1d03b
pick go Melkeydev/go-blueprint 81f56f8c24637d2fd2adb5f37071c6d4cb72b571
pick go fluxcd/flux2 9cc17d9339616a8589e1e97108466bbd5dfacfd1
pick go appleboy/gorush c829e2da7e2851f6d20d41431c18bce19799d18a
pick ruby ankane/pghero 3f4301cda71d641578761d450b3d3a714eea2c07
pick ruby javan/whenever 7bc7ecb12641d0ca95fbb1333fa7fb6eada3cee1
pick ruby carrierwaveuploader/carrierwave 7ed71e581dbeba72fdf9976230807e79ef3cca4c
pick dotnet ThreeMammals/Ocelot 2e15dfbc3845dc84613d5eb3ef288d485ca18879
pick dotnet beeradmoore/dlss-swapper 096351adb156822a40a4d6463c5e42e9cca97482
pick dotnet builtbybel/Flyoobe 3ea0acf3d2c9cb08acf3690eaa4e643b384b8fef
pick maven bytedeco/javacv 1f444006ec70fd86c5ee16129d4bbbecde5cafa2
pick maven alibaba/transmittable-thread-local 01639f2b93c91c79be10655edecd5c64dfc31cd2
pick maven mapstruct/mapstruct acc01094fbfa0ff8c39b1baccb155f0dd19eae07

in_turn 4 prepare
in_turn "${JOBS:-1}" measure
{
  echo "| Project | Exit code | Mismatches | Notes | Requests (inside) | Time |"
  echo "|---|--:|--:|--:|--:|--:|"
  for n in "${names[@]}"; do cat "$work/$n.row"; done
} | tee "$work/table.md"
for n in "${names[@]}"; do cat "$work/$n.why" 2> /dev/null; done | tee "$work/details.txt"
