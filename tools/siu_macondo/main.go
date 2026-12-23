// SPDX-License-Identifier: GPL-3.0-or-later

// siu_macondo: Macondo loads Tilefish and plays whole games with it.
//
// Built inside a Macondo checkout (tools/siu_macondo/run.sh).  The engine is started, asked and read
// by Macondo's own SIU client (package siuengine) with the options its shell uses, the positions are
// written by Macondo's game, history and all, and every move is checked and played by Macondo.
//
//	siu_macondo ENGINE LEXICON GAMES MILLISECONDS
package main

import (
	"fmt"
	"os"
	"strconv"
	"strings"
	"time"

	"github.com/domino14/macondo/board"
	"github.com/domino14/macondo/config"
	"github.com/domino14/macondo/game"
	pb "github.com/domino14/macondo/gen/api/proto/macondo"
	"github.com/domino14/macondo/move"
	"github.com/domino14/macondo/siuengine"
)

func must(err error) {
	if err != nil {
		fmt.Println("FAILED:", err)
		os.Exit(1)
	}
}

func main() {
	lexicon := os.Args[2]
	games, err := strconv.Atoi(os.Args[3])
	must(err)
	ms, err := strconv.Atoi(os.Args[4])
	must(err)
	cfg := config.DefaultConfig()
	e, err := siuengine.Start(os.Args[1], siuengine.Options{
		DataPath: cfg.GetString(config.ConfigDataPath), Threads: 2, HashMB: 1024,
		Other: [][2]string{{"FullRacks", "true"}},
	})
	must(err)
	fmt.Println("engine:", e.Name, "|", e.Protocol, "|", strings.Join(e.Capabilities, " "))
	rules, err := game.NewBasicGameRules(cfg, lexicon, board.CrosswordGameLayout, "english", game.VarClassic)
	must(err)
	players := []*pb.PlayerInfo{{Nickname: "one", RealName: "one"}, {Nickname: "two", RealName: "two"}}
	turns, illegal, errors, points, late := 0, 0, 0, 0, 0
	kinds, modes := map[string]int{}, map[string]int{}
	limit := time.Duration(ms) * time.Millisecond
	var longest time.Duration
	for n := 0; n < games; n++ {
		g, err := game.NewGame(rules, players)
		must(err)
		g.StartGame()
		for g.Playing() == pb.PlayState_PLAYING {
			turns++
			cgp := g.ToCGP(true)
			start := time.Now()
			best, lines, err := e.Search(cgp, fmt.Sprintf("auto movetime %d", ms), limit)
			took := time.Since(start)
			longest = max(longest, took)
			if took > limit+100*time.Millisecond {
				late++
				fmt.Println("LATE:", took.Round(time.Millisecond), best, "|", cgp)
			}
			var m *move.Move
			if err != nil {
				errors++
				fmt.Println("ERROR:", err, "|", cgp)
			} else if m, err = siuengine.MoveFromSIU(g, best); err == nil {
				_, err = g.ValidateMove(m)
			}
			if err != nil {
				illegal++
				fmt.Println("ILLEGAL:", best, err, "|", cgp)
				break
			}
			for _, l := range lines {
				if mode, ok := strings.CutPrefix(l, "info string mode "); ok {
					modes[mode]++
				}
			}
			switch {
			case m.Action() == move.MoveTypePlay && strings.ContainsAny(best[strings.Index(best, "."):], "abcdefghijklmnopqrstuvwxyz"):
				kinds["with a blank"]++
			case m.Action() == move.MoveTypePlay:
				kinds["play"]++
			case m.Action() == move.MoveTypeExchange:
				kinds["exchange"]++
			default:
				kinds["pass"]++
			}
			// Macondo's list of moves, as its shell and its app ask for it.
			if turns%5 == 0 {
				if _, err := e.ListMoves(g, m); err != nil {
					errors++
					fmt.Println("LIST:", err, "|", cgp)
				}
			}
			must(g.PlayMove(m, true, 0))
		}
		points += g.PointsFor(0) + g.PointsFor(1)
	}
	must(e.Close())
	fmt.Printf("%d games, %d turns, %d illegal moves, %d errors, %d late, longest %v; %v; %v; %.1f points a game each\n",
		games, turns, illegal, errors, late, longest.Round(time.Millisecond), kinds, modes, float64(points)/float64(2*games))
	if illegal+errors > 0 {
		os.Exit(1)
	}
}
