// `markers` snapshots normally carry `items`; `markers` is accepted as a
// compatibility alias of the same complete list.
export function extractMarkerItems(msg) {
  if (!msg) return [];
  if (Array.isArray(msg.items)) return msg.items;
  if (Array.isArray(msg.markers)) return msg.markers;
  return [];
}
