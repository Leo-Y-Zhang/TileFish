# Which processor features are worth a second build, and does each build start on an old processor?
set -u
nproc; g++ --version | head -1
S=""; [ "$(uname -m)" = x86_64 ] && set -- "v1 -march=x86-64" "v2 -march=x86-64-v2" "v3 -march=x86-64-v3" "v3nc -march=x86-64-v3 -ffp-contract=off" "native -march=native" || \
  set -- "plain -O3" "nc -ffp-contract=off" "v82 -march=armv8.2-a" "schar -fsigned-char -ffp-contract=off"
for v in "$@"; do n=${v%% *}; ( g++ -O3 -std=c++17 -pthread -static ${v#* } tilefish.cpp -o t_$n && ls -l t_$n | awk '{print $5,$9}' ) & done; wait
for v in "$@"; do n=${v%% *}; echo "$n: $(./t_$n --quiet --lexicon ENABLE.txt 'benchsim 0 1 3000' | tail -1)"; done
for i in 1 2 3 4 5 6; do for v in "$@"; do n=${v%% *}
  echo "$n $(./t_$n --quiet --lexicon ENABLE.txt 'benchsim 0 1 40000' | grep -o '[0-9]* plies/s' | cut -d' ' -f1)"; done; done | sort -s -k1,1 | awk '{t[$1]=t[$1]" "$2; if ($2>m[$1]) m[$1]=$2} END {for (n in t) print n, "best", m[n], "plies/s:", t[n]}'
if [ "$(uname -m)" = x86_64 ]; then
  sudo apt-get install -y -qq qemu-user > /dev/null 2>&1; qemu-x86_64 --version | head -1
  for c in qemu64 Opteron_G1 "Opteron_G1,-pni" core2duo; do for n in v1 v2 v3; do
    out=$(timeout 900 qemu-x86_64 -cpu "$c" ./t_$n --quiet --threads 1 --lexicon ENABLE.txt "benchsim 0 1 3000" 2>&1); r=$?
    echo "$c $n: exit $r: $(echo "$out" | tail -1 | cut -c1-200)"; done; done
  s=$(date +%s); qemu-x86_64 -cpu "Opteron_G1,-pni" ./t_v1 --threads 2 --lexicon ENABLE.txt "selftest quick" 2>&1 | tail -2; echo "self-test under qemu: $(( $(date +%s) - s )) s"
fi
