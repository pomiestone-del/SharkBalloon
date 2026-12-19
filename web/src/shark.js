// Reads the shark's reply to a steering command or heartbeat.
// Returns { power, rightPush, ack } or null for any other kind of line:
//   power       tail power, 0 to 255
//   rightPush   how long right pushes last when swimming forward, in percent of left ones
//   ack         number of the last command the shark has run
//
// Format:  shark,<name>=<value>,...   e.g. shark,m=1,pt=0,P=200,L=120,a=12   (stateString in shark.ino lists the names)
export function parseShark(line) {
  if (!line.startsWith('shark,')) return null
  const fields = Object.fromEntries(line.split(',').map((field) => field.split('=')))
  return { power: Number(fields.P), rightPush: Number(fields.L), ack: Number(fields.a) }
}
