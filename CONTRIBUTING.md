# Helping Tilefish

**Something wrong, or an idea?** Use **Report a problem** at the foot of [the page](https://tilefishdev.github.io/TileFish/), or type `report` in the
program. Both give you the position and the version, and the way to the [forms](https://github.com/TilefishDev/TileFish/issues/new/choose).
A good report has three things: the position, what Tilefish did, and what would be right. Reports are public, so leave out what should not be.

A single bad play is worth reporting if a stronger one can be named. Tilefish draws tiles at random when it thinks, so two plays that are
nearly level can change places from one search to the next.

**A weakness that could harm people** goes into a [private report](https://github.com/TilefishDev/TileFish/security/advisories/new).

**Code.** Everything is in `tilefish.cpp` and `web/`. Before a pull request:

1. Build with `g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish` and run `./tilefish --threads 2 "selftest quick"`.
2. A repair comes with a test that fails without it.
3. `./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000"` still prints `checksum 349.2837`. If your change makes the search choose differently,
   say so: its strength then has to be shown in games between the old and the new version, with the rule written down first
   ([experiments/README.md](experiments/README.md)). Small gains need many thousand games, so please open an issue before you start.
4. No word list that others own ([LEXICONS.md](LEXICONS.md)).

What you send is published under the project's licence, [GPL-3.0](LICENSE).
