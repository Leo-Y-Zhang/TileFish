import { test } from "node:test";
import assert from "node:assert/strict";
import { NEW, provisional, rate, update } from "../src/rating.js";
import { bestFor, nextPair, suitsFrom } from "../src/pairing.js";
import { GAMES, LOBBY, failure, read, spend } from "../src/messages.js";
import { NAMES, makeName } from "../src/names.js";

const near = (a, b, by) => assert.ok(Math.abs(a - b) <= by, `${a} is not ${b}`);

test("Glicko-2: Glickman's own example", () => {
  const p = update({ r: 1500, rd: 200, v: 0.06 }, [{ r: 1400, rd: 30, score: 1 }, { r: 1550, rd: 100, score: 0 }, { r: 1700, rd: 300, score: 0 }]);
  near(p.r, 1464.06, 0.02);
  near(p.rd, 151.52, 0.01);
  near(p.v, 0.05999, 0.00001);
});

test("a win between newcomers moves both alike; ties between equals move nobody", () => {
  const [a, b] = rate(NEW, NEW, 1, 1000);
  near(a.r - 1500, 1500 - b.r, 1e-9);
  assert.ok(a.r > 1600 && a.rd < 350);
  near(rate(NEW, NEW, 0.5, 1000)[0].r, 1500, 1e-9);
});

test("provisional for about a dozen games, uncertain again after a long rest", () => {
  let a = NEW, b = NEW, n = 0;
  while (provisional(a)) [a, b] = rate(a, b, n % 2, 1000 + n++);
  assert.ok(n >= 8 && n <= 16, `${n} games`);
  const rest = rate({ ...a, rd: 50 }, { ...b, rd: 50 }, 0.5, 1000 + 365 * 86400000)[0];
  assert.ok(rest.rd > 70, `${rest.rd}`);
});

test("ratings stay within bounds however many games are lost", () => {
  let a = { ...NEW, r: 450, rd: 200 };
  for (let i = 0; i < 50; ++i) a = rate(a, { ...NEW, r: 500, rd: 50 }, 0, 1000 + i)[0];
  assert.ok(a.r >= 400 && a.rd >= 45);
});

const offer = (pid, rating, since = 0, more = {}) => ({ offer: "o" + pid, pid, rating, clock: "10", rated: true, lexicon: "CEL", since, ...more });

test("pairing: same terms, another player, ratings that near each other with time", () => {
  assert.equal(suitsFrom(offer(1, 1500), offer(2, 1700)), 0);
  assert.equal(suitsFrom(offer(1, 1500), offer(2, 1800, 4000)), 10000);
  assert.equal(suitsFrom(offer(1, 1500), offer(2, 1800, 40000)), 40000);
  for (const other of [offer(1, 1500), offer(2, 1500, 0, { clock: "15" }), offer(2, 1500, 0, { rated: false }), offer(2, 1500, 0, { lexicon: "ENABLE" })])
    assert.equal(suitsFrom(offer(1, 1500), other), Infinity);
  assert.equal(suitsFrom(offer(1, 1500, 0, { clock: "1d" }), offer(2, 2900, 5, { clock: "1d" })), 5);
});

test("the nearest rating is taken first, and the next pair is known in advance", () => {
  const waiting = [offer(2, 1650), offer(3, 1510), offer(4, 1900)];
  assert.equal(bestFor(offer(1, 1500), waiting, 0).pid, 3);
  assert.equal(bestFor(offer(1, 2500), waiting, 0), null);
  assert.equal(nextPair([offer(1, 1500)]), null);
  const p = nextPair([offer(1, 1000), offer(2, 1500), offer(4, 1900)]);
  assert.deepEqual([p.a.pid, p.b.pid, p.at], [2, 4, 20000]);
});

test("messages: only what the protocol names gets through, without strange fields", () => {
  assert.deepEqual(read('{"t":"pass","turn":3,"id":7,"rack":"QQQ","__proto__":{"x":1}}', GAMES), { t: "pass", id: 7, turn: 3 });
  assert.deepEqual(read('{"t":"seek","clock":"1d","rated":true,"lexicon":"CEL"}', LOBBY), { t: "seek", clock: "1d", rated: true, lexicon: "CEL" });
  const no = ["", "x", "null", "[]", "1", "{}", '{"t":1}', '{"t":"toString"}', '{"t":"constructor"}', '{"t":"pass"}', '{"t":"pass","turn":-1}', '{"t":"pass","turn":1.5}', '{"t":"pass","turn":"1"}',
    '{"t":"pass","turn":1,"id":"1"}', '{"t":"play","turn":1,"tiles":[]}', '{"t":"play","turn":1,"tiles":[[225,"A"]]}', '{"t":"play","turn":1,"tiles":[[1,"AB"]]}', '{"t":"play","turn":1,"tiles":[[1,"?"]]}',
    '{"t":"play","turn":1,"tiles":[[1,"A",2]]}', `{"t":"play","turn":1,"tiles":${JSON.stringify(Array(8).fill([1, "A"]))}}`, '{"t":"exchange","turn":1,"tiles":"ABCDEFGH"}', '{"t":"exchange","turn":1,"tiles":"a"}',
    '{"t":"rematch"}', `{"t":"sync","x":"${"y".repeat(2048)}"}`];
  for (const m of no) assert.equal(read(m, GAMES), null, m);
  for (const m of ['{"t":"seek","clock":"constructor","rated":true,"lexicon":"CEL"}', '{"t":"seek","clock":"10","rated":1,"lexicon":"CEL"}', '{"t":"seek","clock":"10","rated":true,"lexicon":"CSW24"}', '{"t":"join","code":"short"}', '{"t":"hello","v":1,"key":"short"}', '{"t":"play","turn":1,"tiles":[[1,"A"]]}'])
    assert.equal(read(m, LOBBY), null, m);
  assert.equal(read(new ArrayBuffer(4), GAMES), null);
});

test("errors speak plain English", () => {
  assert.deepEqual(failure("not_words", 4, { words: ["QXZ"] }), { t: "error", id: 4, code: "not_words", message: "QXZ is not in the list.", words: ["QXZ"] });
  assert.equal(failure("gone").id, undefined);
});

test("ten messages at once, two a second after that", () => {
  const b = { left: 10, at: 0 };
  const passed = (now, n) => Array.from({ length: n }, () => spend(b, now)).filter(Boolean).length;
  assert.equal(passed(0, 15), 10);
  assert.equal(passed(1000, 5), 2);
  assert.equal(passed(100000, 50), 10);
});

test("names: two known words and a number, plenty of them", () => {
  let i = 0;
  assert.match(makeName((n) => (i += 7) % n), /^[A-Z][a-z]+ [A-Z][a-z]+ \d\d$/);
  assert.ok(NAMES > 500000, `${NAMES}`);
});
