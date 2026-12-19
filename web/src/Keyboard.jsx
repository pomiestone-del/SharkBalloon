import { useEffect, useState } from "react";

// Keys are named by their position on the keyboard (event.code), and each sends one of the
// command letters listed at the top of full_anchor/shark.ino.
const STEER_KEYS = {
  // act for as long as they're held
  KeyW: "w", // swim forward
  KeyA: "a", // turn left
  KeyD: "d", // turn right
};
const PRESS_KEYS = {
  // act once per press
  ArrowUp: "u", // head up
  ArrowDown: "j", // head down
  Space: "s", // emergency stop
  Minus: "-", // tail power down
  Equal: "+", // tail power up
  // for tuning, so not in the key list on screen: evens out the tail's swing when
  // swimming forward, and prints the new value to the browser's console
  BracketLeft: "[", // swim more to the left
  BracketRight: "]", // swim more to the right
};

// the key list on screen: the keys' codes, what's printed on them, and what they do
const KEYS = [
  [["KeyW"], ["W"], "forward"],
  [["KeyA", "KeyD"], ["A", "D"], "turn"],
  [["ArrowUp", "ArrowDown"], ["↑", "↓"], "point nose"],
  [["Minus", "Equal"], ["-", "+"], "power"],
  [["Space"], ["space"], "emergency brake"],
];

// Same timing as shark_gamepad.py: the shark stops swimming after 1.5 s without a message
const HEARTBEAT_MS = 300;
const RESEND_MS = 80;
const GIVE_UP_MS = 1000;

// Only one movement at a time: the newest key wins, and letting go of it goes back to
// the one still held, if any (a Set remembers the order things were added). Nothing held = stop.
function steering(held) {
  const newest = [...held].filter((code) => STEER_KEYS[code]).at(-1);
  return STEER_KEYS[newest] ?? "x";
}

// Steers the shark with this computer's keyboard for as long as it's on the page, and shows which
// keys do what. replyRef holds the shark's latest reply, from parseShark.
export default function Keyboard({ send, replyRef }) {
  const [shown, setShown] = useState(new Set()); // the held keys, for lighting them up

  useEffect(() => {
    const held = new Set();
    let steer = "x";
    let queue = "x"; // commands waiting to go out; starts by stopping whatever the gamepad was doing
    let pending = null; // the command waiting for the shark's reply: { number, commands, since }
    let number = Date.now() % 100000;
    let lastSend = 0;

    // Sends go over UDP, where a packet can get lost, so repeat each command until the shark replies
    function update() {
      const now = Date.now();
      if (pending && replyRef.current?.ack === pending.number) {
        if (/[[\]]/.test(pending.commands))
          console.log(`Right push: ${replyRef.current.rightPush}%`);
        pending = null;
      }
      if (pending && now - pending.since > GIVE_UP_MS) {
        // lost the shark: drop the old commands, so all it does on reconnecting is stop
        pending = null;
        queue = "x";
      }
      if (!pending && queue) {
        number += 1;
        pending = { number, commands: queue, since: now };
        queue = "";
        lastSend = 0;
      }
      if (pending && now - lastSend >= RESEND_MS) {
        send(`shark,N${pending.number}:${pending.commands}`);
        lastSend = now;
      } else if (!pending && now - lastSend >= HEARTBEAT_MS) {
        send("shark,?");
        lastSend = now;
      }
    }

    function heldChanged() {
      setShown(new Set(held));
      const next = steering(held);
      if (next !== steer) {
        // a new movement replaces any still waiting to go out; a stop doesn't, so quick taps still count
        if (next !== "x") queue = queue.replace(/[wadx]/g, "");
        queue += next;
      }
      steer = next;
      update();
    }

    function onKeyDown(event) {
      if (event.metaKey || event.ctrlKey || event.altKey) {
        releaseAll(); // a browser shortcut; Macs don't report keys let go while Cmd is down
        return;
      }
      const command = PRESS_KEYS[event.code];
      if (!command && !STEER_KEYS[event.code]) return;
      event.preventDefault(); // no scrolling, and space doesn't click the button
      if (event.repeat) return;
      held.add(event.code);
      if (command) queue += command;
      heldChanged();
    }

    function onKeyUp(event) {
      if (held.delete(event.code)) heldChanged();
    }

    // when the window loses focus we'd never hear the keys being let go
    function releaseAll() {
      held.clear();
      heldChanged();
    }

    window.addEventListener("keydown", onKeyDown);
    window.addEventListener("keyup", onKeyUp);
    window.addEventListener("blur", releaseAll);
    const timer = setInterval(update, 20);
    return () => {
      window.removeEventListener("keydown", onKeyDown);
      window.removeEventListener("keyup", onKeyUp);
      window.removeEventListener("blur", releaseAll);
      clearInterval(timer);
    };
  }, [send, replyRef]);

  return (
    <div className="keyboard">
      {KEYS.map(([codes, labels, action]) => (
        <div key={action}>
          {codes.map((code, i) => (
            <kbd key={code} className={shown.has(code) ? "held" : ""}>
              {labels[i]}
            </kbd>
          ))}
          <span>{action}</span>
        </div>
      ))}
    </div>
  );
}
