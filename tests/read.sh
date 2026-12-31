#!/usr/bin/env bash
# Runs --read on projects that others wrote. Look at every mismatch by hand: some of them have wrong names.
# Then it applies the patch of --patch to the copy and reads that again. Only names that the first report left out of the patch may be left.
#   tests/read.sh TOOL NEW_FOLDER
# These are 64 of the 65 projects of the fourth group. It only downloads, at the commits below. Nothing of the projects is built or started. docs/NOTES.md says how they were picked.
set -u
tool=$(realpath "$1"); mkdir -p "$2" || exit 2; cd "$2" || exit 2
if [ -n "$(ls -A)" ]; then echo "$2 is not empty" >&2; exit 2; fi
export GIT_TERMINAL_PROMPT=0
while read -r repo commit; do
  name=${repo#*/}
  { git init -q "$name" && git -C "$name" fetch -q --depth 1 "https://github.com/$repo" "$commit" && git -C "$name" checkout -q FETCH_HEAD; } < /dev/null 2> "$name.log" ||
    { echo "$name: no download"; continue; }
  code=0; "$tool" --read --root "$name" --json "$name.json" --patch "$name.patch" < /dev/null 2> "$name.txt" || code=$?
  echo "$name: exit code $code, $(grep -c '^mismatch' "$name.txt") mismatches"
  if grep -q '^--- ' "$name.patch"; then
    git -C "$name" apply -p1 --whitespace=nowarn "$PWD/$name.patch" || echo "$name: the patch does not fit"
    "$tool" --read --root "$name" < /dev/null 2> "$name.again.txt"
    echo "$name: patched, $(grep -c '^mismatch' "$name.again.txt") mismatches left, $(grep -c '^ *not in the patch' "$name.txt") were left out"
  fi
done <<'LIST'
S1M0N38/love2d.nvim c3d219bae6909e79c9c97fdd64a4a6f6ceaa87f3
jasonjmcghee/livelove 7cf19e7d6bae861dd7be1be70e79442c5db781d6
libretro/libretro-lutro 7784e02033bf9d786ba55ea1fd33cb0c06fc66b4
Oval-Tutu/bootstrap-love2d-project 4e77f32ce0ec5d49b9c4c932646a0a3b5795e629
matiasah/shadows 25674842492553b0fe9e8acc66e05373cff89889
SiENcE/astray 1a557a8281a85d25767b324dc4a510bb57947609
camchenry/boon d394b63b8627214af93b176acce6f826d2b9a98e
jivanjyoteayurved-arch/cat-love2d-engine 46c1cef0bbfe23d794e8b3f93fd2980358042df6
TrisH0x2A/rhythm a49cb2bc9f791143eac0019328ebc19648e73559
SiENcE/luis df9b60106ee8ac29a9cfa41c8d3c0f8fc348e9e4
Rabbid76/PyGameExamplesAndAnswers 51f57d75119419447af10741fb92bbcdd5bddb91
xccds/Python_AI_Game d7385c9d51caa2ba27b4b7ca2fdc5183d36e4b19
Zingzy/hPyT 4306f73dd54b1d59cb24c938efc967e790987cfb
Bouwles/DriftSync 4e3028fb31d540f04d1dc74e944c2533381493da
strakam/generals-bots 954927f508aa47899019d66317cc313af3e9cc19
timebug/harmless 374df3c2df2a95a109019db94b65e55fa8d0af4b
VIDAKHOSHPEY22/Atari-Racer 3241d783840bd9028dd5d109938593b251a345e7
craigthomas/Chip8Python 44d4e7760912a5d91f791cdc8cbdbbee38e07bf8
qlan3/gym-games 0220815982456a20f02887b20a7d9a5fbeeedd55
jggatc/pyjsdl 02a5c935a429d0917333d3e4f1325cd596f54356
Lejiww/Triforge d658c6a72a4a27baf328c110e710f5c638809ddf
LucasJRamos/spritekiln 17ae0ea8d822b9bb543e539118516ae37d25b114
genaray/Arch.Extended 1214cae39c1df334912f8ea4dc7b9f84150565d7
AristurtleDev/monogame-aseprite b96539a181be8352ca3d560e57301d845341c1d6
sinshu/meltysynth 4ba079c9ee1453b03be7e164d254f48426f0aac3
Apostolique/Apos.Gui c366e3013eb0c3ecc26eeb65adb4192e795a12b8
Felid-Force-Studios/StaticEcs 5f89bb6485c952ac702c89f4ac5a891971fb8cb6
genaray/Arch.ZeroAllocJobScheduler 71dfca9f3114f9302a1cafdd4594ee9bf0c08772
CTR-tools/CTR-tools 8edc826ccab49099776f6431e25b4136a2ecbec3
itsBuggingMe/Frent 6b9ddde3a39c74a8fc8026b138f7e6fb56d79487
1oom-fork/1oom 2ed6f4a9172ef691dfbebd24eabece98605e1719
fiorix/cat-o-licious 48ca3751f3bb71e5f8598405e1c79357afbe829e
laanwj/sundog e56d8e2532134f0741a7f82b80f9357776779f27
OpenCrystalCaves/OpenCrystalCaves 25a4f638174a80c59bb55d44f3fc48369a66b977
davidjoffe/dave_gnukem fbda206d0aac575146b01179330484ccf1569aab
gameguild-gg/mobagen b6098005eb0595f6e64fa01e390ccf1eaa62b8ca
MaximLopez/HeartOfDarkness-SDL 77491589e50590d478bc746700e14a1e8d51a467
yuv422/cosmo-engine 6fff1a31cf12e33d48b51c56e1880fc20b4e6ceb
chermenin/REminiscence 2200e18c6e5eb710b05c5095a751882591c21cf8
DirtBagXon/model3emu-code-sinden e63dbb7274208895ebc6abad9c6188c10ca63b3e
R74nCom/sandboxels e0e986b5299062a02b96d7c63b988f9c2e8f9ece
SandroMaglione/inkline-town a25c36de142457239a856753424bc0f6af2c95a3
kenrick95/c4 a572b2af70bd8e0ef4568a6fc688dde2a2d8d131
verekia/webgamedev 3901151da0fe98e05f13650d8161d6c13900d00a
kevinleedrum/vlackjack f880514a3418c57862d4c79b2f62596b89581fb1
jaankdd6-rgb/bunny-hopping-mod 500e37c231247bd23ee85a29856091072e93eb95
mixel-games/mixel-desktop 2c2207e9c80dd369111ebb8ca2f3aa83cd1b9780
massivedev0/pac-fpom 2feb6c24499572c127778576e67d9edf4c01ad31
sumn2u/baghchal d56d73344a15ec66e44f90719fa58d62df49fe6a
mrgodhani/raven-reader 0ec1920a9916f84a6a52a01fe49b92544e0e1bc6
antares-sql/antares 40262a6e42780c6273bdae27671d394aa7a04a56
yan5xu/ququ 2a8fedea57a10f5b692464c17c0a80412eca6c95
baiy/Ctool 4f9255f7caa1049786c98a28fbd7bdcc1aef17dd
Kochava-Studios/witsy c81c7de417a6362825bced2e865184d6e3fb73ba
Caliburn-Micro/Caliburn.Micro 718b6cedad95eef160d87c217bcac79252d19dba
fluentribbon/Fluent.Ribbon 290f79afe256da31452baa333bbb2e992d8e80e0
punker76/gong-wpf-dragdrop f1d728ec873ca542a16b0cd66442c89dd407bd4b
krezio/roomy c57e6ed67009eb19fdcafb87025d0aec28eca40c
snoopwpf/snoopwpf 0522fca94cb4a46a5341d0cc7ed76158011bb1d8
flaskbb/flaskbb be939741cb72d423986f8fe4da64207d8c66c47e
supabase/supabase-py a588d6eeec8c555f6cfdaa706dcdd55d63c0c771
ChrispyBacon-dev/DockFlare e0f1f0b259f77d13faf8b5036ba5e962f74d5aba
miguelgrinberg/Flask-Migrate bce4d35a0c61d2516c76744a1f168bc6af26d55e
pinterest/querybook 15c242016d3659ff20516c2bb68e805ac6ec3cbe
LIST
