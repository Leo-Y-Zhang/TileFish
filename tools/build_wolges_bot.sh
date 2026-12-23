#!/bin/sh
# Builds wolges_bot inside a Wolges checkout:   tools/build_wolges_bot.sh /path/to/wolges
# Wolges (github.com/andy-k/wolges, MIT licence) is Andy Kurnia's engine; the adapter becomes
# one more binary of its crate, so its own Cargo.lock pins every dependency and its own
# .cargo/config.toml and release profile (target-cpu=native, LTO) set the flags.  Needs rustup.
set -e
W=${1:?usage: build_wolges_bot.sh WOLGES_DIR}
HERE=$(cd "$(dirname "$0")" && pwd)
RUST=1.100.1
rustup toolchain install "$RUST" --profile minimal --no-self-update >/dev/null 2>&1
mkdir -p "$W/src/bin/wolges_bot" "$W/bin"
cp "$HERE"/wolges_bot/*.rs "$W/src/bin/wolges_bot/"
cd "$W"
cargo "+$RUST" build --quiet --release --locked --bin wolges_bot
cp target/release/wolges_bot bin/wolges_bot
echo "built $W/bin/wolges_bot"

# Record exactly what was built, so every match can name its opponent (pass this file
# to tools/referee.py with --a-info or --b-info).
{
  echo "engine: Wolges"
  echo "commit: $(git rev-parse HEAD 2>/dev/null || echo unknown)"
  echo "tracked files changed: $(git status --porcelain --untracked-files=no 2>/dev/null | wc -l | tr -d ' ')"
  echo "toolchain: $(rustc "+$RUST" --version), release profile (LTO), target-cpu=native"
  echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
} > bin/wolges_bot.provenance
cat bin/wolges_bot.provenance
