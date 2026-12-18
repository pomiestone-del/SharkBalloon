import { useEffect, useRef } from "react";

const SIZE = 160; // dots across; the browser stretches them to fill the circle, which softens them like an old TV

// Looping TV static, shown in the camera circle whenever there's no video
export default function Static() {
  const canvasRef = useRef();

  useEffect(() => {
    const ctx = canvasRef.current.getContext("2d");
    const image = ctx.createImageData(SIZE, SIZE);
    const pixels = new Uint32Array(image.data.buffer); // one number per dot, so each frame is quick to fill
    let frame;

    function draw() {
      for (let i = 0; i < pixels.length; i++) {
        const grey = (Math.random() * 256) | 0;
        pixels[i] = 0xff000000 | (grey << 16) | (grey << 8) | grey; // opaque, same value for red, green and blue
      }
      ctx.putImageData(image, 0, 0);
      frame = requestAnimationFrame(draw);
    }
    draw();
    return () => cancelAnimationFrame(frame);
  }, []);

  return <canvas ref={canvasRef} className="static" width={SIZE} height={SIZE} />;
}
