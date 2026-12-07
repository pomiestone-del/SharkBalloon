// Reads a UWB distance message from the Arduino.
// Returns { tag, cm } where cm is null if the tag didn't answer, or null for any other kind of line.
//
// Format, one per line:
//   uwb,<tag address>,<distance in cm>   e.g. uwb,TAG00001,40
//   uwb,<tag address>,none               the tag didn't reply in time
export function parseUwb(line) {
  const [kind, tag, value, ...extra] = line.split(',')
  if (kind !== 'uwb' || !tag || value === undefined || extra.length) return null
  if (value === 'none') return { tag, cm: null }
  const cm = Number(value)
  if (value === '' || Number.isNaN(cm)) return null
  return { tag, cm }
}
