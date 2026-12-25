#!/bin/bash
# refused.sh: the self-test on the code as it is (job 1) and with threads started without the net (job 0: has to FAIL)
if [ "$JOB" = 0 ]; then
  python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n"); a = "  } catch (const std::system_error&) {\n  }\n  for (; k < n; ++k) work(k);"
assert s.count(a) == 1; open("tilefish.cpp", "w", encoding="utf-8", newline="").write(s.replace(a, "  } catch (const std::bad_alloc&) {\n  }\n  for (; k < n; ++k) work(k);"))
PY
fi
g++ -O2 -std=c++17 -pthread tilefish.cpp -o tf_native && ./tf_native --threads 2 "selftest quick" > st.txt 2>&1; code=$?
grep -iE "FAIL|terminate|system gives" st.txt | head; tail -3 st.txt
echo "RESULT job $JOB: exit $code (job 0 has to fail, job 1 has to pass)"
