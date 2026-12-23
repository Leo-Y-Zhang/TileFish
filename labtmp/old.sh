# Does the published v2.2.3 for Linux start on processors before 2013?
sudo apt-get update -qq; sudo apt-get install -y -qq qemu-user > /dev/null 2>&1
gh release download v2.2.3 -R TilefishDev/TileFish -p '*linux*' && unzip -q *linux*.zip && cd tilefish-v2.2.3-linux-x86_64
for c in Haswell IvyBridge Nehalem core2duo; do echo "$c: $(qemu-x86_64 -cpu $c ./tilefish --quiet quit 2>&1 | tail -1)"; done
objdump -s -j .comment tilefish | tail -4
