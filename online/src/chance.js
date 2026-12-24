// Chance, keys and names of things, all from the system's cryptographic source.
import { createHash } from "node:crypto";

// A fair whole number from 0 to n - 1 (n up to 2^48).
export function rand(n) {
  const limit = 2 ** 48 - (2 ** 48 % n);
  for (;;) {
    const b = crypto.getRandomValues(new Uint8Array(6));
    const x = b.reduce((sum, v) => sum * 256 + v, 0);
    if (x < limit) return x % n;  // the few numbers above would favour small results
  }
}

const word = (letters, length) => Array.from({ length }, () => letters[rand(letters.length)]).join("");
const MANY = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
export const newKey = () => word(MANY, 43);   // 258 bits
export const newId = () => word(MANY, 22);    // 132 bits
export const newCode = () => word("abcdefghjkmnpqrstuvwxyz23456789", 16);  // 79 bits
export const hash = (key) => createHash("sha256").update(key).digest("base64url");
