#!/bin/bash
# Lab: do the new checks (selftest.yml, nightly.yml) pass on the real code and fail on planted faults?   rows.sh  (JOB 0..7)
mkdir -p out
F="-std=c++17 -pthread"
MUT="m01_found_always_exact m02_exact_not_asked_at_the_end m03_torn_entries m04_no_check m05_unfinished_is_done m06_other_iterations_order m07_store_when_stopped m08_later_counts_as_bound m09_not_rotated m10_found_place_lost m11_busy_never_ends m12_root_margin_exact m13_no_second_search m14_helpers_no_time m15_iterations_not_left"
with() { mkdir -p "/tmp/$1/tools"; cp "$2" "/tmp/$1/tilefish.cpp"; cp tools/endgame_check.cpp "/tmp/$1/tools/"; }  # NAME ENGINE: a tree with another engine
NUMBER=$JOB; JOB=${1:-$JOB}
case "$JOB" in
0)
  g++ -O2 $F -Wall -Werror tools/endgame_check.cpp -o endgame_check && g++ -O2 $F -Wall -Werror tilefish.cpp -o tilefish
  for seed in 1 2 3; do e=0; ./endgame_check ENABLE.txt 60 $seed > out/real$seed.txt || e=$?; echo "== real, 60 s: exit $e"; tail -2 out/real$seed.txt; done
  ./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | grep -o "checksum.*"
  python3 - <<'EOF'
import re, subprocess, yaml
step = next(s for s in yaml.safe_load(open(".github/workflows/selftest.yml"))["jobs"]["build-and-test"]["steps"] if "letter for letter" in s.get("name", ""))["run"]
run = lambda: subprocess.run(["bash", "-e", "-c", step], capture_output=True, text=True)
a = run(); print("lists as they are: exit", a.returncode, a.stdout.split())
b = open("CEL.txt", "rb").read(); at = b.rindex(b"ZOO"); open("CEL.txt", "wb").write(b[:at] + b"ZOA" + b[at + 3:])
a = run(); print("one letter changed: exit", a.returncode, a.stdout.split())
EOF
  ;;
1)  # as nightly.yml does it
  g++ -O1 -g $F -fsanitize=thread tools/endgame_check.cpp -o ec & g++ -O1 -g $F -fsanitize=thread tilefish.cpp -o tt & wait
  e=0; t0=$SECONDS; ./ec ENABLE.txt 200 5 > out/ec.txt 2>&1 || e=$?; echo "== endgame_check, thread checker, 200 s: exit $e, $((SECONDS - t0)) s, $(grep -c 'WARNING: Thread' out/ec.txt) reports"; tail -2 out/ec.txt
  e=0; t0=$SECONDS; ./tt --threads 3 "selftest quick" > out/tt.txt 2>&1 || e=$?; echo "== self-test, thread checker: exit $e, $((SECONDS - t0)) s, $(grep -c 'WARNING: Thread' out/tt.txt) reports"; tail -1 out/tt.txt ;;
2)  # two clashes of threads: a plain write into the shared table, and no lock around the round's result
  python3 - <<'EOF'
s = open("tilefish.cpp", encoding="utf-8").read()
def put(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) >= 1, (name, a); t = t.replace(a, b, 1)
    open("/tmp/%s.cpp" % name, "w", encoding="utf-8").write(t)
put("plain_write", ("      a.store(x, std::memory_order_relaxed);\n", "      *reinterpret_cast<volatile u64*>(&a) = x;\n"))
put("no_lock", ("        const std::lock_guard<std::mutex> hold(round_.lock);\n        w.depth = round_.depth", "        w.depth = round_.depth"))
EOF
  for n in plain_write no_lock; do with $n /tmp/$n.cpp; g++ -O1 -g $F -fsanitize=thread /tmp/$n/tools/endgame_check.cpp -o ec_$n & done; wait
  for n in plain_write no_lock; do e=0; ./ec_$n ENABLE.txt 100 5 > out/$n.txt 2>&1 || e=$?; echo "== $n: exit $e, $(grep -c 'WARNING: Thread' out/$n.txt) reports"; grep SUMMARY out/$n.txt | sort | uniq -c | sort -rn | head -3 | cut -c1-200; done ;;
f)  # all faults of the review in the shared search, one processor pair each, two or three a job
  git show origin/lab-rev93:tools/lab/rev93.py > /tmp/rev93.py
  k=0; mine=()
  for n in real $MUT; do [ $((k++ % JOBS)) = "$NUMBER" ] && mine+=("$n"); done
  for n in "${mine[@]}"; do
    if [ $n = real ]; then with real tilefish.cpp; else python3 /tmp/rev93.py $n && with $n /tmp/v_$n.cpp; fi
    g++ -O2 $F -Wall -Werror /tmp/$n/tools/endgame_check.cpp -o ec_$n &
  done; wait
  for n in "${mine[@]}"; do
    for t in 30 90; do e=0; ./ec_$n ENABLE.txt $t 1 > out/$n-$t.txt || e=$?
      echo "== $n, $t s: exit $e, $(grep -c '^BAD' out/$n-$t.txt) bad, $(grep -c 'cut off:' out/$n-$t.txt) of them cut off"; grep '^BAD' out/$n-$t.txt | head -2 || true; tail -1 out/$n-$t.txt; [ $e = 0 ] || break; done
  done ;;
esac
true
