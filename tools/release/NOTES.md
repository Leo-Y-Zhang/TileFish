Tilefish, a crossword game engine. To play without installing anything, open
https://tilefishdev.github.io/TileFish/ in any browser.

| Your computer | File |
|---|---|
| Windows, 64-bit | `...-windows-x86_64.zip` |
| Mac with macOS 11 or later, Apple silicon or Intel | `...-macos.zip` |
| Linux, 64-bit Intel or AMD | `...-linux-x86_64.zip` |
| Linux, 64-bit ARM (a Raspberry Pi 4 or 5 with a 64-bit system, say) | `...-linux-arm64.zip` |

Unzip it, start `tilefish` and type `play`, or read `docs/PLAYERS.md` inside: analysing positions
and whole games, and reading what it says. Three free word lists come with it. Collins and NWL
belong to their publishers and are not included: a copy you are entitled to use, saved as
`CSW24.txt` or `NWL2023.txt` next to the program, is picked up, and Tilefish's own leave values for
it are inside.

**The first start.** The programs carry no paid signature, so Windows and macOS warn about them.
On Windows choose "More info", then "Run anyway"; Smart App Control, on some Windows 11 machines,
may block the program with no way round it. On a Mac, "Open Anyway" is in System Settings, Privacy & Security.
If you cannot or would rather not, the browser version needs no download.

**Checking a download.** `SHA256SUMS` holds the checksum of every file. GitHub also signs a
statement that it built each file here, from this repository's source, which the
[GitHub CLI](https://cli.github.com) checks:

```
gh attestation verify FILE.zip --repo TilefishDev/TileFish
```

Without a GitHub account, download the `.sigstore.json` file too and add `--bundle` and its name.
`docs/PLAYERS.md` has both steps for each system. The `.spdx.json` file lists every file
in the downloads with its checksum and licence.

SCRABBLE(R) is a registered trademark of Hasbro, Inc. in the USA and Canada and
of J.W. Spear & Sons Ltd, a subsidiary of Mattel, Inc., elsewhere. Tilefish is an
independent project, not affiliated with, sponsored or endorsed by Hasbro, Mattel,
HarperCollins, NASPA, WESPA, the ABSP, Oxford University Press or Woogles.
