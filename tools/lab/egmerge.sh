#!/bin/bash
# Lab: the shared endgame search after main was merged into it (25 December 2026).   egmerge.sh PART...
#   one: whole solves on one thread, node for node as in main; budget: solves with a budget, those that ask who wins, checksum;
#   many: several threads against one; forget: threads that forget all the time; late: ended at any moment; tsan, asan;
#   webENABLE, webCSW24: 40 games on eight threads in the browser's engine; webfull: the same without the share of the memory
mkdir -p out
B=${REF:-origin/endgame-threads-2}; M=${WAS:-origin/main}
git show $B:tilefish.cpp > tilefish.cpp; git show $M:tilefish.cpp > /tmp/was.cpp; cp tilefish.cpp /tmp/now.cpp
echo "now $(git rev-parse --short $B), was $(git rev-parse --short $M); $(lscpu | grep 'Model name' | cut -d: -f2 | xargs)"
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv; gzip -dc tools/lab/eg_values.tsv.gz > /tmp/values.tsv
lab() { g++ -O3 -march=native -std=c++17 -pthread $4 -DENGINE="\"/tmp/$2.cpp\"" tools/lab/$1.cpp -o $3 || exit 1; } # program, engine, name
for part in "$@"; do
  echo "=== $part, $(date +%T)"
  case $part in
  one) # by ONE solver after the other, so that each solve has the same salt in both
    for n in was now; do lab eglab $n eglab_$n & done; wait
    for from in ${FROMS:-5}; do
      for n in was now; do
        cp /tmp/values.tsv /tmp/v.tsv
        PICKS=out/one-$n-$from.tsv ./eglab_$n "$LEXFILE" /tmp/positions.tsv /tmp/v.tsv 30000 1 0.01 12 $from | tail -1 | cut -c1-250
        cut -f1-5,7 out/one-$n-$from.tsv | grep -P '^\d+\t[^\t]*\t1' > /tmp/one-$n
      done
      echo "from $from: $(wc -l < out/one-now-$from.tsv) endgames, proven by main $(wc -l < /tmp/one-was), now $(wc -l < /tmp/one-now), $(awk -F'\t' '{s+=$5} END{print s}' /tmp/one-now) nodes; $(diff /tmp/one-was /tmp/one-now | grep -c '^>') different (move, depth, nodes, points)"
    done ;;
  budget)
    for n in was now; do lab eglab $n eglab_$n & lab egwho $n egwho_$n & done; wait
    for b in 10 3000 100000; do
      for n in was now; do
        cp /tmp/values.tsv /tmp/v.tsv
        SOLVE_THREADS=3 MAX_NODES=$b PICKS=out/budget-$n-$b.tsv ./eglab_$n "$LEXFILE" /tmp/positions.tsv /tmp/v.tsv 1000 4 0.01 4 2 > /dev/null
        cut -f1-5,7 out/budget-$n-$b.tsv > /tmp/b-$n
      done
      echo "budget of $b nodes: $(wc -l < /tmp/b-now) endgames, $(cut -f3 /tmp/b-now | grep -c 1) proven, $(awk -F'\t' '{s+=$5} END{print s}' /tmp/b-now) nodes, $(diff /tmp/b-was /tmp/b-now | grep -c '^>') different"
    done
    for k in 1 2 3; do for n in was now; do
      ./egwho_$n "$LEXFILE" /tmp/positions.tsv 6 1 > out/who_$n.txt 2> /tmp/err.txt; echo "$n $(tail -1 /tmp/err.txt)"
    done; done
    echo "who wins: $(wc -l < out/who_now.txt) solves, $(diff out/who_was.txt out/who_now.txt | grep -c '^>') different"
    g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish
    clang++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish_clang && echo "g++ and clang: no warnings"
    ./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | tail -1
    g++ -O2 -std=c++17 -pthread /tmp/was.cpp -o tilefish_was
    for k in 1 2; do for n in tilefish_was tilefish; do echo "$n $(./$n --lexicon ENABLE.txt --threads 1 "benchendgame 30 10" | tail -1)"; done; done ;;
  many)
    lab egmany now egmany
    e=0; ./egmany "$LEXFILE" /tmp/positions.tsv ${EVERY:-4} ${JOB:-0} ${LIMIT:-5} "${THREADS:-1 2 3 4 8}" > out/many-$JOB.txt || e=$?
    echo "exit $e"; tail -12 out/many-$JOB.txt ;;
  forget) # the lists and what MoveGen remembers: next to nothing, so that a thread forgets all the time, also in mid-search
    python3 - <<'P'
s = open("/tmp/now.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
for a, b in (("MAX_PLAYS = (size_t)1 << 19;", "MAX_PLAYS = (size_t)1 << 11;"), ("MAX_FILLS = (size_t)1 << 17;", "MAX_FILLS = (size_t)1 << 8;"),
             ("    void forget() {\n      plays.clear();", "    void forget() {\n      ++forgets.n;\n      plays.clear();"),
             ("class EndgameSolver {\n", "inline struct Forgets {\n  std::atomic<long> n{0};\n  ~Forgets() { std::fprintf(stderr, \"forgot %ld times\\n\", n.load()); }\n} forgets;\nclass EndgameSolver {\n")):
    assert s.count(a) == 1, (s.count(a), a)
    s = s.replace(a, b)
open("/tmp/small.cpp", "w", encoding="utf-8").write(s)
P
    lab egmany small egmany_s & lab egone small egone_s & lab egone now egone_n & wait
    for n in n s; do
      MOST=60 ./egone_$n ENABLE.txt 0-900 "0" "1" 1 60 18 > out/forget_$n.txt; grep "threads 1:" out/forget_$n.txt | sed 's/ [0-9.]* s, .*//' > /tmp/f_$n
    done
    echo "one thread, $(wc -l < /tmp/f_s) lines: $(diff /tmp/f_n /tmp/f_s | grep -c '^>') with other values, depths or nodes when all is forgotten all the time"; tail -1 out/forget_n.txt; tail -1 out/forget_s.txt
    MOST=200 BRIEF=1 ./egone_s ENABLE.txt 0-9000 "0 2" "1 2 4 8" 1 60 18 2>&1 | tail -12
    e=0; ./egmany_s "$LEXFILE" /tmp/positions.tsv 24 7 10 "1 2 4 8" > out/many_small.txt 2>&1 || e=$?; echo "endgames of games: exit $e"; tail -8 out/many_small.txt ;;
  late)
    sed 's/  \/\/ `me` is the side to move\./  void set_trial(int) {}/' /tmp/was.cpp > /tmp/was2.cpp
    lab egstop was2 egstop_was & lab egstop now egstop_now & wait
    for s in 1 2; do for n in was now; do echo "$n, seed $s"; ./egstop_$n ENABLE.txt 1500 $s; done; done ;;
  tsan)
    g++ -O1 -g -std=c++17 -pthread -fsanitize=thread tilefish.cpp -o tilefish_tsan &
    g++ -O1 -g -std=c++17 -pthread -fsanitize=thread -DENGINE='"/tmp/now.cpp"' tools/lab/egmany.cpp -o egmany_tsan & wait
    export TSAN_OPTIONS="halt_on_error=0 exitcode=66 history_size=4"
    e=0; ./egmany_tsan "$LEXFILE" /tmp/positions.tsv 40 3 3 "2 4 8" > out/many_tsan.txt 2>&1 || e=$?
    echo "endgames of games: exit $e, $(grep -c 'WARNING: ThreadSanitizer' out/many_tsan.txt) warnings"; tail -3 out/many_tsan.txt
    e=0; timeout 9000 ./tilefish_tsan --lexicon ENABLE.txt --threads 4 "selftest quick" > out/tsan.txt 2>&1 || e=$?
    echo "self-test: exit $e, $(grep -c 'WARNING: ThreadSanitizer' out/tsan.txt) warnings"
    grep "SUMMARY: ThreadSanitizer" out/tsan.txt | sort | uniq -c | sort -rn | cut -c1-220 | head; grep FAIL out/tsan.txt; tail -1 out/tsan.txt | cut -c1-200 ;;
  asan)
    g++ -O1 -g -std=c++17 -pthread -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -DENGINE='"/tmp/now.cpp"' tools/lab/egmany.cpp -o egmany_asan
    e=0; ./egmany_asan "$LEXFILE" /tmp/positions.tsv 20 9 3 "1 2 4 8" > out/many_asan.txt 2>&1 || e=$?
    echo "endgames of games: exit $e, $(grep -c 'ERROR: \|runtime error' out/many_asan.txt) errors"; tail -4 out/many_asan.txt ;;
  web*)
    if ! command -v em++ > /dev/null; then
      git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
      (cd /tmp/emsdk && ./emsdk install 6.0.11 && ./emsdk activate 6.0.11) > out/emsdk.txt 2>&1; . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
    fi
    git checkout -q $B -- web CSW24.klv2 CSW24.win ENABLE.win
    if [ $part = webfull ]; then
      sed -i 's/start(share(nthreads));/start(1);/' tilefish.cpp; cmp -s tilefish.cpp /tmp/now.cpp || echo "changed: every thread of a shared search remembers all it may"
    fi
    sh web/build.sh 2>&1 | tail -1
    if [ $part = webCSW24 ]; then
      cp CSW24.kwg web/dist/data/ENABLE.kwg; cp CSW24.klv2 web/dist/data/ENABLE.klv2; cp CSW24.win web/dist/data/ENABLE.win
    fi
    e=0; node web/memory.js ${GAMES:-40} > out/$part.txt 2>&1 || e=$?
    echo "$part: exit $e, $(grep -c '^game' out/$part.txt) games, most $(grep -o '[0-9]* MB' out/$part.txt | sort -n | tail -1)"; tail -4 out/$part.txt | cut -c1-300
    rm -rf web/dist; cp /tmp/now.cpp tilefish.cpp ;;
  esac
done
echo "=== end, $(date +%T)"
