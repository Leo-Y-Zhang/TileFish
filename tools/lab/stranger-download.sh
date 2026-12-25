# The players' guide, step by step, as somebody without a GitHub account would do it (no token).
unset GH_TOKEN GITHUB_TOKEN; O="$PWD/out"; mkdir -p dl; cd dl
case "$(uname -s)" in Linux) F=linux-x86_64; X=./tilefish;; *) F=windows-x86_64; X=./tilefish.exe;; esac
B=https://github.com/TilefishDev/TileFish/releases/latest/download; V=v2.2.5
{
for f in tilefish-$V-$F.zip SHA256SUMS tilefish-$V.sigstore.json; do curl -sSLO "$B/$f"; done; ls -l
echo "--- checksum"; cat SHA256SUMS
if [ $F = linux-x86_64 ]; then sha256sum -c SHA256SUMS --ignore-missing; else powershell -NoProfile -Command "Get-FileHash tilefish-*.zip"; fi
echo "--- attestation as written"; env -u GITHUB_ACTIONS gh attestation verify tilefish-$V-$F.zip --repo TilefishDev/TileFish; echo "exit $?"
echo "--- attestation with the bundle"; env -u GITHUB_ACTIONS gh attestation verify tilefish-$V-$F.zip --repo TilefishDev/TileFish --bundle tilefish-$V.sigstore.json; echo "exit $?"
echo "--- unzip"
if [ $F = linux-x86_64 ]; then unzip -q tilefish-$V-$F.zip; else powershell -NoProfile -Command "Expand-Archive tilefish-$V-$F.zip"; fi
find . -maxdepth 3 | head -40
D=$(dirname "$(find . -name "$(basename $X)" | head -1)"); cd "$D"; pwd; ls -l
echo "--- first start, then help"; printf 'help\nquit\n' | $X
echo "--- play"
(sleep 1; echo play; sleep 3; echo hello; sleep 1; echo "8H ZZZZ"; sleep 1; echo hint; sleep 6; echo "exch"; sleep 1; echo pass; sleep 20; echo unseen; sleep 1; echo resign; sleep 1; echo quit) | $X
echo "--- analyse"
(echo "gcg example.gcg 19"; sleep 1; echo "go 10"; sleep 12; echo "go 20 include J9 EH"; sleep 22; echo quit) | $X
echo "--- review"
(echo "review example.gcg 3"; sleep 100; echo quit) | $X
} > "$O/download-$F.txt" 2>&1
