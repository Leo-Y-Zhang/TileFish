# Which instruction stops the program on an old processor?
set -u
sudo apt-get update -qq; sudo apt-get install -y -qq qemu-user > /dev/null 2>&1
echo 'int main(){return 0;}' > h.cpp; g++ -O2 -static h.cpp -o hello; g++ -O2 h.cpp -o hello_dyn
printf '#include <iostream>\n#include <thread>\nint main(){std::thread t([]{std::cout<<"x\\n";});t.join();}' > i.cpp; g++ -O2 -static -pthread i.cpp -o hello_io
g++ -O3 -std=c++17 -pthread -static tilefish.cpp -o t_static & g++ -O3 -std=c++17 -pthread tilefish.cpp -o t_dyn & wait
for c in "Opteron_G1,-pni" Opteron_G1 qemu64 core2duo Nehalem Haswell max; do for p in hello hello_dyn hello_io "t_static --quiet quit" "t_dyn --quiet quit"; do
  qemu-x86_64 -cpu "$c" ./$p > o.txt 2>&1; echo "$c | $p | exit $? | $(tail -1 o.txt | cut -c1-90)"; done; done
qemu-x86_64 -cpu qemu64 -one-insn-per-tb -d in_asm,nochain -D asm.log ./t_static --quiet quit > /dev/null 2>&1; tail -12 asm.log
a=$(grep -o '^0x[0-9a-f]*' asm.log | tail -1); echo "last address $a"
objdump -d --no-show-raw-insn t_static | awk -v a="${a#0x}" 'BEGIN{sub(/^0+/,"",a)} /^[0-9a-f]+ </{f=$2} index($1,a":")==1{print f, $0; exit}'
echo "functions with AVX (ymm) instructions:"; objdump -d --no-show-raw-insn t_static | awk '/^[0-9a-f]+ </{f=$2} /%ymm|%zmm/{c[f]++} END{for(f in c) print c[f], f}' | sort -rn | c++filt | cut -c1-110 | head -40
