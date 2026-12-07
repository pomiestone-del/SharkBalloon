# Bridges the Arduino and the web app:
#   Arduino  <--TCP, port 8000-->  this server  <--WebSocket, port 8001-->  browser(s)
# Every line the Arduino sends is forwarded to every connected browser.
# Run with:  .venv/bin/python server.py
import asyncio, time
from websockets.asyncio.server import serve, broadcast

ARDUINO_PORT = 8000
WS_PORT = 8001
PRINT_ARDUINO_LINES = True  # set False if orientation data floods the terminal

browsers = set()


async def stream_to_arduino(writer):
    """Steady stream of data to the Arduino, one message per line."""
    n = 0
    try:
        while True:
            writer.write(f"{n},{time.time():.2f}\n".encode())
            await asyncio.wait_for(writer.drain(), 5)
            n += 1
            await asyncio.sleep(0.1)  # 10 messages/sec
    except (asyncio.TimeoutError, OSError):
        writer.close()  # ends handle_arduino's read loop too


async def handle_arduino(reader, writer):
    print("Arduino connected from", writer.get_extra_info("peername"))
    sender = asyncio.create_task(stream_to_arduino(writer))
    try:
        while line := await reader.readline():
            text = line.decode(errors="replace").strip()
            if not text:
                continue
            if PRINT_ARDUINO_LINES:
                print("from Arduino:", text)
            broadcast(browsers, text)
    except OSError:
        pass
    finally:
        sender.cancel()
        writer.close()
        print("Arduino disconnected, waiting for reconnect")


async def handle_browser(ws):
    browsers.add(ws)
    print(f"Browser connected ({len(browsers)} open)")
    try:
        await ws.wait_closed()
    finally:
        browsers.discard(ws)
        print(f"Browser disconnected ({len(browsers)} open)")


async def main():
    arduino_server = await asyncio.start_server(handle_arduino, "0.0.0.0", ARDUINO_PORT)
    async with serve(handle_browser, "0.0.0.0", WS_PORT):
        print(f"Waiting for Arduino on port {ARDUINO_PORT}, browsers on port {WS_PORT}")
        await arduino_server.serve_forever()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
