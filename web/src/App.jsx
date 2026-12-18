import { useRef, useState } from "react";
import * as THREE from "three";
import { useArduinoSocket } from "./useArduinoSocket";
import { parseOrientation } from "./orientation";
import { parseUwb } from "./uwb";
import { parseCamera } from "./camera";
import SharkPanel from "./SharkPanel";
import Background from "./Background";
import Static from "./Static";
import Gamepad from "./Gamepad";

const UWB_TAG = "TAG00001"; // the tag the prey is wearing
const CM_PER_FOOT = 30.48;

export default function App() {
  const orientationRef = useRef(null); // latest orientation from the Arduino, a THREE.Quaternion
  const distanceRef = useRef(null); // the distance text on screen
  const [cameraUrl, setCameraUrl] = useState(null); // the camera's video stream, once it has announced itself

  const connected = useArduinoSocket((line) => {
    const cam = parseCamera(line);
    if (cam) {
      setCameraUrl(cam); // arrives every 2 s; React skips the re-render when it hasn't changed
      return;
    }

    // messages can arrive dozens of times a second, so update refs, not React state
    const q = orientationRef.current ?? new THREE.Quaternion();
    if (parseOrientation(line, q)) orientationRef.current = q;

    const uwb = parseUwb(line);
    if (uwb?.tag === UWB_TAG && distanceRef.current) {
      distanceRef.current.textContent =
        uwb.cm === null
          ? "prey out of range"
          : `${Math.round(uwb.cm / CM_PER_FOOT)} ft to prey`;
    }
  });

  return (
    <>
      <Background orientationRef={orientationRef} />

      <main className="layout">
        <div className={connected ? "server online" : "server"}>
          server {connected ? "online" : "offline"}
        </div>

        <h1 className="title">Shark Stream</h1>

        <div className="camera">
          <Static />
          {cameraUrl && (
            // covers the static; if the stream breaks, the static shows again until the camera's next announcement retries it
            <img
              src={cameraUrl}
              alt="Live view from the shark"
              onError={() => setCameraUrl(null)}
            />
          )}
          <div className="distance" ref={distanceRef}>
            looking for prey
          </div>
        </div>

        <Gamepad />
        <SharkPanel orientationRef={orientationRef} />
      </main>
    </>
  );
}
