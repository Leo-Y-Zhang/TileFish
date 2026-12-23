// The word lists as compact word graphs (tools/make-lists.js).  One arc per 32-bit number, in
// the layout of the engine's own .kwg files: the letter (1 to 26) in the top byte, bit 23 = a
// word ends here, bit 22 = last arc of its node, and below them the place of the node the
// letter leads to (0: none).  Arc 0 leads to the first node.
const ENDS = 1 << 23, LAST = 1 << 22, PLACE = LAST - 1;

export function openGraph(buffer) {
  const arcs = new Uint32Array(buffer);
  if (arcs.length < 2 || !(arcs[0] & PLACE)) throw new Error("not a word graph");
  return arcs;
}

// Is `word` (upper case A to Z) in the list?
export function hasWord(arcs, word) {
  if (word.length < 2) return false;
  let node = arcs[0] & PLACE;
  for (let i = 0; ; ++i) {
    if (!node) return false;
    const letter = word.charCodeAt(i) - 64;
    while (arcs[node] >>> 24 !== letter) if (arcs[node++] & LAST) return false;
    if (i === word.length - 1) return (arcs[node] & ENDS) !== 0;
    node = arcs[node] & PLACE;
  }
}

// Builds the graph of a sorted list without repeats, sharing equal endings (Daciuk and others,
// 2000).  Used before a deployment, never on the server.
export function buildGraph(words) {
  const node = () => ({ arcs: [], number: 0, place: 0 });  // arcs: [letter, ends, node or null]
  const root = node(), known = new Map(), path = [root];
  const share = (depth) => {
    while (path.length - 1 > depth) {
      const child = path.pop(), arc = path.at(-1).arcs.at(-1);
      if (!child.arcs.length) { arc[2] = null; continue; }
      const key = child.arcs.map(([l, e, n]) => l + (e ? "!" : ".") + (n ? n.number : "")).join();
      const same = known.get(key);
      if (same) arc[2] = same;
      else { known.set(key, child); child.number = known.size; }
    }
  };
  let last = "";
  for (const word of words) {
    if (word <= last) throw new Error("the list is not sorted at " + word);
    let common = 0;
    while (common < last.length && word[common] === last[common]) ++common;
    share(common);
    for (let i = common; i < word.length; ++i) {
      const next = node();
      path.at(-1).arcs.push([word.charCodeAt(i) - 64, i === word.length - 1, next]);
      path.push(next);
    }
    last = word;
  }
  share(0);
  const nodes = [root, ...known.values()];
  let size = 1;
  for (const n of nodes) { n.place = size; size += n.arcs.length; }
  if (size > PLACE) throw new Error("the list is too long for this layout");
  const out = new Uint32Array(size);
  out[0] = LAST | root.place;
  for (const n of nodes) {
    n.arcs.forEach(([letter, ends, to], i) => {
      out[n.place + i] = (letter << 24) | (ends ? ENDS : 0) | (i === n.arcs.length - 1 ? LAST : 0) | (to ? to.place : 0);
    });
  }
  return out;
}
