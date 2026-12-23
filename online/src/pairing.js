// Who plays whom.  An offer is {offer, pid, rating, clock, rated, lexicon, since}.
import { CLOCKS } from "./game.js";

const NEAR = 200, WIDER = 10;  // points of rating, and how many more for every second of waiting

// From when two offers suit each other (milliseconds since 1970), or Infinity if never.
export function suitsFrom(a, b) {
  if (a.pid === b.pid || a.clock !== b.clock || a.rated !== b.rated || a.lexicon !== b.lexicon) return Infinity;
  const apart = CLOCKS[a.clock].live ? Math.max(0, Math.abs(a.rating - b.rating) - NEAR) : 0;
  return Math.max(a.since, b.since, Math.min(a.since, b.since) + (apart / WIDER) * 1000);
}

// The offer that suits a new one best: the nearest rating, then the longest wait.
export function bestFor(offer, offers, now) {
  const far = (o) => Math.abs(o.rating - offer.rating);
  return offers.filter((o) => suitsFrom(offer, o) <= now).sort((a, b) => far(a) - far(b) || a.since - b.since)[0] || null;
}

// The next pair among waiting offers and when it suits: {a, b, at}, or null.
export function nextPair(offers) {
  let best = null;
  offers.forEach((a, i) => {
    for (const b of offers.slice(i + 1)) {
      const at = suitsFrom(a, b);
      if (at < (best ? best.at : Infinity)) best = { a, b, at };
    }
  });
  return best;
}
