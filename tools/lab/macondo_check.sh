#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds Macondo 1.0.10 and 1.0.8 as experiment.yml does and runs tools/lab/macondo_check.py on this job's share.
set -e
NEW=022e39f2ae647b096adebcf420b0f332a5d3fe53
OLD=47c8c952c477f90d117659651773e526d16bb69e
sh tools/research-lexicon.sh "$LEX"
for v in $NEW $OLD; do
  M="$HOME/macondo-$v"
  git clone -q https://github.com/domino14/macondo.git "$M" && git -C "$M" checkout -q "$v"
  sh tools/build_macondo_zig_bot.sh "$M" "$HOME/data-$v" "$LEX" > "build-$v.log" 2>&1 || { tail -30 "build-$v.log"; exit 1; }
  sha256sum "$M/bin/macondo-zig"
  (cd "$HOME/data-$v" && find . -type f -name "*$LEX*" -exec sha256sum {} +)
done
free -m | head -2
python3 -u tools/lab/macondo_check.py "$HOME/macondo-$NEW/bin/macondo-zig" "$HOME/macondo-$OLD/bin/macondo-zig" \
  "$HOME/data-$NEW" "$LEX" tools/lab/macondo_check_positions.tsv out "$JOB" "$JOBS"
