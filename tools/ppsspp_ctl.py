# Cliente minimo del depurador websocket de PPSSPP: pulsa botones y guarda capturas.
import socket, os, base64, json, struct, sys, time
port = int(sys.argv[1]); steps = sys.argv[2:]
s = socket.create_connection(("127.0.0.1", port))
key = base64.b64encode(os.urandom(16)).decode()
s.sendall(("GET /debugger HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
           "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % key).encode())
hdr = b""
while b"\r\n\r\n" not in hdr: hdr += s.recv(1)
def send(obj):
    d = json.dumps(obj).encode(); m = os.urandom(4)
    h = bytes([0x81]) + (bytes([0x80 | len(d)]) if len(d) < 126 else bytes([0x80 | 126]) + struct.pack(">H", len(d)))
    s.sendall(h + m + bytes(b ^ m[i % 4] for i, b in enumerate(d)))
def rx(n):
    b = b""
    while len(b) < n: b += s.recv(n - len(b))
    return b
def recv():
    buf, op = b"", None
    while True:
        b0, b1 = rx(2); n = b1 & 127
        if n == 126: n = struct.unpack(">H", rx(2))[0]
        elif n == 127: n = struct.unpack(">Q", rx(8))[0]
        d = rx(n); code = b0 & 15
        if code in (1, 2): buf, op = d, code
        elif code == 0: buf += d
        else: continue
        if b0 & 0x80 and op == 1: return json.loads(buf)
def wait(ev):
    while True:
        r = recv()
        if r.get("event") in (ev, "error"): return r
for st in steps:
    if st.startswith("shot:"):
        send({"event": "cpu.stepping"}); wait("cpu.stepping"); time.sleep(0.2)
        send({"event": "gpu.buffer.screenshot", "type": "uri"})
        r = wait("gpu.buffer.screenshot")
        send({"event": "cpu.resume"}); wait("cpu.resume")
        if "uri" in r:
            open(st[5:], "wb").write(base64.b64decode(r["uri"].split(",", 1)[1])); print("captura", st[5:])
        else: print(r)
    elif st.startswith("wait:"): time.sleep(float(st[5:]))
    else:
        send({"event": "input.buttons.press", "button": st, "duration": 3}); wait("input.buttons.press"); time.sleep(0.3)
