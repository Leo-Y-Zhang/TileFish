#!/bin/sh
# Macondo's own shell with Tilefish as its engine, after tools/siu_macondo/run.sh.   (lab only)
#   tools/lab/siu_shell.sh ./tilefish LEXICON
ENGINE=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
W=${TMPDIR:-/tmp}/siu
cd "$W/macondo" && go build -o "$W/shell" ./cmd/shell || exit 1
E=15/15/15/15/15/15/15/15/15/15/15/15/15/15/15
G="5BERGS5/4PA3U5/2QAID3R5/3BEE3F2S2/1P1ET2VIATIC2/MA1TAW3c2H2/ES3IS2E2A2/AT1FOLIA4V2/LI1L1EX1E6/1N1O1D2N2Y3/1GNU2C1JETE3/2ER2OHO2N3/2O3GOY6/1INDOW1U7/4DORR7"
(
  echo "setconfig zig-engine $ENGINE"
  echo "load cgp $E AEINRST/ 0/0 0 lex $2;"
  sleep 3; echo "gen 5"
  sleep 3; echo "sim -stop 99 -stopcap 300"
  sleep 20; echo "sim show"
  sleep 1; echo "load cgp $E / 0/0 0 lex $2;"
  sleep 1; echo "load cgp $G IKLMTZ/AEINRU? 0/0 0 lex $2;"
  sleep 3; echo "gen 3"
  sleep 3; echo "endgame"
  sleep 25; echo "exit"
) | MACONDO_DATA_PATH="$W/macondo/data" MACONDO_SIU_LOG="$W/shell.log" timeout 120 "$W/shell" 2>&1 | cut -c1-150 | tail -90
echo "--- asked of the engine, and its errors"
grep " > \|error\|ignored\|bestmove" "$W/shell.log" | cut -c1-200 | tail -40
