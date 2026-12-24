#!/bin/sh
# Builds magpie_bot inside a clean checkout of MAGPIE 0.2 or later (December 2026):
#   tools/build_magpie_bot_02.sh /path/to/MAGPIE [CSW24|NWL23] [book] [census]
# (tools/build_magpie_bot.sh is for the October pin 375ad953e20d.)  It follows MAGPIE's own
# setup.sh: its data, its word maps and `make release`, the profile-guided build its authors
# recommend, with the bot in place of MAGPIE's command line.  "book" also fetches its opening
# book (CSW24 only, 632 MB).  "census" (24 December and later) steers the chooser's simulations with
# its census, as its sim command does and its chooser does not (magpie_bot_02_census.patch).
# Needs clang 15 or newer with llvm-profdata, make and curl.
set -e
M=${1:?usage: build_magpie_bot_02.sh MAGPIE_DIR [LEXICON] [book]}
LEX=${2:-CSW24}
HERE=$(cd "$(dirname "$0")" && pwd)
EXTRA=" $3 $4 "
cd "$M"

# Its data, from the commit of MAGPIE-DATA that this version of MAGPIE pins, checked here.
./download_data.sh > /dev/null
grep "data/lexica/$LEX\.\|data/strategy/$LEX[._]\|english\|standard15" > /tmp/magpie-data.sha256 << 'EOF'
62ca7a84f07429a9976f77a4f74b94911aca5d49cce050dce72dd0e032c0566f  data/lexica/CSW24.kwg
1937df3fd5dc1882e6c283bdc0c8870ecf25b38645cb214fd4802d302ad34dea  data/lexica/CSW24.klv2
532cc1c033b113717bb50d21f44919f60f5153f19bd85c4da9e9aebf78dc3152  data/lexica/CSW24.rvt
222d37ae5057fa0a091992c1a0a1a9f46d2086a5d772369cc316529ed6630e03  data/strategy/CSW24.pat
114f1f0a5978a9afcc4db64ced77ebdb99c88082f3e77b9069f747f1fd7b2c30  data/strategy/CSW24_pegadjust.csv
3e74af981fdd974e107283f686da0fe4b7ec84ad0d825d444330c338c33b91ba  data/lexica/NWL23.kwg
8ff8db0d2eacf3482041e6dd51957bdc0ccc777184f91ea29d868c253c45fa03  data/lexica/NWL23.klv2
f742f2777d4ca25df804e8310e3be8c8c26765059ae24e788356a67e1f4607a4  data/lexica/NWL23.rvt
d5e29503741b19441ec0cbbd87a6093da665d983b674132a801d92185555d14e  data/strategy/NWL23.pat
d44b2dc5a035c81d809534dde9860556e76931a3f034d7b91700480699057cdc  data/strategy/NWL23_pegadjust.csv
34c072d285e64973cfa0bd044f4d70f128677578c30993a35d85a5c607bc0417  data/strategy/winpct_english.csv
e698ce0b93e025daccd3390107a914d74581c4603de38df65131768b1c6f9102  data/letterdistributions/english.csv
c1a81c35a7730f64abcca23c8c56cc872e892a68f95289a4189b373c8cc5a01f  data/layouts/standard15.txt
EOF
sha256sum --quiet -c /tmp/magpie-data.sha256
case "$EXTRA" in *" book "*) ./download_data.sh --book > /dev/null 2>&1 ;; esac # checks its own SHA-256 sums

# The word maps its fast move generation needs; the release build trains on CSW24's.
make magpie BUILD=no_pgo_release > build.log 2>&1 || { tail -40 build.log; exit 1; }
for l in $(printf '%s\n' CSW24 "$LEX" | sort -u); do
  bin/magpie convert dawg2text "$l" > /dev/null
  bin/magpie convert text2wordmap "$l" -threads 4 > /dev/null
done

# The same change for two versions of play_chooser.c: since 23 December its search table starts small and grows.
P=magpie_bot_02.patch
if grep -q "^play_chooser_get_endgame_tt(PlayChooser \*play_chooser) {" src/impl/play_chooser.c; then P=magpie_bot_02_24dec.patch; fi
patch -p1 < "$HERE/$P"
case "$EXTRA" in *" census "*) patch -p1 < "$HERE/magpie_bot_02_census.patch"; P="$P, magpie_bot_02_census.patch" ;; esac
cp "${BOT:-$HERE/magpie_bot_02.c}" cmd/magpie.c # BOT: another program in its place (tools/race)
make release > build.log 2>&1 || { tail -40 build.log; exit 1; }
ls -d obj/pgo_use-* > /dev/null # without clang `make release` quietly builds without the profile
mv bin/magpie bin/magpie_bot
git checkout -q -- cmd/magpie.c
echo "built $M/bin/magpie_bot"

# Record exactly what was built, so every match can name its opponent (pass this file
# to tools/referee.py with --a-info or --b-info).
{
  echo "engine: MAGPIE $(sed -n 's/^#define MAGPIE_VERSION "\(.*\)"/\1/p' src/impl/config.c)"
  echo "commit: $(git rev-parse HEAD) ($(git show -s --format=%cs HEAD))"
  echo "tracked files changed: $(git status --porcelain --untracked-files=no | wc -l | tr -d ' ') ($P: one search table of 4% of RAM for every solve, a flat time a move)"
  echo "toolchain: $(ls obj | sed -n 's/^pgo_use-\([a-z]*[0-9]*\)-.*/\1/p'), make release (profile-guided with $(grep -o 'llvm-profdata[^ ]*' build.log | head -1), -O3 -flto -march=native)"
  echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "data: MAGPIE-DATA $(sed -n 's/^DATA_COMMIT="\(.*\)"/\1/p' download_data.sh), data-$(sed -n 's/^DATA_VERSION="\(.*\)"/\1/p' download_data.sh) (checked against SHA-256), word map made with convert text2wordmap"
} > bin/magpie_bot.provenance
cat bin/magpie_bot.provenance
