#!/bin/sh
# Builds Crab inside its own checkout:   tools/build_crab_bot.sh /path/to/Crab
# Crab (github.com/Tomodovodoo/Crab, MIT or Apache-2.0) speaks the SIU protocol, so nothing is
# added to it: tools/siu_bot.py starts `crab siu` and plays it under the referee.  Needs rustup.
set -e
M=${1:?usage: build_crab_bot.sh CRAB_DIR}
cd "$M"
# The compiler its authors build their releases with.
RUST=$(sed -n 's/^ *RUST_TOOLCHAIN: "\(.*\)"$/\1/p' .github/workflows/release.yml)
rustup toolchain install "$RUST" --profile minimal > /dev/null 2>&1
RUSTFLAGS="-C target-cpu=native" cargo "+$RUST" build --release --locked \
  --manifest-path crab_arena/Cargo.toml --bin crab-arena
cp crab_arena/target/release/crab-arena crab
echo "built $M/crab"

# Record exactly what was built, so every match can name its opponent (pass this file
# to tools/referee.py with --a-info or --b-info).
{
  echo "engine: $(./crab --version)"
  echo "commit: $(git rev-parse HEAD 2>/dev/null || echo unknown)"
  echo "tracked files changed: $(git status --porcelain --untracked-files=no 2>/dev/null | wc -l | tr -d ' ')"
  echo "toolchain: $(rustc "+$RUST" --version), release profile, -C target-cpu=native"
  echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "settings: crab-deep-v2, its engine for the CPU (default features, no CUDA), over SIU: go auto movetime"
} > crab.provenance
cat crab.provenance
