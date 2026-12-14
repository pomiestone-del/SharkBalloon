"""
Shark gamepad control: read the gamepad -> server.py -> the Nano 33 IoT (full_anchor) over Wi-Fi

Run server.py first, then on the same machine:
       .venv/bin/python shark_gamepad.py
server.py relays the commands over the Nano's own UDP link, so the Nano's IP isn't needed.

Buttons (Xbox layout):
  Left stick  up = forward   left / right = turn   release = stop (tail recenters)
  D-pad       up = head up   down = head down
  A = weight back to center   B = emergency stop
  LB / RB = tail power -10 / +10
  Ctrl+C to quit (sends an emergency stop on exit)

The script keeps sending heartbeats; if it closes or the link drops for 1.5 s, the Nano stops swimming.
"No link" means no reply: check that server.py is running and the Nano has connected to it.
"""
import os
import queue
import socket
import sys
import threading
import time

os.environ["PYGAME_HIDE_SUPPORT_PROMPT"] = "1"
os.environ["SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"] = "1"   # read the gamepad even with no window / window not focused
import pygame
from pygame._sdl2 import controller

SERVER = ("127.0.0.1", 8003)   # server.py's gamepad port
DEADZONE = 0.5           # stick must be pushed past halfway
MODES = {0: "Stop", 1: "Forward", 2: "Left", 3: "Right"}

# ---------------- Network: UDP to server.py, send/receive on a background thread ----------------
# Heartbeat "?" every HEARTBEAT_S; commands carry a sequence number "N<seq>:<letters>".
# Without an ack from the Nano (a=<seq> in its reply) a command is resent every RESEND_S; the Nano runs each seq only once.
RESEND_S = 0.08
HEARTBEAT_S = 0.3        # heartbeat interval: the Nano stops after 1.5 s of silence, so 0.3 s is plenty; sending more often makes the Wi-Fi module draw more power

cmd_q: "queue.Queue[str]" = queue.Queue()
state = {}
last_reply = 0.0
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.settimeout(0.02)


def link_ok() -> bool:
    return time.time() - last_reply < 1.0


def net_worker():
    global state, last_reply
    seq = int(time.time()) % 100000          # new starting point each run so it doesn't collide with last run's numbers
    pending = None                            # (seq, cmds) waiting for an ack
    pending_since = 0.0
    last_send = 0.0
    while True:
        now = time.time()
        if pending is None and not cmd_q.empty():
            cmds = ""
            while not cmd_q.empty():          # merge queued commands into one packet
                cmds += cmd_q.get()
            seq += 1
            pending = (seq, cmds)
            pending_since = now
            last_send = 0.0
        if pending and now - pending_since > 1.0:   # no ack for 1 s (link down): give up so a stale command doesn't run after reconnecting
            pending = None
        try:
            if pending and now - last_send >= RESEND_S:
                sock.sendto(f"N{pending[0]}:{pending[1]}".encode(), SERVER)
                last_send = now
            elif not pending and now - last_send >= HEARTBEAT_S:
                sock.sendto(b"?", SERVER)
                last_send = now
        except OSError:
            pass
        try:
            data, _ = sock.recvfrom(256)
            st = dict(kv.split("=", 1) for kv in data.decode().strip().split(",") if "=" in kv)
            state = st
            last_reply = time.time()
            if pending and st.get("a") == str(pending[0]):
                pending = None                # ack received
        except (socket.timeout, OSError, ValueError):
            pass


def send(c: str):
    cmd_q.put(c)


def send_now(c: str):
    """Used on exit: fire several emergency stops directly"""
    for i in range(5):
        try:
            sock.sendto(f"N{int(time.time()*1000) % 1000000000}:{c}".encode(), SERVER)
        except OSError:
            pass
        time.sleep(0.03)


# ---------------- Gamepad ----------------
def open_pad():
    controller.init()
    for i in range(controller.get_count()):
        if controller.is_controller(i):
            return controller.Controller(i)
    return None


def axis(pad, a):
    return pad.get_axis(a) / 32767.0


def main():
    pygame.init()
    pad = open_pad()
    if pad is None:
        print("No gamepad found. Connect it (Bluetooth or USB) and run again.")
        return
    print(f"Gamepad: {pad.name}")
    print(f"Sending to server.py at {SERVER[0]}:{SERVER[1]}   Ctrl+C to quit\n")

    threading.Thread(target=net_worker, daemon=True).start()

    B = pygame
    edge_buttons = {                           # sent once on press
        B.CONTROLLER_BUTTON_DPAD_UP: "u",
        B.CONTROLLER_BUTTON_DPAD_DOWN: "j",
        B.CONTROLLER_BUTTON_A: "0",
        B.CONTROLLER_BUTTON_B: "s",
        B.CONTROLLER_BUTTON_LEFTSHOULDER: "-",
        B.CONTROLLER_BUTTON_RIGHTSHOULDER: "+",
    }
    prev = {b: False for b in edge_buttons}
    stick_intent = "x"
    last_print = 0.0
    last_uptime = None
    was_ok = None

    try:
        while True:
            pygame.event.pump()
            if not pad.attached():
                print("\nGamepad disconnected, E-stop. Reconnect it and run again.")
                send_now("s")
                return

            # left stick: turning first, then forward; released = stop
            x = axis(pad, B.CONTROLLER_AXIS_LEFTX)
            y = axis(pad, B.CONTROLLER_AXIS_LEFTY)
            if abs(x) > DEADZONE:
                intent = "a" if x < 0 else "d"
            elif y < -DEADZONE:
                intent = "w"
            else:
                intent = "x"
            if intent != stick_intent:
                send(intent)
                stick_intent = intent

            for b, c in edge_buttons.items():
                down = bool(pad.get_button(b))
                if down and not prev[b]:
                    send(c)
                prev[b] = down

            now = time.time()
            # uptime went down = Nano rebooted; rc is the reset cause (BOD33/BOD12 = supply voltage dropped too low)
            u = state.get("u")
            if u is not None and u.isdigit():
                if last_uptime is not None and int(u) < last_uptime:
                    rc = state.get("rc", "?")
                    hint = " (brownout - low power!)" if rc.startswith("BOD") else ""
                    print(f"\n[{time.strftime('%H:%M:%S')}] Nano rebooted, cause {rc}{hint}")
                last_uptime = int(u)
            ok = link_ok()
            if ok != was_ok and was_ok is not None:
                print(f"\n[{time.strftime('%H:%M:%S')}] {'Reconnected' if ok else 'Disconnected'}")
            was_ok = ok
            if now - last_print > 0.2:
                last_print = now
                m = MODES.get(int(state.get("m", -1)), "?")
                line = (f"\r[{'Connected' if ok else 'No link  '}] Mode {m:<7} | "
                        f"Pitch {state.get('pt', '?'):>2} | Tail power {state.get('P', '?'):>3} | Nano uptime {state.get('u', '?')}s   ")
                sys.stdout.write(line)
                sys.stdout.flush()
            time.sleep(0.02)
    except KeyboardInterrupt:
        print("\nExiting, E-stop.")
        send_now("s")


if __name__ == "__main__":
    main()
