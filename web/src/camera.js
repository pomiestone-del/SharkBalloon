// Reads the camera's stream address, which server.py passes on from the XIAO camera board.
// Returns the URL, or null for any other kind of line.
//
// Format:  cam,<stream url>   e.g. cam,http://10.20.30.40:81/stream
export function parseCamera(line) {
  if (!line.startsWith('cam,')) return null
  const url = line.slice('cam,'.length)
  return url.startsWith('http://') || url.startsWith('https://') ? url : null
}
