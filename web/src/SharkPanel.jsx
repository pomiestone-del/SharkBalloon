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

// The panel with the 3D shark, seen from its side with its nose pointing right.
// The canvas is see-through, so only the shark shows.
export default function SharkPanel({ orientationRef }) {
  return (
    <section className="panel right orientation">
      <Canvas camera={{ position: [-10, 2, 3] }}>
        <ambientLight intensity={2.5} />
        <directionalLight position={[-3, 5, 2]} intensity={7} />
        {/* Bounds moves the camera so the whole shark fits in the panel, whatever size it was exported at */}
        <Bounds fit clip margin={1.05}>
          <Shark orientationRef={orientationRef} />
        </Bounds>
      </Canvas>
    </section>
  );
}

useGLTF.preload("/shark.glb");
