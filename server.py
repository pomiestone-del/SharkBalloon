# Bridges the Arduino, the web app, the gamepad script and the camera:
#   Arduino           <--UDP, port 8000-->  this server  <--WebSocket, port 8001-->  browser(s)
#   shark_gamepad.py  <--UDP, port 8003-->  this server  (commands relayed to the Arduino)
#   XIAO camera        --UDP, port 8000-->  this server  (announces its video stream address)
#
# Lines from the Arduino starting "shark," are replies to gamepad commands and go back to the
# gamepad script; every other line is forwarded to every connected browser.
# The camera sends "cam,<stream url>" every few seconds; browsers get the latest one, so the
# web app knows where to load the video from.
# The gamepad's commands go out on the Arduino's own link (to the address its packets come
# from), because eduroam blocks connections to the Arduino that it didn't start itself.
# UDP rather than TCP so a lost packet is just skipped instead of holding up every
# message behind it (which made the shark freeze for 1-2 s).
# Run with:  .venv/bin/python server.py
import asyncio
from websockets.asyncio.server import serve, broadcast

ARDUINO_PORT = 8000
WS_PORT = 8001
GAMEPAD_PORT = 8003      # only reachable from this machine
PRINT_ARDUINO_LINES = True  # set False if orientation data floods the terminal

browsers = set()
camera_line = None  # latest "cam,<url>" from the camera, sent to each browser as it connects


class ArduinoProtocol(asyncio.DatagramProtocol):
    """Receives the Arduino's (and the camera's) UDP packets; each one holds one line."""

    def __init__(self):
        self.addr = None  # where the Arduino's packets come from
        self.transport = None
        self.gamepad = None  # GamepadProtocol, set in main()

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        global camera_line
        lines = [line.strip() for line in data.decode(errors="replace").splitlines()]
        lines = [line for line in lines if line]
        if lines and lines[0].startswith("cam,"):
            # from the camera board, not the Arduino: don't mistake its address for the Arduino's
            if lines[0] != camera_line:
                print("Camera stream at", lines[0][4:])
                camera_line = lines[0]
            broadcast(browsers, camera_line)
            return

        if addr != self.addr:
            print("Arduino sending from", addr)
            self.addr = addr
        for text in lines:
            if text.startswith("shark,"):
                self.gamepad.send(text[len("shark,"):])
                continue
            if PRINT_ARDUINO_LINES:
                print("from Arduino:", text)
            broadcast(browsers, text)

    def send(self, text):
        """Send one line to the Arduino, once it has sent something so we know where it is."""
        if self.addr and self.transport:
            self.transport.sendto((text + "\n").encode(), self.addr)


class GamepadProtocol(asyncio.DatagramProtocol):
    """Receives shark_gamepad.py's packets, relays them to the Arduino, and returns its replies."""

    def __init__(self, arduino):
        self.arduino = arduino
        self.addr = None  # where the gamepad script's packets come from
        self.transport = None

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        if addr != self.addr:
            print("Gamepad script sending from", addr)
            self.addr = addr
        text = data.decode(errors="replace").strip()
        if text:
            self.arduino.send("shark," + text)

    def send(self, text):
        if self.addr and self.transport:
            self.transport.sendto(text.encode(), self.addr)


async def handle_browser(ws):
    browsers.add(ws)
    print(f"Browser connected ({len(browsers)} open)")
    try:
        if camera_line:
            await ws.send(camera_line)
        await ws.wait_closed()
    finally:
        browsers.discard(ws)
        print(f"Browser disconnected ({len(browsers)} open)")


async def main():
    loop = asyncio.get_running_loop()
    arduino = ArduinoProtocol()
    gamepad = GamepadProtocol(arduino)
    arduino.gamepad = gamepad
    arduino_transport, _ = await loop.create_datagram_endpoint(
        lambda: arduino, local_addr=("0.0.0.0", ARDUINO_PORT)
    )
    gamepad_transport, _ = await loop.create_datagram_endpoint(
        lambda: gamepad, local_addr=("127.0.0.1", GAMEPAD_PORT)
    )
    try:
        async with serve(handle_browser, "0.0.0.0", WS_PORT):
            print(
                f"Waiting for Arduino and camera on UDP port {ARDUINO_PORT}, "
                f"browsers on port {WS_PORT}, gamepad script on UDP port {GAMEPAD_PORT}"
            )
            await asyncio.Future()  # run until Ctrl+C
    finally:
        arduino_transport.close()
        gamepad_transport.close()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
