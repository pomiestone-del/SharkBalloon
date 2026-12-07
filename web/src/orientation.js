import * as THREE from 'three'

const DEG = Math.PI / 180
const euler = new THREE.Euler()

// Reads an orientation message from the Arduino into `target` (a THREE.Quaternion).
// Returns false for any other kind of line, which is ignored.
//
// Supported formats, one per line:
//   rpy,<roll>,<pitch>,<yaw>   angles in degrees, e.g. from the Madgwick library's getRoll() etc.
//   q,<w>,<x>,<y>,<z>          a quaternion
//
// The model's nose points along +Z and up is +Y. If the shark turns the wrong way
// compared to the board, swap or negate the angles in the rpy case below.
export function parseOrientation(line, target) {
  const [kind, ...rest] = line.split(',')
  const v = rest.map(Number)
  if (v.some(Number.isNaN)) return false

  if (kind === 'rpy' && v.length === 3) {
    const [roll, pitch, yaw] = v
    // yaw turns around up (Y), pitch around the side axis (X), roll around the nose (Z)
    euler.set(pitch * DEG, yaw * DEG, roll * DEG, 'YXZ')
    target.setFromEuler(euler)
    return true
  }

  if (kind === 'q' && v.length === 4) {
    const [w, x, y, z] = v
    target.set(x, y, z, w).normalize()
    return true
  }

  return false
}
