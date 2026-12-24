#!/bin/bash
# Lab: the endgame solver on several threads, in parts so that each run is short.   egproof.sh PART... [REF]
#   one: seed 134 again and again; stress: 200 endgames; stop: ended at any moment; small: tiny tables; mutants; san: sanitizers; web
mkdir -p out
B=${REF:-origin/endgame-threads-2}
git show $B:tilefish.cpp > tilefish.cpp; echo "$B $(git rev-parse --short $B); $(lscpu | grep 'Model name' | cut -d: -f2 | xargs)"
# trial 3: ALL moves at the root in the wrong order in every iteration but the last
python3 - <<'P'
import re
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
a = re.findall(r"if \(trial_ == 2[^\n]*std::reverse[^\n]*\n", s)
assert len(a) == 1, a
open("/tmp/e.cpp", "w").write(s.replace(a[0], a[0].replace("trial_ == 2", "trial_ >= 2").replace("std::min<size_t>(4,", "std::min<size_t>(trial_ == 3 ? 1u << 30 : 4,")))
P
build() { g++ -O2 -std=c++17 -pthread $3 -DENGINE='"/tmp/e.cpp"' tools/lab/$1.cpp -o $2; }
for part in "$@"; do
  echo "=== $part, $(date +%T)"
  case $part in
  one)
    build egone egone
    ./egone ENABLE.txt 134 "0 2" "1 2 3 4 8 64" 20 60 18 > out/one.txt; grep "^trial\|WRONG\|OPEN\|NOT FIRST" out/one.txt;;
  stress)
    build egone egone
    MOST=200 BRIEF=1 ./egone ENABLE.txt 0-9000 "0 2" "1 2 3 4" 1 60 18 > out/stress.txt; tail -40 out/stress.txt;;
  order)  # all moves in the wrong order: is it the order that takes so long, or the threads?  Two sizes of the table
    build egone egone
    for bits in 18 22; do echo "table of 2^$bits"; MOST=30 ./egone ENABLE.txt 0-9000 "3" "1 2 4" 1 8 $bits > out/order_$bits.txt; tail -3 out/order_$bits.txt
      python3 - out/order_$bits.txt <<'P'
import re, sys, collections
T = collections.defaultdict(dict)
for l in open(sys.argv[1]):
    m = re.search(r"seed (\d+) trial 3 threads (\d+): solved (\d) value \S+ depth \d+ nodes (\d+) (\S+) s", l)
    if m: T[int(m[1])][int(m[2])] = (int(m[3]), int(m[4]), float(m[5]))
for t in (2, 4):
    k = [x for x in T.values() if x[1][0] and x[t][0]]
    print("%d threads: %d endgames proven by both, time %.3f of one thread's, nodes %.3f; one thread proves %d, these %d of %d" % (t, len(k), sum(x[t][2] for x in k) / sum(x[1][2] for x in k),
          sum(x[t][1] for x in k) / sum(x[1][1] for x in k), sum(x[1][0] for x in T.values()), sum(x[t][0] for x in T.values()), len(T)))
P
    done;;
  nothreads)  # the system gives only a few threads more: the engine before, and now
    build egone egone
    git show origin/few-tiles-engine:tilefish.cpp | sed 's/  \/\/ `me` is the side to move\./  void set_trial(int) {}/' > /tmp/f.cpp
    g++ -O2 -std=c++17 -pthread -DNO_SHARED -DENGINE='"/tmp/f.cpp"' tools/lab/egone.cpp -o egone_f
    for x in egone_f egone; do
      e=0; (ulimit -u $(($(ps -eLo user= | grep -c "^$(id -un)") + 12)); ./$x ENABLE.txt 134 0 64 3 20 18) > out/nothreads.txt 2>&1 || e=$?
      echo "$x: exit $e; $(tail -4 out/nothreads.txt | tr '\n' ';' | cut -c1-400)"
    done;;
  mutants)  # does the self-test see each of these?
    python3 - <<'P'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def m(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) == 1, (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/m_%s.cpp" % name, "w", encoding="utf-8").write(t)
m("right")
m("best_not_first", ("if (sharing_) std::rotate(", "if (false) std::rotate("))
m("later_forgotten", ("i < later.size() && !cut", "i < 0 * later.size() && !cut"))
m("root_forgotten", ("k < root.size() + later.size(); ++k", "k < root.size(); ++k"))
m("found_too_high", ("alpha = it_val = round_.found_value;", "alpha = it_val = round_.found_value + 1;"))
m("no_help", ("get_help && now_s() - t0 > SHARE_AFTER", "false && get_help"))
P
    for f in /tmp/m_*.cpp; do g++ -O2 -std=c++17 -pthread $f -o $(basename $f .cpp) & while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done; done; wait
    for f in /tmp/m_*.cpp; do n=$(basename $f .cpp); e=0; timeout 900 ./$n --lexicon ENABLE.txt --threads 2 "selftest quick" > out/$n.txt 2>&1 || e=$?
      echo "$n: exit $e; $(grep '2, 3 and 4 threads' out/$n.txt | cut -c1-260)"; grep FAIL out/$n.txt | grep -v '2, 3 and 4 threads' | cut -c1-160; done;;
  web)
    git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk; (cd /tmp/emsdk && ./emsdk install 6.0.11 && ./emsdk activate 6.0.11) > out/emsdk.txt 2>&1; . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
    git show $B:web/build.sh | diff -q - web/build.sh; git checkout -q $B -- web tools/research-lexicon.sh 2>/dev/null || true
    sh web/build.sh 2>&1 | tail -2; e=0; node web/smoke.js 2 > out/smoke.txt 2>&1 || e=$?; echo "smoke: exit $e"; tail -8 out/smoke.txt | cut -c1-200;;
  stop)
    build egstop egstop
    ./egstop ENABLE.txt 1500 1;;
  small)
    build egone egone
    MOST=40 BRIEF=1 ./egone ENABLE.txt 0-9000 "0 2" "1 2 4 8" 1 60 1 | tail -20
    MOST=40 BRIEF=1 ./egone ENABLE.txt 0-9000 "0 2" "1 2 4 8" 1 60 8 | tail -20;;
  san)
    build egone egone_t "-g -O1 -fsanitize=thread" & build egstop egstop_t "-g -O1 -fsanitize=thread" &
    build egone egone_a "-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all" & build egstop egstop_a "-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all" &
    wait
    for x in "MOST=10 BRIEF=1 ./egone_t ENABLE.txt 0-900 '0 1 2' '2 4 8' 1 100 18" "./egstop_t ENABLE.txt 150 2" "MOST=20 BRIEF=1 ./egone_a ENABLE.txt 0-900 '0 1 2' '1 2 4 8' 1 100 18" "./egstop_a ENABLE.txt 300 3"; do
      e=0; eval "$x" > out/san.txt 2>&1 || e=$?
      echo "$x: exit $e, $(grep -c 'WARNING: ThreadSanitizer' out/san.txt) warnings, $(grep -c 'ERROR: \|runtime error' out/san.txt) errors"; grep "SUMMARY\|runtime error" out/san.txt | sort | uniq -c | head -5; tail -9 out/san.txt | grep "trial\|solves" | cut -c1-200
    done;;
  esac
done
