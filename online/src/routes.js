// The server's three addresses, and who may use them.
import { isGameId } from "./messages.js";

// {status: true}, {object: "lobby"}, {object: GAME_ID} or null.
export function route(path) {
  if (path === "/v1/status") return { status: true };
  if (path === "/v1/lobby") return { object: "lobby" };
  const game = path.startsWith("/v1/game/") && path.slice(9);
  return game && isGameId(game) ? { object: game } : null;
}

// Pages of the site, and of this machine for work on it.
export const allowed = (origin) => origin === "https://tilefishdev.github.io" || /^http:\/\/(localhost|127\.0\.0\.1)(:\d{1,5})?$/.test(origin || "");
