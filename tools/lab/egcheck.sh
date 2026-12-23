#!/bin/bash
# Lab: does the engine still pass?  Self-test, fixed-work checksum, best plays against full generation, and the self-test
# and an endgame bench with sanitizers; side by side.
mkdir -p out
g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish & a=$!
g++ -O1 -g -std=c++17 -pthread -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer tilefish.cpp -o tilefish_san & b=$!
wait $a || exit 1
wait $b || exit 1
./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | tail -1 | grep -o "checksum.*"
(timeout 900 ./tilefish --lexicon ENABLE.txt --threads 2 "selftest quick" > out/selftest.txt 2>&1; echo "self-test exit $?"; grep -E "FAIL|terminate" out/selftest.txt | head; tail -1 out/selftest.txt) &
(./tilefish --lexicon ENABLE.txt "verifybest 10000" | tail -1) &
(timeout 1500 ./tilefish_san --lexicon ENABLE.txt --threads 2 "selftest quick" > out/san.txt 2>&1; echo "sanitizers, self-test: exit $?"; grep -E "FAIL|ERROR|runtime error" out/san.txt | head -5; tail -1 out/san.txt | cut -c1-200) &
(timeout 600 ./tilefish_san --lexicon ENABLE.txt --threads 2 "benchendgame 12 2" > out/san2.txt 2>&1; echo "sanitizers, endgames: exit $?"; tail -1 out/san2.txt | cut -c1-200) &
wait
