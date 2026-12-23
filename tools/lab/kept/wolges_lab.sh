#!/bin/sh
# TEMPORARY: the lab job's work.  RUNS holds runs apart by ";", each one of
#   PAIRS MS UNTIL_BAG SEED | SETTINGS A | SETTINGS B     a match in one process
#   table GAMES SEED                                      record a win% table for "table=1"
#   leaves PAIRS SEED | RECIPE                            Wolges' census leaves against MAGPIE's
#   compare PAIRS SEED | leave compare's own options      its own harness
set -e
W="$HOME/wolges"
D="$HOME/wolges-data"
leave() {
  [ -x "$W/target/release/leave" ] || (cd "$W" && cargo +1.100.1 build --quiet --release --locked --bin leave)
  "$W/target/release/leave" "$@"
}
echo "$RUNS" | tr ';' '\n' | while IFS='|' read -r how a b; do
  [ -n "$how" ] || continue
  # shellcheck disable=SC2086
  set -- $how
  case "$1" in
    table)
      leave winpct "$D/$LEX.kwg" "$D/$LEX.klv2" "$D/win_pct.csv" "$2" --seed "$3" --quiet
      wc -c "$D/win_pct.csv"
      leave winpct-eval "$D/$LEX.kwg" "$D/$LEX.klv2" "$D/win_pct.csv" 200000 --seed 4999 --quiet | tail -20
      ;;
    leaves)
      (cd "$D" && time leave census "$LEX.kwg" - - $a --seed "$3" --quiet > census.log 2>&1; tail -3 census.log; ls -la)
      leave compare "$D/$LEX.kwg" "$D/$LEX.klv2" "$(ls -t "$D"/census-leaves-*.klv2 | head -1)" "$2" --seed "$3" --quiet | tail -12
      ;;
    compare)
      leave compare "$D/$LEX.kwg" "$D/$LEX.klv2" "$D/$LEX.klv2" "$2" --seed "$3" --quiet $a | tail -12
      ;;
    *) "$W/bin/wolges_bot" lab "$D" "$LEX" "$1" "$2" "$3" "$4" "$a" "$b" ;;
  esac
done
