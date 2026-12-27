#!/usr/bin/env bash
# Runs the tool on healthy open-source projects. Any mismatch here is a false alarm.
#   tests/healthy.sh TOOL WORKDIR [NAME...]
# NAME may also be "first", "picked", "next", "extra", "ruby", "systems", "games", "sockets",
# "asan", "inside" or "names" for one of the lists below.
# JOBS=3 measures three projects at a time. PLAIN="NAME..." also runs those without the tool, to compare the time, and
# with the program in OLD if that is set. Each of these runs starts from the folder as the setup left it.
# LIMIT=240 stops every project after that many seconds, whatever the list says.
# SETUP_LIMIT=900 gives each setup that long. Compiling gems on Windows needs it.
# WORKDIR gets table.md and details.txt. Running it again with the same WORKDIR starts from the setup, because a build that is
# there already would have nothing left to ask for.
# Needs git, cmake, ninja, python, node, cargo, go, ruby, dotnet and maven for the full list, and for "systems" also php,
# composer, a JDK, autoconf, automake, libtool and make. "games" needs python, LÖVE 11.5, a JDK and a screen with OpenGL, for
# which Xvfb is enough. http-foundation needs PHP 8.4.
set -u
tool=$(realpath "$1"); mkdir -p "$2"; work=$(realpath "$2"); shift 2
wanted=" $* "
here=$(cd "$(dirname "$0")" && pwd)
export PIP_BREAK_SYSTEM_PACKAGES=1 PIP_DISABLE_PIP_VERSION_CHECK=1 SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null
export CI=1 GIT_TERMINAL_PROMPT=0 DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
shell=$BASH
if command -v cygpath > /dev/null; then shell=$(cygpath -w "$BASH"); fi   # plain "bash" would start WSL
names=() repos=() versions=() setups=() commands=() limits=() known=" "

# project NAME REPO VERSION SETUP COMMAND [LIMIT]
project() {
  known+="$list $1 "
  if [ "$wanted" != "  " ] && [[ "$wanted" != *" $1 "* && "$wanted" != *" $list "* ]]; then return; fi
  names+=("$1") repos+=("$2") versions+=("$3") setups+=("$4") commands+=("$5") limits+=("${LIMIT:-${6:-150}}")
}

timed() { [[ " ${PLAIN:-} " == *" $1 "* ]]; }

# A build that finds the files of the one before has nothing left to do, and its time would say nothing.
start_again() {
  cd "$work" && rm -rf "$1" && cp -a "$1.fresh" "$1" && cd "$1" && return
  echo "| $1 | could not start again | | | | |" > "$work/$1.row"
  return 1
}

prepare() {
  local dir="$work/${names[$1]}"
  rm -rf "$dir" "$dir".{fresh,ready,row,why,json}   # an old result must not pass for a new one
  # Submodules with a relative address need the remote, and Composer reads the version from the name of the branch.
  { git init -q "$dir" && cd "$dir" && git remote add origin "https://github.com/${repos[$1]}" &&
      timeout 200 git fetch -q --depth 1 origin "${versions[$1]}" &&
      git checkout -q -B "$(git ls-remote --symref origin HEAD | sed -n 's,^ref: refs/heads/\(.*\)\tHEAD$,\1,p')" FETCH_HEAD &&
      { [ ! -e .gitmodules ] || timeout 200 git submodule update -q --init --recursive --depth 1; } &&
      timeout "${SETUP_LIMIT:-400}" bash -c "${setups[$1]}"; } > "$dir.setup.log" 2>&1 < /dev/null
  echo $? > "$dir.ready"
  while IFS=$'\t' read -r n a b; do
    b=${b%$'\r'}
    if [ "$n" = "${names[$1]}" ]; then mv "$dir/$a" "$dir/$b.tmp" && mv "$dir/$b.tmp" "$dir/$b"; fi
  done < "$here/renames.tsv" 2> "$dir.renames.log"
  if timed "${names[$1]}"; then cp -a "$dir" "$dir.fresh"; fi
}

measure() {
  local name=${names[$1]} command=${commands[$1]} dir="$work/${names[$1]}" code
  if [ "$(cat "$dir.ready")" != 0 ]; then
    echo "| $name | setup failed | | | | |" > "$dir.row"
    { grep -iE "error|not found|cannot" "$dir.setup.log" | head -n 3; grep -A 4 "What went wrong" "$dir.setup.log" | head -n 5
      tail -n 2 "$dir.setup.log"; } |
      cut -c1-200 | sed "s/^/$name setup: /" > "$dir.why"
    return
  fi
  cd "$dir" || return
  local begin=$SECONDS plain=""
  if timed "$name"; then
    local -x GRADLE_OPTS="${GRADLE_OPTS:-} -Dorg.gradle.caching=false"   # that cache lies outside the project
    "$BASH" -c "$command" > "$dir.plain.log" 2>&1 < /dev/null
    code=$?
    plain=", without the tool $((SECONDS - begin)) s and exit code $code"
    if [ -n "${OLD:-}" ]; then
      start_again "$name" || return
      begin=$SECONDS
      "$OLD" --time-limit "${limits[$1]}" -- "$shell" -c "$command" > "$dir.old.log" 2>&1 < /dev/null
      code=$?
      plain+=", with the old one $((SECONDS - begin)) s and exit code $code"
    fi
    start_again "$name" || return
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
for hint in r.get("hints", []): print(f"{name} hint: {hint}", file=why)
if r["time_limit_reached"]: print(f"{name}: time limit", file=why)
P
  if [ "$code" = 3 ]; then
    grep -v '^[[:space:]]*$' "$dir.out.log" | tail -n 4 | cut -c1-200 | sed "s/^/$name said: /" >> "$dir.why"
    grep -vE '^[[:space:]]*$|^rspathcase: |^[[:space:]]*at |\[DEBUG\]' "$dir.err.log" | head -n 12 | cut -c1-200 | sed "s/^/$name error: /" >> "$dir.why"
  fi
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
    php)    setup='composer install --no-interaction --no-progress --prefer-dist
                   [ -e vendor/bin/phpunit ] || composer require --dev phpunit/phpunit --no-interaction --no-progress; [ -e vendor/bin/phpunit ]' command='php vendor/bin/phpunit' ;;
    pygame) setup='python -m venv .venv; . .venv/bin/activate 2> /dev/null || . .venv/Scripts/activate
                   if [ -e requirements.txt ]; then python -m pip install -q -r requirements.txt; else python -m pip install -q pygame; fi'
            command='. .venv/bin/activate 2> /dev/null || . .venv/Scripts/activate; python main.py' ;;
    love)   setup=true command='env -u SDL_VIDEODRIVER love .' ;;
    gradle) setup='for f in */package-lock.json; do [ ! -e "$f" ] || (cd "${f%/*}" && npm ci --no-audit --no-fund); done
                   ./gradlew --no-daemon testClasses && ./gradlew --no-daemon clean' command='./gradlew --no-daemon --offline testClasses' ;;
    autotools) setup='[ -x configure ] || NOCONFIGURE=1 ./autogen.sh || autoreconf -fi; [ -x configure ]' command='./configure && make -j4' ;;
    meson)  setup='python -m pip install -q meson' command='meson setup out && ninja -C out' ;;
    make)   setup=true command='make -j4' ;;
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

# The third list, picked on 25 December 2026: the next three per language after those above, by the same rule. Two things
# were added to it before anything ran. The project is at least a year old, and it is not archived.
list=next
pick python bayesian-optimization/BayesianOptimization 37f7a0a0ecf98d78cad4c805eea069897c8c8dac
pick python spesmilo/electrum 397b390ddacdd891c4f7a284ee15598bde53299e
pick python kellyjonbrazil/jc c1c44c421938631c8f1de172a9b6afe6f670c314
pick node rsuite/rsuite e8ccd9b5d49d3a3acc2410f9d32771b6cacfa653
pick node react-cosmos/react-cosmos a805658a3ae6d8e436c27ed077aa00f9d5539c8e
pick node ariakit/ariakit 1cfc060aafffd4dc0393f8f7fa46df8f9126b9e4
pick node i18next/i18next 979d0bd334acaab6d355d2415ce5cb78e0444367
pick node codecombat/codecombat 510aaec4f43c16fbfb714d727c4f318cb891cce8
pick node cerebroapp/cerebro ae6b08a6ac3db320a7212bad354bb7b804891028
pick cmake maharmstone/btrfs 2eee38d5dd656daf19c64f04461edbadcae51d7d
pick cmake Cisco-Talos/clamav 206f853cdf80c99733fdf8ba46894461f97ac3d1
pick cmake Zelda64Recomp/Zelda64Recomp b65c482ed672258eb684ab94a4e8c8aa662615ee
pick cmake mumble-voip/mumble 445b97d26f64ef16ec36d3f298397d4eb1cc8e3b
pick cmake N64Recomp/N64Recomp 598ce2080004a5672d604dceadbda436045307b7
pick cmake leejet/stable-diffusion.cpp 0a45f1ec4c4dde81ac8fe1b231bed42756498649
pick rust warp-tech/warpgate 0046b3fdaea42fc26f587b940f3b20e7f6456531
pick rust thewh1teagle/vibe 0a957b082d862e9e3b53285423bdc7fdf95d9df6
pick rust neon-bindings/neon bb9d4615891d36b2d5c23213718ebfee936bcf0f
pick go OwO-Network/DLX 8d8d1b19dc40d9b812d04c80e4af54ac9a788bf2
pick go prometheus/alertmanager 448acfea2e7a9ac15e4b2d678a7e5e6e552e1700
pick go oapi-codegen/oapi-codegen 32b4736d71b382c67c51d8fe5a40ca88ddd5e5c0
pick ruby kaminari/kaminari e3d7834dbafef40ad48935e0623aec2ca93eb7d8
pick ruby varvet/pundit ea9e31a2d7993f038ee52b94ccc9c7411637ba89
pick ruby basecamp/fizzy 76610ac2e6dd45af17480f3d3488b54684c21d97
pick dotnet RicoSuter/NSwag 9fa77c87ad2653e8f29903b1c0bdecc96d3df165
pick dotnet HandyOrg/HandyControl e9ad3d701b90e724399a413569fbd7f35a141053
pick dotnet dotnet/reactive e23b5f05fe1c3929e2a70130e57618cac26ad53d
pick maven apache/hertzbeat 454675180d1aa012bef9eb82c14ab4f620c93bb0
pick maven swagger-api/swagger-core 900fa56ffd31d98898d1574ac27969c128849d5f
pick maven 648540858/wvp-GB28181-pro 2f25c2de3824558de9b3b94133a94609fa33f922

# Nothing in Ruby, .NET or Java got ready on Windows in the third list, and only two in Ruby on Linux. So these are the next
# three of each whose setup works on Linux. Nothing but the setup had run when they were chosen. One in .NET was taken off
# afterwards, because the tool was right about it: its resource list spells the name of a picture wrong.
list=extra
pick dotnet dotnetcore/CAP 35616731defa0b0b90289b232a50c8342450427c
pick dotnet sourcegit-org/sourcegit 50d7101d461be04c6871f8fbe9a2ed53c7633689
pick ruby chef/chef 07e937e2f8a4c190e2f094cda4e519bca6f76d71
pick ruby thoughtbot/factory_bot 6310dd3550608d19abcb7f1b05ab5ceef1259d9e
pick ruby omniauth/omniauth b247c22040217b4f4e866272c34cfae0154e6c01
pick maven abel533/Mapper 1978fac567760399eb5dbadd46291be920aa13eb
pick maven rest-assured/rest-assured fd6c30330051ce319bfd759f5ffdc5fc9c9c2cad
pick maven NLPchina/elasticsearch-sql ffe329dbe7a7cd45aade20697f8f26915d3cb2ea

# The next three in Ruby whose setup works on Linux, for the Windows machine with a compiler for Ruby.
list=ruby
pick ruby puppetlabs/puppet e227c27540975c25aa22d533a52424a9d2fc886a
pick ruby puma/puma 58d7d9d73c4a240df4ee12e1413549a34f94b405
pick ruby github/scientist 2cd5c16210a4f4c938f48395b2860ebe0ccf56e7

# Build systems that the lists above do not have, picked on 26 December 2026. docs/NOTES.md has the rule. It was fixed before
# the first run.
list=systems
pick php sebastianbergmann/php-code-coverage 022e3b1a89074124fb67c4f5fb64bfe93ba6b3b1
pick php myclabs/DeepCopy 958a0803aae2ade58a9fa4ae31b7cade3bb9ed6f
pick php cakephp/cakephp f16cc2aeb8e124cb9327180541ab71fa3acc7e9b
pick php aimeos/aimeos-laravel 3ea2ecb5d0d548a29500f8ead02d223643492950
pick php symfony/http-foundation 5eb85e1b0462cfae69a4c401df548f6cba5417d7
pick php Sylius/Sylius f7e0884f1bb149ea4e3a84097ec377acbb4bad22
pick gradle testcontainers/testcontainers-java e3838fdf083e15b6bf38db69e55a991dd7ac757b
pick gradle apache/beam 93389c40000e02b1accb13de5d9eae3f82dad3d6
pick gradle traccar/traccar 8c00a503dfbc2c190ea31cf4a818078c93402bdd
pick gradle Suwayomi/Suwayomi-Server c10e0a66367bf4053de972d4f55dfeaa27f5ac41
pick gradle zhukunpenglinyutong/jetbrains-cc-gui d4bfc26a0bbffd22627a81b74100208249536fce
pick gradle logisim-evolution/logisim-evolution df5c496a6f73871449c1d68d8ee89a70ec9be67c
pick autotools esnet/iperf 21b735e9f9738a7bb2b9fbb57c88fb4d2e27b0d2
pick autotools htop-dev/htop 069c4dda0a630a5cf06be363700c63bba85ee7ab
pick autotools libimobiledevice/libimobiledevice d575e482df84eab43d84cbd8670e63892992bd20
pick autotools netblue30/firejail 3328649edcd13c2c07cce4ee802814918ee580f9
pick autotools arkime/arkime a85dae47f6a9e3766278da000a7b6582819ac785
pick autotools universal-ctags/ctags e166fe4ac8e687fad8f9abe7c088eda19ddf02f3
pick meson yarrick/iodine 871f10cadeae09abd19741b1ff3f71ad761124a6
pick meson libfuse/sshfs 0f4a73408c5dd314cca10b89d73a4e3b74f615b4
pick meson google/perfetto da20a771b1383c926a598cb1f16f10a1f7543654
pick meson GNOME/gimp aa590ebf6b1b7dc189e46f800c8a229efc1f531f
pick meson libfuse/libfuse 192f4b0671fcac0ee617620ea5ff1a2714659900
pick meson cisco/openh264 d6f1960cdd746f6dc2702d90a4162d483b932782
pick make baskerville/bspwm e11eff4cb3333216ad03c815609a4ed79e08929c
pick make bartobri/no-more-secrets 8941020b7779a221272585dc3c544f4e864f7b7c
pick make phoboslab/qoi ffb2d2cb74a1de60819b21b939f7209aa53e91c1
pick make haproxy/haproxy 322d49792958f9bbd15cb8b1cca36e2160df635c
pick make littlefs-project/littlefs 6cb4e86540eca0d9ba62500a298385c9d863c8be
pick make sysown/proxysql 4e4764d394214854b1511d0e59fa834f1763c756

# Programs that open pictures and sounds while they run, and more of Gradle, picked on 26 December 2026. docs/NOTES.md has the
# rule. It was fixed before the first run. There were ten for LÖVE; one was taken off afterwards, because the tool was right
# about it: it asks for a picture whose name has capital letters on the disk.
list=games
pick pygame DanDDXuanX/TRPG-Replay-Generator 89e65b63c97a74ebff665be038e6dea2a700ec14
pick pygame remance/Masendor 5ecdc3f38319fdc54d643be7e27574f1e7a8cd8c
pick pygame educ8s/Python-Tetris-Game-Pygame b5f58d3991524ef7dcd61b357af4a7fcb3b75b7a
pick pygame Kernal77/TerraCraft cf663f97692625abd182a6de71bfe1c987223500
pick pygame MZaFaRM/TheLifeOfPy ffa00b9c787dd77256767f20d774321271b86653
pick pygame Dave-YP/cosmic-heat-pygame ae1248200401e1b1e3d14dc18fe8d59723023523
pick pygame SamirPaulb/PyShooter 06cc0e49b3fb2958b652f04ee948aecf52faea64
pick pygame jeremycryan/Pack fa2d1821e06ec58ab0c79490c70e9d37e1b33160
pick pygame vonderklaas/chess-engine 48cfc401ed9a19b4606ce6850a4107af5ef272d1
pick pygame marcpinet/neat-cars c21b6f8baec2429e17652440dafd89a8a08796e0
pick love DarkEnergyProcessor/livesim2_async ce37078cce729fb9d5252fc517f7294ef76cf8f7
pick love Foppygames/max-downforce 29c73b4602ca4a06313c5e2da622854962925712
pick love egordorichev/CurseOfTheArrow 6f5d4d3355cc529459d1ca6e39dd08e0dd6bcd47
pick love zzxzzk115/GoldMiner-Rebirth 519e63682eb5c3c8f5e07f4201bdf901fd6c9c36
pick love rollerozxa/boxsmasher 671f60017d8dbe261bdd430d3ee42f6f72b2c698
pick love sacemakesgame/Tiny-Boatball 7db3ab30d5e49166de7d751989c08c880ce46dfc
pick love 2bt/ik 27488f0ef92ac2fac98973fe3b4777a60fc6f244
pick love nhartland/golflike 55f718801f0a18fa6036e87e399d83da8f00f1a5
pick love gustavostuff/susse 6a6eff7aa4d6ce3ff7b07818a8a0f2d949f9c3b6
pick gradle Col-E/Recaf 7e47acc724a750b76dd68958d5d9677487951dd9
pick gradle wiremock/wiremock 750a4e3d66ef9afbf0cdcf8f8675e9f75b602738
pick gradle gocd/gocd 7742d7b8698cf38bf1b12599ebb3f825960d4b49
pick gradle detekt/detekt d8ea649f0970a2b0b2ecdfd5e95d17a700220550
pick gradle junit-team/junit-framework d33f47993d543c6e7c40e1e87fcc49a5e34d2fe2
pick gradle gotson/komga 83356fe962fa6f238ffd1291a963471cfb823ee9
pick gradle ktlint/ktlint e2f8794fdc5f0c411fada03111c15268e1019b61
pick gradle quartz-scheduler/quartz 25e4884408db5b862a86e202f0a526abb0f696aa
pick gradle PBH-BTN/PeerBanHelper c3464654628a78e9ddc3ce488cbb9f5cc4df5778
pick gradle hibernate/hibernate-orm e83f757b370b4666827ef7a1659d6907e0784b71

# Programs that talk through Unix sockets, and C and C++ projects built with AddressSanitizer, picked on 26 December 2026 for the
# rules that 0.3.11 has on Linux. Here the tests run and not only the build. docs/NOTES.md has the rule. It was fixed before the
# first run. Needs redis-server, dbus-daemon, and on Ubuntu libacl1-dev, libboost-dev, libexpat1-dev, libdbus-1-dev, bindgen,
# openjdk-8-jdk-headless, openjdk-17-jdk-headless and openjdk-25-jdk-headless.
list=sockets
project reactor-netty reactor/reactor-netty 5965e15ebbd8b698ea16ca85d4be61ab99761529 './gradlew --no-daemon :reactor-netty-core:testClasses' \
  './gradlew --no-daemon :reactor-netty-core:test' 120
project iceoryx2 eclipse-iceoryx/iceoryx2 7c84394296474018eb425ccdaaaced7e0264a422 'cargo test --no-run -p iceoryx2-cal' \
  'cargo test --offline -p iceoryx2-cal' 120
project iceoryx eclipse-iceoryx/iceoryx 9f9fb0d359f1805cdd38006c8aba6af6dbc2209e \
  'cmake -S iceoryx_meta -B out -DBUILD_TEST=ON -DCCACHE=OFF && cmake --build out --parallel 4' \
  'cd out && for t in hoofs/test/*_moduletests hoofs/test/*_integrationtests posh/test/*_moduletests; do "$t"; done' 120
project broadcast-channel pubkey/broadcast-channel 2d9efe6a74058cb0875a0a2054b4a5ac8020650b 'npm install --legacy-peer-deps --no-audit --no-fund' \
  'npm run test:node' 120
project agoo ohler55/agoo b747882d15847711233f209cb9b03da3efe178bd \
  'gem install oj minitest rack && cd ext/agoo && ruby extconf.rb && make -j4' 'cd test && sh ./tests.sh' 120
project immortal immortal/immortal 4e917a0ed22d3ba3f398e65b5d967e30da874b02 'go mod download' 'go test ./...' 120
project dbus-broker bus1/dbus-broker 2956b5d381deeea709c53d02f10e799e50e44f4b \
  'meson setup out -Dlauncher=false -Dreference-test=true && ninja -C out' 'meson test -C out' 120
project socket-proxy wollomatic/socket-proxy 09e1d8513bb02cb7ba62128199512e8a0bfad43a 'go mod download' 'go test ./...' 120
project junixsocket kohlschutter/junixsocket 5046afe59c9ae21a55cab70f314e3fafe12ce31a \
  'mvn -B -q install -DskipTests -Dretrolambda=false -pl junixsocket-core -am' 'mvn -B test -Dretrolambda=false -Dmaven.test.failure.ignore=true -pl junixsocket-core -am' 120

list=asan
checked() {
  project "${1#*/}" "$1" "$2" "cmake -S . -B out -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS=-fsanitize=address -DCMAKE_CXX_FLAGS=-fsanitize=address ${3:-} &&
    cmake --build out --parallel 4" 'ctest --test-dir out --output-on-failure' 120
}
checked OpenMathLib/OpenBLAS 9ccac2dc6eaa8459723463ec5e495ca34db91a60 -DNOFORTRAN=1
checked espeak-ng/espeak-ng a3fe2e259d8d3b47441454a11dae2a531ff60018
checked uber/h3 41ee4ef6497b65bc670002cfd3b2fafdf3427a16
checked redis/hiredis 19a4db2a35f566e1d3f515b11d031020e090bd2f
checked nanomsg/nanomsg 73e89d2ca28d11cbd39bb15e8d2e1edeb7eec68a
checked lballabio/QuantLib 9e995ba5dd561efac84c52935e3418df62ce23b4
checked libcpr/cpr 6687de938c4334bb7c9442a2c3c8931ce0d59d38 -DCPR_BUILD_TESTS=ON
checked bblanchon/ArduinoJson 7d842ebd45cabd908f0ea5575a590e44a8b05700
checked uxlfoundation/oneTBB ad6a3a59dc385370a9a648b5e78fbb47c759e26c
checked microsoft/GSL 34fc1fbabd64fa702013ec34322a1dca4923232f

# Programs whose tests put their sockets into the project itself, chosen by hand on 26 December 2026. We read their test scripts
# for that, and ran them without the tool to get the setups right. Needs tcl, and on Ubuntu libpsl-dev, libestr-dev,
# libfastjson-dev, libprotobuf-c-dev, protobuf-c-compiler, libsnappy-dev, uuid-dev and libcurl4-openssl-dev.
list=inside
project valkey valkey-io/valkey 23212cc2b1d79de9a9ddf832ae823bd75b3c5448 'make -j4 MALLOC=libc' \
  './runtest --clients 3 --single integration/valkey-cli --single unit/introspection --single integration/valkey-benchmark --single unit/other' 120
project curl curl/curl e31d22f8650c2d7673f1db78aa1f404f8bdbd133 \
  'autoreconf -fi && ./configure --with-openssl --disable-ldap && make -j4 && make -j4 -C tests' \
  'cd tests && perl runtests.pl -a -n 1467 1468 1470 1 to 120' 120
project ovs openvswitch/ovs 64638dac3fc5d122e01a1236fb8a2d959b9e82e4 './boot.sh && ./configure && make -j4' \
  "make check TESTSUITEFLAGS='-j3 1-1200'" 120
project rsyslog rsyslog/rsyslog 67acf33febaa5651af4418ee6738f18c8703fcb6 './autogen.sh --enable-testbench --enable-imdiag --enable-omstdout \
  --disable-generate-man-pages --disable-klog --disable-libgcrypt && make -j4' "cd tests && make check TESTS='$(
  printf 'imuxsock_%s.sh ' logger legacy traillf ccmiddle scm_rights logger_ruleset annotate_large)'" 120

# Projects with a readme.md, a Readme.md, a Test, a Docs or an INSTALL in the top folder, picked on 27 December 2026. Build tools ask for
# such names in other letters. docs/NOTES.md has the rule. It was fixed before the first run. On Ubuntu they need libdbus-1-dev, libssl-dev,
# libcurl4-openssl-dev, libpq-dev, libx11-dev, libxi-dev, libgl-dev and libasound2-dev.
list=names
named() {
  local setup command
  case $1 in
    rust)   setup='cargo fetch' command='cargo package --workspace --list --allow-dirty > /dev/null; cargo build --offline' ;;
    python) setup='python -m venv .venv; . .venv/bin/activate; python -m pip install -q build pytest pytest-mock pytest-asyncio && { python -m pip install -q -e . || true; }
                   for g in test tests dev; do python -m pip install -q --group $g || python -m pip install -q -e ".[$g]"; done; true'
            command='. .venv/bin/activate; python -m build -o out; python -m pytest -q' ;;
    make)   setup=true command='make -j4; make test; make install PREFIX=/usr/local DESTDIR="$PWD/stage"' ;;
  esac
  project "${2#*/}" "$2" "$3" "$setup" "$command" 120
}
named rust inotify-tools/inotify-tools 68d6fb537c7cb53bbf535e162e3db529226d0026
named rust pythops/bluetui fdb20b9438bfd3a7a789a46d8773c312f9084927
named rust pythops/impala 94b7e9f60b955633692f10762c0f5d400cc2ce4b
named rust zhboner/realm 7e9f44c4b6414079fdd7ed27eea155066df80dd9
named rust trishume/syntect 8e5b9a72db01a99037efde3e8852e217947d929d
named rust theryangeary/choose f1c53eef5706a767b7327889c2bf1c09a3c4006e
named rust uiua-lang/uiua 9f9d2ba1e8a94932a434b047eed5d6676de7eca2
named rust PhilipK/BoilR 3f27b1aef337b5813e023f3664ee373c0344ca23
named python vastsa/FileCodeBox 3cda2669d2d546ce0dd451e2f35c5d2afec5e1c8
named python Upsonic/Upsonic 101f0313b0ddb96cd4078354879b2ff57005db29
named python HaujetZhao/CapsWriter-Offline 84912d5218ee5e51e216c54dc15a1cb0f466eb76
named python kijai/ComfyUI-WanVideoWrapper a7439db30bed0c5b5fa437d77ae8a7bb220dfd00
named python zju3dv/EasyMocap e6006fd3814d5f8ad45a7ce965beb9bcc90767f2
named python calibrain/shelfmark 443a45e66c48efe7a94b0f05329515fde7d00d28
named python autokey/autokey 58d488bb0160953b9eb4b6b571dfc01b729e42c2
named python celery/kombu 93f1a752d7d50ea26e850473edd560479a3fdfb9
named make clibs/clib 706e67866a9a32cb6fe4aac5ed0fc98803c07ceb
named make psycopg/psycopg2 7d0375492ec3707b82b89f632c9654b400466d86
named make unbit/uwsgi 4a49023cba8f9f3d1361e53376d4b5265a082f11
named make ClassiCube/ClassiCube 6c7bddc2283dc51b80f14b9c2c2eb7bd5dc8ab11
named make RRZE-HPC/likwid 676a4edd04705dff72564db77ca8d15f2fbcdd84
named make JohnEarnest/Decker f3bf09b8ddaa7aa69a37360a03cf210e508a7283

for n in $wanted; do
  if [[ "$known" != *" $n "* ]]; then echo "no project or list is called $n" >&2; exit 2; fi
done
in_turn 4 prepare
in_turn "${JOBS:-1}" measure
{
  echo "| Project | Exit code | Mismatches | Notes | Requests (inside) | Time |"
  echo "|---|--:|--:|--:|--:|--:|"
  for n in "${names[@]}"; do cat "$work/$n.row"; done
} | tee "$work/table.md"
for n in "${names[@]}"; do cat "$work/$n.why" 2> /dev/null; done | tee "$work/details.txt"
python -I "$here/renames.py" "$here/renames.tsv" "$work" | tee -a "$work/details.txt"
