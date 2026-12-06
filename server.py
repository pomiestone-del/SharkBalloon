# stream_server.py
import socket, time

PORT = 8000

with socket.create_server(("0.0.0.0", PORT)) as srv:
    print(f"Listening on port {PORT}")
    while True:
        conn, addr = srv.accept()
        print("Arduino connected from", addr)
        conn.settimeout(5)
        with conn:
            n = 0
            try:
                while True:
                    msg = f"{n},{time.time():.2f}\n"   # one message per line
                    conn.sendall(msg.encode())
                    n += 1
                    time.sleep(0.1)                     # 10 messages/sec
            except OSError:
                print("Arduino disconnected, waiting for reconnect")
