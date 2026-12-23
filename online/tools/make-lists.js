// Turns the word lists the site publishes (ENABLE.txt, OXENDICT.txt, CEL.txt) into the word
// graphs the server looks words up in:   node tools/make-lists.js
// The server only answers whether a word is in a list; it never sends a list.  Their sources
// and licences are in LEXICONS.md.
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { pathToFileURL } from "node:url";
import { buildGraph } from "../src/words.js";

export const LISTS = ["ENABLE", "OXENDICT", "CEL"];
const file = (path) => new URL(path, import.meta.url);

// As the engine reads them: the first column, any case, 2 to 15 letters; # starts a remark.
export function readList(name) {
  const words = new Set();
  for (const line of readFileSync(file(`../../${name}.txt`), "utf8").split(/\r?\n/)) {
    const word = line.trim().split(/\s/)[0].toUpperCase();
    if (/^[A-Z]{2,15}$/.test(word)) words.add(word);
  }
  return [...words].sort();
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  mkdirSync(file("../lists/"), { recursive: true });
  for (const name of LISTS) {
    const words = readList(name), graph = buildGraph(words);
    writeFileSync(file(`../lists/${name}.dawg`), new Uint8Array(graph.buffer));
    console.log(`${name}: ${words.length} words, ${graph.byteLength} bytes`);
  }
}
