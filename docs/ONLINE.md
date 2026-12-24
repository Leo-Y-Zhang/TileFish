# Playing other people: the protocol (version 1)

The page stays on GitHub Pages. A small server (`online/`, Cloudflare Workers with one Durable
Object per game and one for the lobby) pairs players and referees their games. This file is the
contract between the two.

- The server owns the bag, both racks, the board, the clocks and the scores. The page only shows
  them and asks for moves. **No message ever holds the other player's rack, the order of the bag or
  a seed** while the game is on.
- There is no sign-in and no free text. A random secret key kept in the browser is the account.
  The server gives each player a name from its own word lists ("Quiet Heron 42").
- IP addresses are not stored.

## 1. Connections

Everything runs over two kinds of WebSocket. All messages are JSON objects in text frames, at most
2,048 bytes from the page, with the kind of message in `t`.

| Address | What for |
|---|---|
| `wss://HOST/v1/lobby` | account, offers, pairing, friend links, your games, history |
| `wss://HOST/v1/game/GAME_ID` | one game, open to its two players only |
| `GET https://HOST/v1/status` | `{"ok":true,"v":1}`; use it to tell "server down" from "no connection" |

The server accepts connections only from `https://tilefishdev.github.io` and from
`http://localhost:*` / `http://127.0.0.1:*`; any other origin gets HTTP 403.

**Hello.** The first message on either socket is
`{"t":"hello","v":1,"key":"..."}`. The key goes in this message only, never in an address.
On the lobby `key` may be left out: a visitor can look at the open offers without an account.
Any other first message, or none within 15 seconds, may close the socket.

**Requests and answers.** A request may carry `"id"`, a whole number the page chooses; the answer
to it (`ok`, `error`, or the message named below) carries the same `id`. Messages the server sends
of its own accord have no `id`. Ignore messages with an unknown `t` and unknown fields.

**Keep-alive.** Send the bare text `ping` (not JSON) every 45 seconds; the answer is the bare text
`pong`. No `pong` within 10 seconds means the connection is lost. A page that has not sent one for
150 seconds counts as away: the other player sees it as not `here`, and its live offer is not
given to anyone. After a sleep (`visibilitychange`), send `ping`, and `sync` in a game.

**Lost connection.** Open the socket again after 1, 2, 4, 8, 15, then every 30 seconds, and say
hello: the first answer is always the whole present state, so nothing has to be caught up. The
clock runs on meanwhile.

**Close codes.** 1000 finished, 1012 server restarting (reconnect), 4001 no valid hello,
4003 not your game or unknown key, 4004 no such game, 4008 too many or invalid messages (wait a
minute), 4009 replaced by a newer tab, 4013 server full (show the message, try again later).
Reconnect by itself only after 1006, 1011 and 1012.

## 2. Values used throughout

| Name | Values |
|---|---|
| `clock` | `"10"`, `"15"`, `"25"`: minutes a player for the whole game; `"1d"`, `"3d"`: days a move |
| `lexicon` | `"ENABLE"`, `"OXENDICT"`, `"CEL"`: the lists the site publishes. Collins and NWL are not offered online: the server has no right to hold them |
| `rated` | `true` or `false` |
| seat | `0` or `1`; seat 0 moves first |
| square | `row * 15 + column`, 0 to 224; the centre is 112 |
| tile | one letter: `"C"` is a C, `"c"` a blank played as C; on a rack a blank is `"?"` |
| times | whole milliseconds; dates are milliseconds since 1970 |
| game id | 22 characters `A-Z a-z 0-9 - _` |
| friend code | 16 characters `a-z 2-9` without `i`, `l`, `o` |

**Player** (as others see them): `{"name":"Quiet Heron 42","rating":1512,"provisional":true}`.
`rating` is the one for that game's kind (live or daily). Show a provisional rating as `1512?`.
A player who deleted their data is `{"name":"Deleted player","rating":null,"provisional":false}`.

## 3. Lobby

### From the page

| Message | Meaning and answer |
|---|---|
| `{"t":"hello","v":1,"key"?}` | Answer `welcome`. |
| `{"t":"register"}` | Makes an account: answer `account`. Send it only when the visitor first wants to play, and keep the key at once. |
| `{"t":"seek","clock","rated","lexicon"}` | Quick pairing. If a suitable player waits, both get `start`; otherwise it becomes an open offer that others can see and take: answer `ok` with `"offer":ID`. One live seek at a time (a new one replaces it); up to 5 daily ones. |
| `{"t":"accept","offer":ID}` | Takes an open offer: both get `start`. |
| `{"t":"cancel","offer":ID}` | Withdraws your own offer or friend link: answer `ok`. |
| `{"t":"invite","clock","rated","lexicon"}` | Friend link: answer `invited` with `"code"`. Good for 7 days and one game. Up to 5 at a time. |
| `{"t":"look","code":"..."}` | What a friend link offers, before joining: answer `invitation`. Works without a key. |
| `{"t":"join","code":"..."}` | Takes the friend link: both get `start`. |
| `{"t":"history","before"?:DATE}` | Your finished games, newest first, 20 at a time: answer `history`. |
| `{"t":"record","game":ID}` | One finished game of yours in full: answer `record`. |
| `{"t":"forget"}` | Deletes the key, the name and the ratings, resigns games in progress: answer `forgotten`, then close 1000. Drop the key only after the answer. |

A live offer (`10`, `15`, `25`) lasts while the lobby socket that made it is open; a daily offer
lasts 7 days with or without a connection. You cannot take your own offer or link.

Make the friend link `https://tilefishdev.github.io/TileFish/#play=CODE`: the part after `#` is
never sent to any server log.

### From the server

```json
{"t":"welcome","v":1,"now":1798075200000,
 "you":{"name":"Quiet Heron 42","live":{"rating":1512,"provisional":true,"games":3},
        "daily":{"rating":1500,"provisional":true,"games":0}},
 "offers":[OFFER], "mine":[MINE], "games":[ACTIVE], "online":7}
```
`you` is `null` without a key. An unknown key (deleted, or of another server) gives the error
`unknown_key` and close code 4003: forget the key and say hello without one.

- `{"t":"account","key":"...","you":{...}}`: the key is 43 characters. It is shown this once; the
  server keeps only a hash of it, so a lost key cannot be recovered. Never show, log or send it
  anywhere but in `hello`.
- OFFER: `{"offer":"k3...","by":PLAYER,"clock":"10","rated":true,"lexicon":"ENABLE","since":DATE}`.
- MINE: your own waiting offers and links: OFFER without `by`, plus `"code"` for a friend link.
- ACTIVE: `{"game":ID,"opponent":PLAYER,"clock","rated","lexicon","live":true,"yourTurn":true|false|null,"deadline":DATE|null}`.
  `yourTurn` and `deadline` are kept for daily games only (`null` for live ones). If there is a
  live game here, offer to go back to it: its clock is running.
- `{"t":"offers","add":[OFFER],"gone":[ID],"online":7}`: changes to the list.
- `{"t":"start","game":ID,"opponent":PLAYER,"clock","rated","lexicon"}`: open the game socket now.
  It is the answer (with `id`) to the `seek`, `accept` or `join` that made the game.
  A daily game whose maker is away waits for them under `games`.
- `{"t":"turn","game":ID,"yourTurn":true,"deadline":DATE}`: a daily game moved on.
- `{"t":"over","game":ID}`: one of your games ended (seen from the lobby).
- `{"t":"invitation","by":PLAYER,"clock","rated","lexicon","yours":false}`.
- `{"t":"history","games":[{"game":ID,"opponent":PLAYER,"clock","rated","lexicon","seat":0,"ended":DATE,"result":RESULT}],"more":true}`.
- `{"t":"record","game":ID,"state":STATE}`: the last STATE of that game, with everything shown.

## 4. Game

Say hello with the key; the answer is `state`, and after that every change (a move by either
player, the end) sends a fresh, complete `state` to both players. The page needs no memory of
earlier messages: draw what `state` says.

```json
{"t":"state","game":"...","turn":4,"phase":"playing","seat":0,"mover":0,
 "players":[PLAYER,PLAYER],"clock":"10","rated":true,"lexicon":"ENABLE",
 "board":"225 characters, row by row: . empty, C a tile, c a blank as C",
 "rack":"AEINRS?","counts":[7,7],"bag":58,"scores":[62,48],"scoreless":0,
 "left":[512300,498120],"deadline":1798075712300,"now":1798075200000,
 "here":[true,true],"history":[TURN],"rematch":[false,false],"result":null}
```

- `turn`: number of the turn about to be played, from 0. `mover`: seat to move.
- `phase`: `"waiting"` (a live game before both players have connected; clocks stand still),
  `"playing"`, `"over"`.
- `rack`: your own tiles, in the server's order; arrange them as you like. `counts`: tiles on each
  rack, `bag`: tiles in the bag. Unseen tiles are the 100 minus the board and your rack.
- `left`: time left for each player at `now`; for a daily game the mover's time for this move and
  the full allowance of the other. Only the mover's runs. Count down from `left` with a local
  timer (compare with `now`, not with the device's clock). `deadline`: when the mover's time ends.
- `here`: whether each player is connected.

TURN: `{"n":3,"by":1,"type":"play","tiles":[[111,"C"],[112,"A"],[113,"t"]],"words":["CAT"],"score":10,"total":48,"left":498120}`.
The first word is the main one. For `"type":"exchange"` there is `"count":3`, for `"pass"` nothing
more. Your own turns also carry `"rack"` (before the move) and, for an exchange, `"swap":"QVU"`.
Once the game is over every turn of both players carries them, so the page can review the game.

### From the page

| Message | Meaning |
|---|---|
| `{"t":"play","turn":4,"tiles":[[112,"C"],[113,"a"],[114,"T"]]}` | Plays 1 to 7 tiles from the rack; the order does not matter, a lower-case letter spends a blank. |
| `{"t":"exchange","turn":4,"tiles":"QV?"}` | Swaps 1 to 7 tiles; only with 7 or more in the bag. |
| `{"t":"pass","turn":4}` | Passes. |
| `{"t":"resign"}` | Gives the game up, on either player's turn. |
| `{"t":"rematch","on":true}` | After the end: asks for another game with the same terms (`false` takes it back). When both have asked, both get `{"t":"next","game":ID}`; seats are swapped. |
| `{"t":"sync"}` | Sends `state` again. |

An accepted move is answered with `ok` and then `state`. `turn` guards against a move sent twice
over a bad line: if it is not the present turn the answer is the error `stale`, followed by
`state`. A refused move changes nothing and costs nothing but time: the player tries again.

### Rules

Exactly the site's own (tilefish.cpp): 100 tiles, 7 on a rack, 50 points for all seven; the first
play covers the centre (two tiles or more); every later play touches a tile on the board; tiles in
one line without gaps. **Words are checked when played**: a play with a word that is not in the
list is refused (`not_words`), so there are no challenges.

- The game ends when a player has no tiles left and the bag is empty (they gain the points on the
  other rack and the other player loses them), or after six scoreless turns in a row (passes,
  exchanges, plays for 0): each player loses the points on their own rack.
- Live games: time for the whole game, running on the server; at zero the player loses, whatever
  the score. Both clocks stand still until both players have connected once. If one does not come
  within 60 seconds (5 minutes for a friend link), the game is called off without a result.
- Daily games: the time starts anew with every move and with the start of the game; whoever lets
  it run out loses. A game in which a player never made a first move is called off instead.

RESULT: `{"reason":"out","winner":0,"final":[402,371],"adjust":[6,-6],"racks":["","EIO"],"rating":[{"before":1512,"after":1530},{"before":1490,"after":1476}]}`.
`reason`: `"out"`, `"scoreless"`, `"resign"`, `"time"`, `"called_off"`. `winner`: a seat, or `-1`
for a tie or a game called off. `adjust`: points for the tiles left, already in `final`; `[0,0]`
after resigning or time. `rating` is `null` for an unrated game and comes in a second `state`
a moment after the end for a rated one.

A finished game stays open for a rematch for 10 minutes (daily: one day), then closes with 1000.
Its record stays under `history` for 90 days and is then deleted.

## 5. Ratings

Glicko-2, one for live and one for daily games, updated after every rated game. Everyone starts at
1500; the rating is provisional until its deviation falls to 110 or below, which takes about a
dozen games. Quick pairing first looks for ratings within 200 points and widens by 10 points for
every second the longer-waiting player has waited; daily seeks take anyone.

## 6. Errors

`{"t":"error","id"?:N,"code":"not_words","message":"QXZ is not in the list.","words":["QXZ"]}`.
`message` is plain English the page may show as it is; decide by `code`.

| Code | When |
|---|---|
| `bad_message` | Not JSON, too long, unknown `t`, a field missing or of the wrong type |
| `old_page` | `v` is not 1: ask the player to reload |
| `unknown_key` | No account with this key |
| `need_account` | The request needs an account: `register` first |
| `too_fast` | Too many messages, offers or accounts; wait a little |
| `full` | The server has reached its limit for today; new games start again after midnight UTC. Games in progress go on |
| `gone` | The offer, link or game no longer exists |
| `own_offer` | You cannot take your own offer or link |
| `in_game` | You are in a live game (`"game":ID`); finish it first |
| `too_many` | Your limit of offers, links or daily games (20) is reached |
| `not_your_turn`, `stale`, `game_over`, `not_started` | The game is not waiting for this move |
| `not_your_tiles` | A tile that is not on your rack |
| `bad_placement` | Squares taken, not in one line, a gap, not through the centre, not connected |
| `not_words` | `words` lists those not in the list |
| `few_tiles` | An exchange with fewer than 7 tiles in the bag |

Limits: 10 messages at once and 2 a second after that on each connection; 20 offers or links an
hour for each player.

## 7. What the page must do

- Switch off hints, the best move, the word check of the engine beyond "is this word in the list",
  and the board editor while an online game is on. The server cannot see whether someone uses an
  engine; say in the rules that it is not allowed.
- Never offer the engine as if it were a person. "Play Tilefish while you wait" is fine: keep the
  lobby socket open, and leave that game when `start` arrives.
- Store the key in `localStorage` only. Offer "Delete my data" (`forget`).

## 8. Trying it on one machine

`node online/dev/server.js` (Node 24 or later, nothing to install) runs the same lobby and game
code on `ws://localhost:8788`, with everything in memory: two browser windows, one of them private,
are two players.
