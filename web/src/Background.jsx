import { useMemo } from "react";
import * as THREE from "three";
import { Canvas, useFrame } from "@react-three/fiber";
import { useTexture } from "@react-three/drei";

const PANORAMA = "/underwater-skybox/textures/texture.jpeg"; // a 360° photo, twice as wide as it is tall
const FLIP = [0, 0, Math.PI]; // the photo is stored upside down: turn it so the surface is up
const NOSE = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 1, 0), Math.PI); // the camera looks along -Z, the shark's nose along +Z

function Panorama() {
  const texture = useTexture(PANORAMA, (loaded) => {
    loaded.mapping = THREE.EquirectangularReflectionMapping; // wrap the flat photo all the way around
    loaded.colorSpace = THREE.SRGBColorSpace;
    loaded.generateMipmaps = false; // otherwise a thin line shows where the photo's edges meet
    loaded.minFilter = THREE.LinearFilter;
  });
  return <primitive attach="background" object={texture} />;
}

// Points the camera wherever the shark's nose points, so the water turns as the shark turns
function FollowShark({ orientationRef }) {
  const target = useMemo(() => new THREE.Quaternion(), []);
  useFrame(({ camera }) => {
    target.copy(orientationRef.current ?? new THREE.Quaternion()).multiply(NOSE);
    // ease toward it, the same way the shark in the orientation panel does
    camera.quaternion.slerp(target, 0.3);
  });
  return null;
}

// The underwater view behind the whole page
export default function Background({ orientationRef }) {
  return (
    <div className="background">
      <Canvas
        camera={{ fov: 75, quaternion: NOSE.toArray() }}
        scene={{ backgroundRotation: FLIP }}
      >
        <Panorama />
        <FollowShark orientationRef={orientationRef} />
      </Canvas>
    </div>
  );
}
