import { useRef } from "react";
import { Canvas, useFrame } from "@react-three/fiber";
import { Bounds, useGLTF } from "@react-three/drei";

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

// The panel with the 3D shark, seen from its side with its nose pointing right
export default function SharkPanel({ orientationRef }) {
  return (
    <section className="orientation">
      <Canvas camera={{ position: [-10, 2, 3] }}>
        <ambientLight intensity={2} />
        <directionalLight position={[-3, 5, 2]} intensity={4} />
        {/* Bounds moves the camera so the whole shark fits in the panel, whatever size it was exported at */}
        <Bounds fit clip margin={0.9}>
          <Shark orientationRef={orientationRef} />
        </Bounds>
      </Canvas>
      <h2>Orientation</h2>
    </section>
  );
}

useGLTF.preload("/shark.glb");
