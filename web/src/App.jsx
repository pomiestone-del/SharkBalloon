import { useRef, useState } from "react";
import * as THREE from "three";
import { Canvas, useFrame } from "@react-three/fiber";
import { Bounds, useCubeTexture, useGLTF } from "@react-three/drei";
import { useArduinoSocket } from "./useArduinoSocket";
import { parseOrientation } from "./orientation";
import { parseUwb } from "./uwb";
import { parseCamera } from "./camera";

const UWB_TAG = "TAG00001"; // the tag whose distance is shown
const SKY = "sky06"; // which sky to show: a folder in public/ with its six faces (sky05 or sky06)

function Skybox() {
  const sky = useCubeTexture(
    ["px.png", "nx.png", "py.png", "ny.png", "pz.png", "nz.png"],
    { path: `/${SKY}/` },
  );
  return <primitive attach="background" object={sky} />;
}

function Shark({ orientationRef }) {
  const { scene } = useGLTF("/shark.glb");
  const ref = useRef();

  useFrame(() => {
    // ease toward the latest reading so the shark moves smoothly between messages
    if (orientationRef.current)
      ref.current.quaternion.slerp(orientationRef.current, 0.3);
  });

  return <primitive ref={ref} object={scene} />;
}

export default function App() {
  const orientationRef = useRef(null); // latest orientation from the Arduino, a THREE.Quaternion
  const lastLineRef = useRef(null); // the "last message" text on screen
  const distanceRef = useRef(null); // the distance text on screen
  const [cameraUrl, setCameraUrl] = useState(null); // the camera's video stream, once it has announced itself

  const connected = useArduinoSocket((line) => {
    const cam = parseCamera(line);
    if (cam) {
      setCameraUrl(cam); // arrives every 2 s; React skips the re-render when it hasn't changed
      return;
    }

    // messages can arrive dozens of times a second, so update refs, not React state
    if (lastLineRef.current) lastLineRef.current.textContent = line;
    const q = orientationRef.current ?? new THREE.Quaternion();
    if (parseOrientation(line, q)) orientationRef.current = q;

    const uwb = parseUwb(line);
    if (uwb?.tag === UWB_TAG && distanceRef.current) {
      distanceRef.current.textContent =
        uwb.cm === null ? "no reply" : `${(uwb.cm / 100).toFixed(2)} m`;
    }
  });

  return (
    <>
      {/* the sky is turned half way round so its sun is on the same side as the directional light */}
      <Canvas
        camera={{ position: [6, 2, 10] }}
        scene={{ backgroundRotation: [0, Math.PI, 0] }}
      >
        <Skybox />
        <ambientLight intensity={0.6} />
        <directionalLight position={[3, 5, 2]} intensity={1.5} />
        {/* Bounds moves the camera so the whole shark fits on screen, whatever size it was exported at */}
        <Bounds fit clip margin={1.3}>
          <Shark orientationRef={orientationRef} />
        </Bounds>
        <axesHelper args={[8]} />
      </Canvas>

      <div className="status">
        <div>server: {connected ? "connected" : "not connected"}</div>
        <div>
          distance to {UWB_TAG}: <span ref={distanceRef}>none yet</span>
        </div>
        <div>
          last message: <span ref={lastLineRef}>none yet</span>
        </div>
        <div>camera: {cameraUrl ?? "not seen yet"}</div>
      </div>

      {cameraUrl && (
        <img className="camera" src={cameraUrl} alt="Shark camera" />
      )}
    </>
  );
}

useGLTF.preload("/shark.glb");
