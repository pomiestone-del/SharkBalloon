import { useEffect, useRef, useState } from "react";

const STICK_TRAVEL = 7; // how far a stick moves in the drawing when pushed all the way

const BODY =
  "M125 107H277C302 107 325 118 334 142C350 185 376 255 376 290C376 322 362 339 338 339C318 339 300 300 283 283C275 275 268 271 260 271H142C134 271 127 275 119 283C102 300 84 339 64 339C40 339 26 322 26 290C26 255 52 185 68 142C77 118 100 107 125 107Z";
const TRIGGER =
  "M0 11.5a11.5 11.5 0 0 1 23 0V29a5 5 0 0 1-5 5H5a5 5 0 0 1-5-5Z";
const PETAL = "M-8-21Q0-24 8-21Q13-18 9-13L3-8Q0-5.5-3-8L-9-13Q-13-18-8-21Z"; // one of four around a center

// Button numbers are the browser's "standard" gamepad layout: https://w3c.github.io/gamepad/#remapping
const PETALS = [
  // D-pad: up, right, down, left
  { button: 12, x: 157, y: 225, turn: 0 },
  { button: 15, x: 157, y: 225, turn: 90 },
  { button: 13, x: 157, y: 225, turn: 180 },
  { button: 14, x: 157, y: 225, turn: 270 },
  // Y, B, A, X
  { button: 3, x: 288, y: 162, turn: 0 },
  { button: 1, x: 288, y: 162, turn: 90 },
  { button: 0, x: 288, y: 162, turn: 180 },
  { button: 2, x: 288, y: 162, turn: 270 },
];
const STICKS = [
  { button: 10, x: 114, y: 162 }, // left
  { button: 11, x: 247, y: 225 }, // right
];

// Shows what's being pressed on a gamepad connected to the computer this page is open on.
// Display only: shark_gamepad.py is what actually steers the shark.
export default function Gamepad() {
  const buttons = useRef([]); // the drawing's shapes, by button number
  const sticks = useRef([]); // left, right
  const [found, setFound] = useState(false);

  useEffect(() => {
    let frame;
    function update() {
      const pad = [...(navigator.getGamepads?.() ?? [])].find(Boolean);
      setFound(Boolean(pad)); // React skips the re-render when it hasn't changed

      // this runs every frame, so change the drawing directly instead of through React state
      buttons.current.forEach((shape, i) => {
        // value is 0 to 1: triggers fill in gradually, other buttons are on or off
        if (shape) shape.style.fillOpacity = pad?.buttons[i]?.value ?? 0;
      });
      sticks.current.forEach((stick, i) => {
        const x = (pad?.axes[i * 2] ?? 0) * STICK_TRAVEL;
        const y = (pad?.axes[i * 2 + 1] ?? 0) * STICK_TRAVEL;
        stick?.setAttribute("transform", `translate(${x} ${y})`);
      });
      frame = requestAnimationFrame(update);
    }
    update();
    return () => cancelAnimationFrame(frame);
  }, []);

  // connects a shape to its button number
  const button = (i) => ({
    className: "button",
    ref: (shape) => {
      buttons.current[i] = shape;
    },
  });

  return (
    <section className="panel left">
      <div className="gamepad">
        <svg viewBox="0 0 412 375" role="img" aria-label="Gamepad">
          <path className="shadow" d={BODY} transform="translate(0 15)" />
          <path className="body" d={BODY} />
          <path className="grips" d="M48 203L126 274M354 203L276 274" />

          {/* triggers and bumpers */}
          <path {...button(6)} className="button outside" d={TRIGGER} transform="translate(123 35)" />
          <path {...button(7)} className="button outside" d={TRIGGER} transform="translate(256 35)" />
          <rect {...button(4)} className="button outside" x="112" y="82" width="34" height="11" rx="5.5" />
          <rect {...button(5)} className="button outside" x="256" y="82" width="34" height="11" rx="5.5" />

          {/* the two small middle buttons */}
          <circle {...button(8)} cx="172" cy="164" r="8.5" />
          <circle {...button(9)} cx="232" cy="164" r="8.5" />

          <circle className="body" cx="157" cy="225" r="30.5" />
          <circle className="body" cx="288" cy="162" r="30.5" />
          {PETALS.map(({ button: i, x, y, turn }) => (
            <path
              key={i}
              {...button(i)}
              d={PETAL}
              transform={`translate(${x} ${y}) rotate(${turn})`}
            />
          ))}

          {STICKS.map(({ button: i, x, y }, side) => (
            <g key={i}>
              <circle className="body" cx={x} cy={y} r="30.5" />
              <g
                ref={(stick) => {
                  sticks.current[side] = stick;
                }}
              >
                <circle {...button(i)} cx={x} cy={y} r="23" />
              </g>
            </g>
          ))}
        </svg>
        {/* browsers hide a gamepad from the page until one of its buttons is pressed */}
        {!found && <p>press a button to connect</p>}
      </div>
    </section>
  );
}
