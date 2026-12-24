#!/bin/sh
# Macondo loads Tilefish over SIU (docs/SIU.md) and plays whole games with it; then the protocol's
# own conformance tool.   tools/siu_macondo/run.sh ./tilefish LEXICON LEXICON.kwg GAMES MILLISECONDS
# Needs git, Go and Python.  Works in ${TMPDIR:-/tmp}/siu.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
ENGINE=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
LIST=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
W=${TMPDIR:-/tmp}/siu
mkdir -p "$W"
fetch() {  # name, repository, commit
  [ -d "$W/$1" ] || git clone --quiet --filter=blob:none "https://github.com/$2" "$W/$1"
  git -C "$W/$1" checkout --quiet "$3"
}
fetch open-protocols woogles-io/open-protocols 605b884d
fetch macondo domino14/macondo 2cb43ae48fad2ff461d8f369c217ebe0f0120a7a

# Its positions name word lists of their own; the engine gets the one there is.
sed 's/"lexicon": "[A-Z0-9]*"/"lexicon": "'"$2"'"/' "$W/open-protocols/siu/conformance/positions.json" > "$W/positions.json"
python3 "$W/open-protocols/siu/conformance/siu_conformance.py" --positions "$W/positions.json" -- "$ENGINE"

mkdir -p "$W/macondo/cmd/siu_macondo" "$W/macondo/data/lexica/gaddag"
cp "$HERE/main.go" "$W/macondo/cmd/siu_macondo/"
cp "$LIST" "$W/macondo/data/lexica/gaddag/$2.kwg"
cd "$W/macondo"
go build -o "$W/siu_macondo" ./cmd/siu_macondo
MACONDO_DATA_PATH="$W/macondo/data" MACONDO_SIU_LOG="$W/session.log" "$W/siu_macondo" "$ENGINE" "$2" "$4" "$5"
