// SPDX-License-Identifier: GPL-3.0-or-later
// Two settings of Wolges against each other inside one process, to find its strongest at a
// given time before it meets Tilefish.  Pairs share the deal with the players swapped.
//   wolges_bot lab DATA_DIR LEXICON PAIRS MS UNTIL_BAG SEED "SETTINGS A" "SETTINGS B"
// With UNTIL_BAG above 0 the static picker plays both sides until the bag holds that many
// tiles or fewer, so that only the end of the game is compared.
use super::*;
use std::collections::BTreeMap;
use std::sync::Mutex;
use std::sync::atomic::{AtomicU64, Ordering};

#[derive(Default)]
struct Told {
    times: Vec<f64>,
    worst: Vec<(f64, String)>, // the slowest decisions, each with its info
    // by phase and key of the info: how many decisions said it, and their sum
    sums: BTreeMap<(&'static str, String), (u64, f64)>,
}

impl Told {
    fn hear(&mut self, ms: f64, bag: usize, info: &Info) {
        self.times.push(ms);
        if self.worst.len() < 3 || self.worst.last().is_some_and(|(slow, _)| ms > *slow) {
            self.slow(ms, format!("bag {bag} {}", Value::Object(info.clone())));
        }
        let phase = match bag {
            0 => "0 empty",
            1..=3 => "1 bag 1-3",
            4..=7 => "2 bag 4-7",
            8..=10 => "3 bag 8-10",
            11..=15 => "4 bag 11-15",
            16..=22 => "5 bag 16-22",
            23..=50 => "6 bag 23-50",
            _ => "7 bag 51+",
        };
        let mut add = |key: String, value: f64| {
            let sum = self.sums.entry((phase, key)).or_default();
            sum.0 += 1;
            sum.1 += value;
        };
        add("ms".into(), ms);
        for (key, value) in info {
            match value {
                Value::Number(n) if key != "bag" && key != "ms" => {
                    add(key.clone(), n.as_f64().unwrap_or(0.0))
                }
                Value::String(text) if key == "by" => add(format!("by {text}"), 1.0),
                Value::String(text) if key == "fallback" => add(format!("fallback {text}"), 1.0),
                _ => {}
            }
        }
    }

    fn slow(&mut self, ms: f64, what: String) {
        self.worst.push((ms, what));
        self.worst.sort_by(|a, b| b.0.total_cmp(&a.0));
        self.worst.truncate(3);
    }

    fn merge(&mut self, other: Told) {
        self.times.extend(other.times);
        for (ms, what) in other.worst {
            self.slow(ms, what);
        }
        for (key, (n, sum)) in other.sums {
            let mine = self.sums.entry(key).or_default();
            mine.0 += n;
            mine.1 += sum;
        }
    }

    fn print(&mut self, name: &str) {
        self.times.sort_by(f64::total_cmp);
        let at = |share: f64| {
            let last = self.times.len().saturating_sub(1);
            self.times
                .get((last as f64 * share) as usize)
                .copied()
                .unwrap_or(0.0)
        };
        println!(
            "{name}: {} decisions, ms median {:.1}, 95% {:.1}, 99% {:.1}, worst {:.1}",
            self.times.len(),
            at(0.5),
            at(0.95),
            at(0.99),
            at(1.0)
        );
        let mut phase = "";
        for ((of, key), (n, sum)) in &self.sums {
            if *of != phase {
                phase = of;
                print!("\n  [{phase}]");
            }
            print!(" {key} {:.1} (n {n})", sum / *n as f64);
        }
        println!();
        for (ms, what) in &self.worst {
            println!("  slow: {ms:.1} ms, {what}");
        }
        println!();
    }
}

pub fn run(args: &[String]) -> error::Returns<()> {
    let [data, lexicon, pairs, ms, until, seed, a, b, ..] = args else {
        return Err("lab DATA_DIR LEXICON PAIRS MS UNTIL_BAG SEED \"A\" \"B\"".into());
    };
    let shared = load(data, lexicon)?;
    let (pairs, ms) = (pairs.parse::<u64>()?, ms.parse::<f64>()?);
    let (until, seed) = (until.parse::<usize>()?, seed.parse::<u64>()?);
    let words = |text: &str| -> Vec<String> { text.split_whitespace().map(String::from).collect() };
    let settings = [Settings::parse(&words(a))?, Settings::parse(&words(b))?];
    let workers = std::thread::available_parallelism()?.get();
    let next = AtomicU64::new(0);
    // each pair's share of wins and mean spread for A
    let results = Mutex::new(Vec::<(f64, f64)>::new());
    let told = Mutex::new([Told::default(), Told::default()]);
    let t0 = Instant::now();
    std::thread::scope(|scope| -> error::Returns<()> {
        let mut threads = Vec::new();
        for _ in 0..workers {
            threads.push(scope.spawn(|| -> error::Returns<()> {
                let config = shared.config;
                let mut bots = settings
                    .each_ref()
                    .map(|settings| Bot::new(shared, settings.clone(), 1));
                let mut hasty = Bot::new(shared, Settings::parse(&["static".to_string()])?, 1);
                let mut mine = [Told::default(), Told::default()];
                loop {
                    let pair = next.fetch_add(1, Ordering::Relaxed);
                    if pair >= pairs {
                        break;
                    }
                    let mut rng = Rng::seed_from_u64(seed.wrapping_mul(1_000_003) + pair);
                    let mut start = game_state::GameState::new(config);
                    start.reset_and_draw_tiles_double_ended(config, &mut rng);
                    let mut finals = [0i32; 2];
                    let mut over = false;
                    while until > 0 && start.bag.len() > until && !over {
                        let pos = view(config, &start, &mut rng)?;
                        let play = hasty.pick(&pos, false, &mut Info::new())?;
                        start.play(config, &mut rng, &play)?;
                        over = !matches!(
                            start.check_game_ended(config, &mut finals)?,
                            game_state::CheckGameEnded::NotEnded
                        );
                        start.next_turn()?;
                    }
                    if over {
                        continue;
                    }
                    let (mut won, mut spread) = (0.0, 0.0);
                    for swapped in [false, true] {
                        let mut state = start.clone();
                        let mut rng = rng.clone();
                        let mut last: Option<(Vec<u8>, movegen::Play)> = None;
                        let mut put_back = [Vec::new(), Vec::new()];
                        bots.iter_mut().for_each(Bot::new_game);
                        loop {
                            let who = usize::from(state.turn) ^ usize::from(swapped);
                            let pos = view(config, &state, &mut rng)?;
                            let seen = last.as_ref().map(|(board, play)| Last {
                                board_before: board.clone(),
                                play: play.clone(),
                                put_back: std::mem::take(&mut put_back[who]),
                            });
                            let mut info = Info::new();
                            let began = Instant::now();
                            let play = bots[who].decide(
                                &pos,
                                seen.as_ref(),
                                began + time_for(ms),
                                &mut info,
                            )?;
                            let took = began.elapsed().as_secs_f64() * 1e3;
                            mine[who].hear(took, pos.bag(), &info);
                            put_back[who].clear();
                            if let movegen::Play::Exchange { tiles } = &play {
                                put_back[who].extend_from_slice(tiles);
                            }
                            let board = state.board_tiles.to_vec();
                            state.play(config, &mut rng, &play)?;
                            last = Some((board, play));
                            if !matches!(
                                state.check_game_ended(config, &mut finals)?,
                                game_state::CheckGameEnded::NotEnded
                            ) {
                                break;
                            }
                            state.next_turn()?;
                        }
                        let a = usize::from(swapped);
                        let lead = f64::from(finals[a] - finals[1 - a]) / f64::from(equity::SCALE);
                        won += (lead.partial_cmp(&0.0).map_or(0, |o| o as i32) + 1) as f64 / 2.0;
                        spread += lead;
                    }
                    results.lock().unwrap().push((won / 2.0, spread / 2.0));
                }
                let [a, b] = mine;
                let mut told = told.lock().unwrap();
                told[0].merge(a);
                told[1].merge(b);
                Ok(())
            }));
        }
        for thread in threads {
            thread.join().map_err(|_| "a lab thread panicked")??;
        }
        Ok(())
    })?;
    let results = results.into_inner().unwrap();
    let n = results.len() as f64;
    let mean = |of: fn(&(f64, f64)) -> f64| {
        let m = results.iter().map(of).sum::<f64>() / n;
        let var = results.iter().map(|r| (of(r) - m).powi(2)).sum::<f64>() / (n - 1.0).max(1.0);
        (m, 1.96 * (var / n).sqrt())
    };
    let ((wins, wins_error), (spread, spread_error)) = (mean(|r| r.0), mean(|r| r.1));
    println!(
        "LAB {ms} ms, bag from {until}: A [{a}] against B [{b}]: {} pairs, A scores {:.2}% +/- {:.2}, spread {:+.2} +/- {:.2} ({:.0} s)",
        results.len(),
        100.0 * wins,
        100.0 * wins_error,
        spread,
        spread_error,
        t0.elapsed().as_secs_f64()
    );
    let mut told = told.into_inner().unwrap();
    told[0].print("A");
    told[1].print("B");
    Ok(())
}

// The position as the player on turn sees it.
fn view(
    config: &game_config::GameConfig,
    state: &game_state::GameState,
    rng: &mut Rng,
) -> error::Returns<Position> {
    let me = usize::from(state.turn);
    let mut rack = state.players[me].rack.clone();
    rack.sort_unstable();
    let points = |player: usize| state.players[player].score.descaled().raw();
    Position::new(
        config,
        &state.board_tiles,
        &rack,
        [points(me), points(1 - me)],
        state.zero_turns,
        rng,
    )
}
