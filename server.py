# Bridges the Arduino and the web app:
#   Arduino  --UDP, port 8000-->  this server  <--WebSocket, port 8001-->  browser(s)
# Every line the Arduino sends is forwarded to every connected browser.
# UDP rather than TCP so a lost packet is just skipped instead of holding up every
# message behind it (which made the shark freeze for 1-2 s).
# Run with:  .venv/bin/python server.py
import asyncio
from websockets.asyncio.server import serve, broadcast

ARDUINO_PORT = 8000
WS_PORT = 8001
PRINT_ARDUINO_LINES = True  # set False if orientation data floods the terminal

browsers = set()


class ArduinoProtocol(asyncio.DatagramProtocol):
    """Receives the Arduino's UDP packets; each one holds one line."""

    def __init__(self):
        self.addr = None  # where the Arduino's packets come from

    def datagram_received(self, data, addr):
        if addr != self.addr:
            print("Arduino sending from", addr)
            self.addr = addr
        for line in data.decode(errors="replace").splitlines():
            text = line.strip()
            if not text:
                continue
            if PRINT_ARDUINO_LINES:
                print("from Arduino:", text)
            broadcast(browsers, text)


async def handle_browser(ws):
    browsers.add(ws)
    print(f"Browser connected ({len(browsers)} open)")
    try:
        await ws.wait_closed()
    finally:
        browsers.discard(ws)
        print(f"Browser disconnected ({len(browsers)} open)")


async def main():
    loop = asyncio.get_running_loop()
    transport, _ = await loop.create_datagram_endpoint(
        ArduinoProtocol, local_addr=("0.0.0.0", ARDUINO_PORT)
    )
    try:
        async with serve(handle_browser, "0.0.0.0", WS_PORT):
            print(f"Waiting for Arduino on UDP port {ARDUINO_PORT}, browsers on port {WS_PORT}")
            await asyncio.Future()  # run until Ctrl+C
    finally:
        transport.close()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
