// Glicko-2 (Mark Glickman, "Example of the Glicko-2 system", 2022), with every game a rating
// period of its own.  A rating is {r, rd, v, at}: the rating, its deviation, the volatility and
// when it was last updated.  The deviation grows again while a player does not play.
const SCALE = 173.7178, TAU = 0.5, PERIOD = 4.7 * 86400000;  // (a year without games takes a deviation of 50 to about 105)
export const NEW = { r: 1500, rd: 350, v: 0.06, at: 0 };
const MIN_R = 400, MIN_RD = 45, MAX_RD = 350, PROVISIONAL = 110;

export const provisional = (p) => p.rd > PROVISIONAL;

// The rating after one period; games: [{r, rd, score}], score 1, 0.5 or 0.
export function update({ r, rd, v }, games) {
  const mu = (r - 1500) / SCALE, phi = rd / SCALE;
  let info = 0, gain = 0;
  for (const o of games) {
    const p = o.rd / SCALE, g = 1 / Math.sqrt(1 + (3 * p * p) / Math.PI ** 2);
    const e = 1 / (1 + Math.exp(-g * (mu - (o.r - 1500) / SCALE)));
    info += g * g * e * (1 - e);
    gain += g * (o.score - e);
  }
  const variance = 1 / info, delta = variance * gain;
  // The new volatility: the zero of f, between A and B (the "Illinois" method).
  const a = Math.log(v * v);
  const f = (x) => {
    const e = Math.exp(x), d = phi * phi + variance + e;
    return (e * (delta * delta - d)) / (2 * d * d) - (x - a) / (TAU * TAU);
  };
  let A = a, B;
  if (delta * delta > phi * phi + variance) B = Math.log(delta * delta - phi * phi - variance);
  else for (let k = 1; ; ++k) if (f((B = a - k * TAU)) >= 0) break;
  let fA = f(A), fB = f(B);
  for (let i = 0; i < 100 && Math.abs(B - A) > 1e-6; ++i) {
    const C = A + ((A - B) * fA) / (fB - fA), fC = f(C);
    if (fC * fB <= 0) { A = B; fA = fB; } else fA /= 2;
    B = C;
    fB = fC;
  }
  const vol = Math.exp(A / 2), wide = Math.sqrt(phi * phi + vol * vol), phi2 = 1 / Math.sqrt(1 / (wide * wide) + info);
  return { r: 1500 + SCALE * (mu + phi2 * phi2 * gain), rd: SCALE * phi2, v: vol };
}

const rested = (p, now) => {
  const periods = p.at ? Math.max(0, now - p.at) / PERIOD : 0;
  return { ...p, rd: Math.min(MAX_RD, Math.sqrt(p.rd ** 2 + periods * (p.v * SCALE) ** 2)) };
};

// Both players' ratings after a game; score: what the first one earned (1, 0.5 or 0).
export function rate(a, b, score, now) {
  a = rested(a, now);
  b = rested(b, now);
  const bounds = (p) => ({ r: Math.max(MIN_R, p.r), rd: Math.min(MAX_RD, Math.max(MIN_RD, p.rd)), v: p.v, at: now });
  return [bounds(update(a, [{ ...b, score }])), bounds(update(b, [{ ...a, score: 1 - score }]))];
}
