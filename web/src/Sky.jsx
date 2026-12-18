import { Canvas } from "@react-three/fiber";
import { useCubeTexture } from "@react-three/drei";

const SKY = "sky05"; // which sky to show: a folder in public/ with its six faces (sky05 or sky06)
const LOOK = [0.45, 2.2, 0]; // which part of the sky is on screen: tilt up, turn, roll (radians)

function Skybox() {
  const sky = useCubeTexture(
    ["px.png", "nx.png", "py.png", "ny.png", "pz.png", "nz.png"],
    { path: `/${SKY}/` },
  );
  return <primitive attach="background" object={sky} />;
}

// The sky behind the whole page. It never moves, so it's only drawn when something changes.
export default function Sky() {
  return (
    <div className="sky">
      <Canvas
        frameloop="demand"
        camera={{ fov: 60, rotation: [...LOOK, "YXZ"] }}
      >
        <Skybox />
      </Canvas>
    </div>
  );
}
