import { useRef, useState } from "react";
import * as THREE from "three";
import { useArduinoSocket } from "./useArduinoSocket";
import { parseOrientation } from "./orientation";
import { parseUwb } from "./uwb";
import { parseCamera } from "./camera";
import { parseShark } from "./shark";
import SharkPanel from "./SharkPanel";
import Background from "./Background";
import Static from "./Static";
import Gamepad from "./Gamepad";
import Keyboard from "./Keyboard";

const UWB_TAG = "TAG00001"; // the tag the target is wearing
const CM_PER_FOOT = 30.48;
const MAX_POWER = 255;

export default function App() {
  const orientationRef = useRef(null); // latest orientation from the Arduino, a THREE.Quaternion
  const distanceRef = useRef(null); // the distance text on screen
  const [cameraUrl, setCameraUrl] = useState(null); // the camera's video stream, once it has announced itself

  const [control, setControl] = useState("gamepad"); // who steers: "gamepad", "keyboard" (this computer's) or "other" (another computer's)
  const replyRef = useRef(null); // the shark's latest reply, from parseShark
  const [power, setPower] = useState(null); // tail power in percent, once the shark has reported it

  const { connected, send } = useArduinoSocket((line) => {
    if (line.startsWith("control,")) {
      setControl(line.slice("control,".length));
      return;
    }
    const shark = parseShark(line);
    if (shark) {
      replyRef.current = shark;
      setPower(Math.round((shark.power / MAX_POWER) * 100)); // like setCameraUrl below, only re-renders on a change
      return;
    }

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
          ? "out of range"
          : `${Math.round(uwb.cm / CM_PER_FOOT)} ft`;
    }
  });

  // if the server connection drops, the server goes back to the gamepad too
  const keyboardOn = connected && control === "keyboard";

  return (
    <>
      <Background orientationRef={orientationRef} />

      <main className="layout">
        <h1 className="title">Shark Stream!!!</h1>

        <div className="frame">
          <section className="panel left">
            <h2>Server Status</h2>
            <div className={connected ? "server-status online" : "server-status"}>
              {connected ? "✓ Connected" : "✕ Disconnected"}
            </div>

            <h2 className="power-title">Tail Power</h2>
            <div className="power">
              <div className="power-bar">
                <div style={{ width: `${power ?? 0}%` }} />
              </div>
              {power === null ? "--" : `${power}%`}
            </div>
          </section>

          <section className="panel right">
            <h2>Distance to Target</h2>
            <div className="distance" ref={distanceRef}>
              --
            </div>
          </section>

          <section className="panel left">
            {keyboardOn ? <Keyboard send={send} replyRef={replyRef} /> : <Gamepad />}
            <button
              className="control-toggle"
              disabled={!connected}
              onClick={() =>
                send(keyboardOn ? "control,gamepad" : "control,keyboard")
              }
            >
              {keyboardOn ? "Use gamepad" : "Use keyboard"}
            </button>
            {connected && control === "other" && (
              <p className="control-note">another computer is steering</p>
            )}
          </section>
          <SharkPanel orientationRef={orientationRef} />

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
          </div>
        </div>
      </main>
    </>
  );
}
