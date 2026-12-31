// Parses one line received from the game-side backend through the DroidDeck
// bridge. Returns the decoded object, or null for malformed/ignored lines.

export function parseProtocolLine(line) {
  let obj;
  try {
    obj = JSON.parse(line);
  } catch (_) {
    return null;
  }
  if (!obj || typeof obj !== "object") return null;
  return obj;
}
