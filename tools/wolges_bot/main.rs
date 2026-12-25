// SPDX-License-Identifier: GPL-3.0-or-later
// (Built against Wolges, which is MIT-licensed, copyright Andy Kurnia.  Tilefish itself
// contains no Wolges code.)
//
// wolges_bot: Wolges' move pickers behind the line protocol of Tilefish's tools/referee.py,
// so the two can play each other under a neutral referee.  tools/build_wolges_bot.sh copies
// this folder into a Wolges checkout as one more binary of its crate and builds it there
// with Wolges' own lock file and flags.
//
// Protocol (one command per line on stdin, answers on stdout):
//   history <GCG>          optional, before "position": the game so far as the mover knows it
//                          (GCG lines joined by " | "), from which an "infer=1" setting infers
//                          what the opponent kept, as Wolges' own simulating bots do
//   position cgp <CGP>     set the position (rack of the player to move first)
//   go movetime <ms>       answer "bestmove <move>"  (8D WORD, D8 WORD, exch ABC, pass),
//                          after an "info <JSON>" line: what picked the move and how far it got
//   isready                answer "readyok"
//   quit
//
// Arguments: DATA_DIR LEXICON THREADS MODE [key=value ...]
use std::io::{BufRead, Write};
use std::sync::Arc;
use std::time::{Duration, Instant};

use rand::SeedableRng;
use serde_json::{Map, Value};
use wolges::{
    alphabet, display, endgame, equity, error, game_config, game_state, infer, klv, kwg,
    move_filter, move_picker, movegen, notation, simmer,
};

type Node = kwg::Node24;
type Sim = move_picker::Simmer<'static, Node, Node>;
type Solver = endgame::EndgameSolver<'static, Node, Node>;
type Rng = simmer::DefaultRng;
type Info = Map<String, Value>;

// The word list, the leave values and the rules, read once and shared.
pub struct Shared {
    config: &'static Arc<game_config::GameConfig>,
    vocab: &'static movegen::Vocab<Node>,
    klv: &'static Arc<klv::Klv<Node>>,
}

#[derive(Clone, PartialEq, Debug)]
enum Mode {
    Static,  // the best move by equity
    Deft,    // Wolges' static picker with an eye on bingo lanes and the bag
    Timed,   // its simulating picker as its own bots give it a time (--time-ms)
    Planned, // the same simulation, its rounds planned from the rollouts the time allows
}

#[derive(Clone, Debug)]
pub struct Settings {
    mode: Mode,
    field: usize,                 // the best moves by equity that are rolled out
    plies: usize,                 // moves played out after each candidate
    iters: u64,                   // the round budget the simulation is made with
    bag: usize,                   // the bag search picks when the bag holds at most this many
    model: Model,                 // what that search takes each player to know
    estimates: bool,              // it deepens pass by pass
    endgame_plies: u8,            // a rollout's endgame searched this deep (0: played out)
    emptying: Option<(usize, u8)>, // (moves, plies) of the search of moves emptying the bag
    exact: bool,                  // a candidate emptying the bag valued over every deal
    preempty: bool,
    infer: bool,
    by_bag: bool, // the inference's fuzz as fitted by the bag
    end: String,  // with the bag empty: solve, deft or hasty
    reserve: usize, // MiB of the solver's table from the start (0: it grows)
}

// What the bag search takes each player to know after the first move (endgame::PegModel).
#[derive(Clone, PartialEq, Debug)]
enum Model {
    InfoSets,
    Determinized,
    RandomDraws,
}

impl Model {
    fn of(&self) -> endgame::PegModel {
        match self {
            Model::InfoSets => endgame::PegModel::InfoSets,
            Model::Determinized => endgame::PegModel::Determinized,
            Model::RandomDraws => endgame::PegModel::RandomDraws,
        }
    }
}

impl Settings {
    pub fn parse(words: &[String]) -> error::Returns<Self> {
        let mode = match words.first().map(String::as_str) {
            None | Some("plan") => Mode::Planned,
            Some("timed") => Mode::Timed,
            Some("deft") => Mode::Deft,
            Some("static") => Mode::Static,
            Some(other) => return Err(format!("unknown mode {other}").into()),
        };
        let mut s = Self {
            mode,
            field: move_picker::SIMMER_FIELD,
            plies: move_picker::DEFAULT_NUM_SIM_PLIES,
            iters: move_picker::DEFAULT_NUM_SIM_ITERS,
            bag: 0,
            model: Model::InfoSets,
            estimates: true,
            endgame_plies: 0,
            emptying: None,
            exact: false,
            preempty: false,
            infer: false,
            by_bag: false,
            end: "solve".into(),
            reserve: 0,
        };
        let yes = |value: &str| match value {
            "1" => Ok(true),
            "0" => Ok(false),
            _ => Err(format!("1 or 0 is wanted, not {value}")),
        };
        for word in words.iter().skip(1) {
            let (key, value) = word.split_once('=').ok_or("settings are key=value")?;
            match key {
                "field" => s.field = value.parse()?,
                "plies" => s.plies = value.parse()?,
                "iters" => s.iters = value.parse()?,
                "bag" => s.bag = value.parse()?,
                "model" => {
                    s.model = match value {
                        "info" => Model::InfoSets,
                        "det" => Model::Determinized,
                        "draws" => Model::RandomDraws,
                        _ => return Err("model is info, det or draws".into()),
                    }
                }
                "estimates" => s.estimates = yes(value)?,
                "egplies" => s.endgame_plies = value.parse()?,
                "emptying" => {
                    let (moves, plies) = value.split_once(',').ok_or("emptying=MOVES,PLIES")?;
                    s.emptying = Some((moves.parse()?, plies.parse()?));
                }
                "exact" => s.exact = yes(value)?,
                "preempty" => s.preempty = yes(value)?,
                "infer" => s.infer = yes(value)?,
                "bybag" => s.by_bag = yes(value)?,
                "end" if ["solve", "deft", "static"].contains(&value) => s.end = value.into(),
                "reserve" => s.reserve = value.parse()?,
                _ => return Err(format!("unknown setting {key}").into()),
            }
        }
        Ok(s)
    }
}

// A position as its mover sees it: the mover is player 0, and the opponent holds a rack
// drawn from the unseen tiles, which Wolges' rollouts draw again each time (with the bag
// empty it is their real rack).
pub struct Position {
    state: game_state::GameState,
    unseen: Vec<u8>, // a count for each tile
}

impl Position {
    pub fn new(
        config: &game_config::GameConfig,
        board: &[u8],
        rack: &[u8],
        scores: [i32; 2],
        zeros: u16,
        rng: &mut Rng,
    ) -> error::Returns<Self> {
        let mut unseen = config.tiles_off_board(board)?;
        config.take_rack(&mut unseen, rack)?;
        let mut state = game_state::GameState::new(config);
        state.board_tiles.copy_from_slice(board);
        state.players[0].rack.extend_from_slice(rack);
        for (player, score) in state.players.iter_mut().zip(scores) {
            player.score = equity::Points::new(score).scaled();
        }
        state.zero_turns = zeros;
        state.bag.set_from_iter(
            (0u8..)
                .zip(unseen.iter())
                .flat_map(|(tile, &count)| std::iter::repeat_n(tile, count as usize)),
        );
        state.bag.shuffle(rng);
        state
            .bag
            .replenish(&mut state.players[1].rack, config.rack_size() as usize, 1);
        Ok(Self { state, unseen })
    }

    fn read(config: &game_config::GameConfig, cgp: &str, rng: &mut Rng) -> error::Returns<Self> {
        let words = cgp.split_whitespace().collect::<Vec<_>>();
        let [board, racks, scores, zeros, ..] = words[..] else {
            return Err("a CGP is a board, racks, scores and scoreless turns".into());
        };
        let mut fen = display::BoardFenParser::new(config.alphabet(), config.board_layout());
        let board = fen.parse(board)?.to_vec();
        let mut rack = Vec::new();
        alphabet::AlphabetReader::new_for_racks(config.alphabet())
            .set_word(racks.split('/').next().unwrap_or(""), &mut rack)?;
        rack.sort_unstable();
        let (mine, theirs) = scores.split_once('/').ok_or("scores are A/B")?;
        let scores = [mine.parse()?, theirs.parse()?];
        Self::new(config, &board, &rack, scores, zeros.parse()?, rng)
    }

    pub fn bag(&self) -> usize {
        self.state.bag.len()
    }
}

// The opponent's last move, for an inference of what they kept.
pub struct Last {
    pub board_before: Vec<u8>,
    pub play: movegen::Play,
    pub put_back: Vec<u8>, // the tiles the mover exchanged at its own last turn
}

// That move from the referee's history, and how many moves the game has had; none before the
// opponent's first.
fn last_move(
    config: &game_config::GameConfig,
    history: &str,
) -> error::Returns<(Option<Last>, usize)> {
    let dim = config.board_layout().dim();
    let on_plays = alphabet::AlphabetReader::new_for_plays(config.alphabet());
    let on_racks = alphabet::AlphabetReader::new_for_racks(config.alphabet());
    let mut board = vec![0u8; dim.rows as usize * dim.cols as usize];
    let (mut last, mut put_back, mut moves) = (None, Vec::new(), 0);
    for line in history.split(" | ") {
        let Some(line) = line.strip_prefix('>') else {
            continue;
        };
        let words = line.split_whitespace().collect::<Vec<_>>();
        let (what, word) = match words[..] {
            [_, _, what, _, _] => (what, None),
            [_, _, what, word, _, _] => (what, Some(word)),
            _ => return Err(format!("not a move: {line}").into()),
        };
        let before = board.clone();
        let mut tiles = Vec::new();
        let play = if let Some(word) = word {
            let at = notation::parse_coord(what, dim).ok_or("bad coordinate")?;
            notation::read_place_word(&on_plays, &board, dim, &at, word, &mut tiles)?;
            let strider = dim.lane(at.down, at.lane);
            for (i, &tile) in (at.idx..).zip(tiles.iter()) {
                if tile != 0 {
                    board[strider.at(i)?] = tile;
                }
            }
            movegen::Play::Place {
                down: at.down,
                lane: at.lane,
                idx: at.idx,
                word: tiles[..].into(),
                score: equity::Equity::ZERO, // the inference counts it again itself
            }
        } else {
            on_racks.set_word(what.trim_start_matches('-'), &mut tiles)?;
            movegen::Play::Exchange {
                tiles: tiles[..].into(),
            }
        };
        moves += 1;
        // the players take turns, so what the last move but one put back is the mover's
        put_back = match last.replace((before, play)) {
            Some((_, movegen::Play::Exchange { tiles })) => tiles.to_vec(),
            _ => Vec::new(),
        };
    }
    let last = last.map(|(board_before, play)| Last {
        board_before,
        play,
        put_back,
    });
    Ok((last, moves))
}

pub struct Bot {
    shared: &'static Shared,
    settings: Settings,
    threads: usize,
    moves: movegen::KurniaMoveGenerator,
    solver: Option<Solver>,
    infer: Option<(infer::InferTables, movegen::KurniaMoveGenerator)>,
    carried: infer::Carried,
    seed: u64,
}

fn number(value: f64) -> Value {
    Value::from((value * 1000.0).round() / 1000.0)
}

impl Bot {
    pub fn new(shared: &'static Shared, settings: Settings, threads: usize) -> Self {
        Self {
            shared,
            settings,
            threads,
            moves: movegen::KurniaMoveGenerator::new(shared.config),
            solver: None,
            infer: None,
            carried: Default::default(),
            seed: 1,
        }
    }

    pub fn new_game(&mut self) {
        self.carried.clear();
    }

    // What picks the move: with the bag empty the endgame solver, near the end of the bag the
    // bag search if asked for, else the mode's picker.
    pub fn decide(
        &mut self,
        pos: &Position,
        last: Option<&Last>,
        deadline: Instant,
        info: &mut Info,
    ) -> error::Returns<movegen::Play> {
        self.seed = self.seed.wrapping_add(1);
        let bag = pos.bag();
        info.insert("bag".into(), bag.into());
        if bag == 0 {
            match self.settings.end.as_str() {
                "solve" => {
                    if let Some(play) = self.solve(pos, deadline, info)? {
                        return Ok(play);
                    }
                }
                "deft" => return self.pick(pos, true, info),
                _ => return self.pick(pos, false, info),
            }
        }
        if (1..=self.settings.bag).contains(&bag)
            && let Some(play) = self.search_bag(pos, deadline, info)?
        {
            return Ok(play);
        }
        match self.settings.mode {
            Mode::Static => self.pick(pos, false, info),
            Mode::Deft => self.pick(pos, true, info),
            Mode::Timed | Mode::Planned => {
                let kept = match last {
                    Some(last) if self.settings.infer && bag > 0 => {
                        let t = Instant::now();
                        let kept = self.infer(pos, last)?;
                        info.insert("infer_ms".into(), number(t.elapsed().as_secs_f64() * 1e3));
                        vec![kept]
                    }
                    _ => Vec::new(),
                };
                if self.settings.mode == Mode::Timed {
                    self.simulate_timed(pos, &kept, deadline, info)
                } else {
                    self.simulate_planned(pos, &kept, deadline, info)
                }
            }
        }
    }

    // Its static pickers: hasty (the best equity) or deft.
    pub fn pick(
        &mut self,
        pos: &Position,
        deft: bool,
        info: &mut Info,
    ) -> error::Returns<movegen::Play> {
        info.insert("by".into(), if deft { "deft" } else { "static" }.into());
        let mut picker = if deft {
            let deft = move_picker::Deft::new(move_picker::DEFAULT_DEFT_WINDOW, None);
            move_picker::MovePicker::<Node, Node>::Deft(deft)
        } else {
            move_picker::MovePicker::<Node, Node>::Hasty
        };
        let s = self.shared;
        let snapshot =
            &movegen::BoardSnapshot::new(&pos.state.board_tiles, s.config, s.vocab, s.klv);
        picker.pick_a_move(
            &mut move_filter::GenMoves::Unfiltered,
            &mut self.moves,
            snapshot,
            &pos.state,
            &pos.state.players[0].rack,
        )?;
        Ok(self.moves.plays[0].play.clone())
    }

    fn sim(&self, turn_time: Option<Duration>) -> Sim {
        let (s, set) = (self.shared, &self.settings);
        Sim::with_rng(
            s.config,
            s.vocab,
            s.klv,
            move_picker::SimmerParams {
                num_sim_iters: set.iters,
                num_sim_plies: set.plies,
                sim_threads: self.threads,
                win_pct_table: None,
                quiet: true,
                memory: None,
                positional: None,
                dynamic_root: None,
                turn_time,
                endgame_search: std::num::NonZeroU8::new(set.endgame_plies).map(|plies| {
                    simmer::EndgameSearch {
                        plies,
                        most_in_bag: None,
                    }
                }),
                emptying_search: set.emptying.and_then(|(moves, plies)| {
                    Some(simmer::EmptyingSearch {
                        moves: std::num::NonZeroUsize::new(moves)?,
                        plies: std::num::NonZeroU8::new(plies)?,
                    })
                }),
                exact_emptying: set.exact,
            },
            Rng::seed_from_u64(self.seed),
        )
    }

    // Its simulating picker as its own programs run it under a time (BotArgs' --time-ms).
    fn simulate_timed(
        &mut self,
        pos: &Position,
        kept: &[simmer::KeptLeaves],
        deadline: Instant,
        info: &mut Info,
    ) -> error::Returns<movegen::Play> {
        info.insert("by".into(), "timed".into());
        let s = self.shared;
        let sim = self.sim(Some(deadline.saturating_duration_since(Instant::now())));
        let mut picker = move_picker::MovePicker::Simmer(Box::new(sim));
        let snapshot =
            &movegen::BoardSnapshot::new(&pos.state.board_tiles, s.config, s.vocab, s.klv);
        let (mut rounds, mut left_in) = (0, 0);
        let mode = if self.settings.preempty {
            move_picker::PreemptyMode::WithSimmerRoot
        } else {
            move_picker::PreemptyMode::Off
        };
        picker.pick_a_move_with_preempty(
            &mut move_filter::GenMoves::Unfiltered,
            &mut self.moves,
            snapshot,
            &pos.state,
            &pos.state.players[0].rack,
            (
                move_picker::Opponents::Given(&[], kept, &mut |done, left| {
                    (rounds, left_in) = (done, left);
                    Ok(())
                }),
                &mode,
            ),
        )?;
        info.insert("rounds".into(), rounds.into());
        info.insert("left_in".into(), left_in.into());
        Ok(self.moves.plays[0].play.clone())
    }

    // The same simulation, a round (one rollout of each candidate still in) at a time until
    // the time is up, its budget planned again from the rollouts the time left allows
    // (Simmer::plan_rollouts, which Wolges has for a decision bounded by time).
    fn simulate_planned(
        &mut self,
        pos: &Position,
        kept: &[simmer::KeptLeaves],
        deadline: Instant,
        info: &mut Info,
    ) -> error::Returns<movegen::Play> {
        info.insert("by".into(), "sim".into());
        let s = self.shared;
        let t = Instant::now();
        let snapshot =
            &movegen::BoardSnapshot::new(&pos.state.board_tiles, s.config, s.vocab, s.klv);
        move_picker::gen_simmer_candidates(
            &mut move_filter::GenMoves::Unfiltered,
            &mut self.moves,
            snapshot,
            &pos.state.players[0].rack,
            0,
            self.settings.field,
        )?;
        let mut sim = self.sim(None);
        sim.begin_decision_of(&self.moves, &pos.state, 0, &[], kept)?;
        let began = Instant::now();
        info.insert("setup_ms".into(), number((began - t).as_secs_f64() * 1e3));
        let (mut rounds, mut rollouts) = (0u64, 0usize);
        loop {
            let in_play = sim.active_stream_ids().count();
            let left = deadline.saturating_duration_since(Instant::now());
            if in_play < 2 || left.is_zero() {
                break;
            }
            let step = if self.threads > 1 {
                sim.iters_to_next_look()
            } else {
                1
            };
            if rounds > 0 {
                let rate = rollouts as f64 / began.elapsed().as_secs_f64();
                let can = rate * left.as_secs_f64();
                if (in_play as u64 * step) as f64 > can {
                    break; // another round would end too late
                }
                sim.plan_rollouts(can)?;
            }
            sim.resume(&self.moves, step)?;
            rounds += step;
            rollouts += in_play * step as usize;
        }
        info.insert("candidates".into(), self.moves.plays.len().into());
        info.insert("rounds".into(), rounds.into());
        info.insert("rollouts".into(), rollouts.into());
        info.insert(
            "left_in".into(),
            sim.active_stream_ids().count().into(),
        );
        let rate = rollouts as f64 / began.elapsed().as_secs_f64();
        info.insert("rollouts_s".into(), number(rate));
        Ok(self.moves.plays[sim.best_so_far()].play.clone())
    }

    fn solver(&mut self) -> error::Returns<&mut Solver> {
        let reserve = self.settings.reserve << 20;
        if let Some(solver) = &mut self.solver {
            solver.renew_for_another_solve((reserve > 0).then_some(reserve));
        } else {
            let mut solver = Solver::new(self.shared.config, self.shared.vocab)?;
            if reserve > 0 {
                solver.reserve_table(reserve);
            }
            self.solver = Some(solver);
        }
        Ok(self.solver.as_mut().unwrap())
    }

    // Its endgame solver until the time is up: the first move of the deepest line found.
    fn solve(
        &mut self,
        pos: &Position,
        deadline: Instant,
        info: &mut Info,
    ) -> error::Returns<Option<movegen::Play>> {
        info.insert("by".into(), "endgame".into());
        let t = Instant::now();
        let threads = self.threads;
        let solver = self.solver()?;
        solver.init_players_after_scoreless_turns(
            &pos.state.board_tiles,
            pos.state.players.iter().map(|player| &player.rack[..]),
            pos.state.pass_turns,
            pos.state.zero_turns,
        );
        info.insert("setup_ms".into(), number(t.elapsed().as_secs_f64() * 1e3));
        let limits = limits_until(deadline);
        let solved = if threads > 1 {
            solver.solve_within_on_threads(0, &limits, threads, &mut None)
        } else {
            solver.solve_within(0, &limits, &mut None)
        }?;
        info.insert("depth".into(), solved.depth.into());
        info.insert("exact".into(), i32::from(solved.exact).into());
        info.insert("nodes".into(), solver.searched().into());
        let mut line = Vec::new();
        solver.collect_pv(0, &mut line, &mut None)?;
        if line.is_empty() && !solved.exact {
            return Ok(None);
        }
        Ok(Some(line.into_iter().next().map_or_else(pass, |(_, play)| play)))
    }

    // Its bag search (the pre-endgame): every split of the unseen tiles into the opponent's
    // rack and the bag, each first move by the share of deals it wins, pass by pass until the
    // time is up.
    fn search_bag(
        &mut self,
        pos: &Position,
        deadline: Instant,
        info: &mut Info,
    ) -> error::Returns<Option<movegen::Play>> {
        info.insert("by".into(), "bag search".into());
        let position = endgame::PegBagPosition {
            mover: 0,
            board: pos.state.board_tiles.to_vec(),
            mover_rack: pos.state.players[0].rack.clone(),
            unseen_tally: pos.unseen.clone(),
            bag_size: pos.bag(),
            score_diff: pos.state.players[0].score - pos.state.players[1].score,
            scoreless: [pos.state.pass_turns, pos.state.zero_turns],
            exchanges: [0, 0],
            model: self.settings.model.of(),
            opponent_known: Vec::new(),
        };
        let choices = endgame::PegBagChoices {
            part: (0, 1),
            estimates: self.settings.estimates,
            cuts: true,
            mover_unknown: 0,
            roots: endgame::PegBagRoots::Every,
        };
        let threads = self.threads;
        let solver = self.solver()?;
        let found = solver.solve_peg(position, choices, &limits_until(deadline), threads, &[])?;
        let Ok(found) = found else {
            return Ok(None);
        };
        info.insert("depth".into(), found.depth.into());
        info.insert("exact".into(), i32::from(found.exact).into());
        info.insert("valued".into(), found.moves.len().into());
        info.insert("win".into(), number(found.win_pct));
        Ok(found.best_move)
    }

    // The leaves the opponent may have kept, inferred from their last move as Wolges' own
    // simulating bot infers them, each inference going on from the one before.
    fn infer(&mut self, pos: &Position, last: &Last) -> error::Returns<simmer::KeptLeaves> {
        let s = self.shared;
        if self.infer.is_none() {
            self.infer = Some((
                infer::InferTables::new(s.config, s.klv)?,
                movegen::KurniaMoveGenerator::new(s.config),
            ));
        }
        let (tables, moves) = self.infer.as_mut().unwrap();
        let (fuzz, mix) = if self.settings.by_bag {
            let bag = infer::bag_size(&last.board_before, s.config).max(0) as usize;
            let exchanged =
                matches!(&last.play, movegen::Play::Exchange { tiles } if !tiles.is_empty());
            infer::fitted_fuzz(bag, 86, exchanged)
        } else {
            (infer::FUZZ, 0.0)
        };
        tables.set_prior_mix(mix);
        let words = s.vocab.with_tables(None);
        let (mut leaves, mut next) = (infer::PackedLeaves::new(), infer::Carried::default());
        infer::kept_leaves_carried_into(
            tables,
            moves,
            &movegen::BoardSnapshot::new(&last.board_before, s.config, &words, s.klv),
            &pos.state.players[0].rack,
            (
                &last.play,
                infer::Held::Kept(&self.carried, &last.put_back),
            ),
            infer::InferOptions {
                fuzz,
                threads: self.threads,
                weigh_passes: false,
            },
            (&mut leaves, Some(&mut next)),
        )?;
        let racks = infer::ExchangeRacks::of(tables, &next).map(Arc::new);
        self.carried = next;
        Ok(simmer::KeptLeaves {
            player: 1,
            leaves: Arc::new(leaves),
            racks,
        })
    }
}

fn pass() -> movegen::Play {
    movegen::Play::Exchange {
        tiles: [][..].into(),
    }
}

fn limits_until(deadline: Instant) -> endgame::Limits {
    endgame::Limits {
        time: Some(deadline.saturating_duration_since(Instant::now())),
        states: None,
        memory: None,
        clock: None,
        stop: None,
    }
}

// A move as the referee reads it.
fn notation(config: &game_config::GameConfig, play: &movegen::Play) -> String {
    let alphabet = config.alphabet();
    match play {
        movegen::Play::Exchange { tiles } if tiles.is_empty() => "pass".into(),
        movegen::Play::Exchange { tiles } => format!("exch {}", alphabet.fmt_rack(tiles)),
        movegen::Play::Place {
            down,
            lane,
            idx,
            word,
            ..
        } => {
            let (row, column) = if *down { (*idx, *lane) } else { (*lane, *idx) };
            let (row, column) = (row + 1, (b'A' + column as u8) as char);
            let mut text = if *down {
                format!("{column}{row} ")
            } else {
                format!("{row}{column} ")
            };
            for &tile in word.iter() {
                text.push_str(alphabet.of_board(tile).unwrap_or("."));
            }
            text
        }
    }
}

// How long a move may take of its time: all but what the pipe and the clock's grain need.
pub fn time_for(ms: f64) -> Duration {
    Duration::from_secs_f64((ms * 0.99 - 2.0).max(1.0) / 1e3)
}

pub fn load(data: &str, lexicon: &str) -> error::Returns<&'static Shared> {
    let config: &'static Arc<_> = Box::leak(Box::new(Arc::new(
        game_config::make_english_game_config(),
    )));
    let words = Arc::new(kwg::kbwg_from_bytes_alloc(
        std::fs::read(format!("{data}/{lexicon}.kwg"))?,
        false,
    )?);
    let words = movegen::graph_for_rules(config, &words)?;
    let leaves = klv::kbwg_from_bytes_alloc(std::fs::read(format!("{data}/{lexicon}.klv2"))?)?;
    config.check_klv(&leaves)?;
    Ok(Box::leak(Box::new(Shared {
        config,
        vocab: Box::leak(Box::new(movegen::Vocab::new(
            config,
            &words,
            movegen::Tables::Anagrams,
        )?)),
        klv: Box::leak(Box::new(Arc::new(leaves))),
    })))
}

fn main() -> error::MainReturns {
    let args = std::env::args().skip(1).collect::<Vec<_>>();
    if args.len() < 3 {
        return Err("usage: wolges_bot DATA_DIR LEXICON THREADS [MODE [key=value ...]]".into());
    }
    let shared = load(&args[0], &args[1])?;
    let threads = args[2].parse::<usize>()?.max(1);
    // Told to the referee, which does not see stderr.
    let settings = Settings::parse(&args[3..]).inspect_err(|e| println!("error: wolges_bot: {e}"))?;
    let mut bot = Bot::new(shared, settings.clone(), threads);
    let mut rng = Rng::seed_from_u64(12345);
    let (mut cgp, mut history, mut moves_before) = (String::new(), String::new(), 0);
    let mut out = std::io::stdout();
    for line in std::io::stdin().lock().lines() {
        let line = line?;
        let line = line.trim();
        if line == "quit" {
            break;
        } else if line == "isready" {
            writeln!(out, "readyok")?;
        } else if let Some(game) = line.strip_prefix("history ") {
            history = game.to_string();
        } else if let Some(position) = line.strip_prefix("position cgp ") {
            cgp = position.to_string();
        } else if line.starts_with("go") {
            let t0 = Instant::now();
            let ms = (line.split_once("movetime"))
                .and_then(|(_, ms)| ms.split_whitespace().next()?.parse::<f64>().ok())
                .unwrap_or(1000.0);
            let mut info = Info::new();
            let (last, moves) = match last_move(shared.config, &std::mem::take(&mut history)) {
                Ok(told) => told,
                Err(e) => {
                    info.insert("history".into(), e.to_string().into());
                    (None, 0)
                }
            };
            if moves != moves_before + 2 {
                bot.new_game(); // nothing carried from the inference before
            }
            moves_before = moves;
            let play = match Position::read(shared.config, &cgp, &mut rng) {
                Err(e) => {
                    eprintln!("wolges_bot: bad cgp: {e}");
                    pass()
                }
                Ok(pos) => {
                    let decided = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                        bot.decide(&pos, last.as_ref(), t0 + time_for(ms), &mut info)
                    }));
                    match decided {
                        Ok(Ok(play)) => play,
                        failed => {
                            // its own best static move, and the reason in the log
                            let why = match failed {
                                Ok(Err(e)) => e.to_string(),
                                _ => "panic".to_string(),
                            };
                            info.insert("fallback".into(), why.into());
                            bot = Bot::new(shared, settings.clone(), threads);
                            bot.pick(&pos, false, &mut info)?
                        }
                    }
                }
            };
            info.insert("ms".into(), number(t0.elapsed().as_secs_f64() * 1e3));
            writeln!(out, "info {}", Value::Object(info))?;
            writeln!(out, "bestmove {}", notation(shared.config, &play))?;
        }
        out.flush()?;
    }
    Ok(())
}
