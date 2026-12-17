#!/usr/bin/env python3
"""A tiny stand-in for pict.chat, for trying the DS client without a captcha.

It speaks PictoChat Online's protocol (JSON text frames over a WebSocket, see 3ds/source/chat.c) on plain ws://,
accepts any name, answers a join with a room and a few messages (one of them with a drawing) and logs what the
client sends. melonDS reaches the computer it runs on through that computer's own network address (its
10.0.2.2 does not lead to localhost), so build the ROM with that address:

    make DEFINES='-DDEFAULT_CHAT=\\"ws://192.168.1.20:8765/\\" -DAUTOTEST -DAUTOTEST_MOCK'

and run this first:  python3 nds/tools/mock_server.py   (standard library only)
"""

import asyncio
import base64
import hashlib
import json
import sys

PORT = 8765
GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def frame(text, opcode=1):
    data = text.encode()
    n = len(data)
    head = bytes([0x80 | opcode])
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + n.to_bytes(2, "big")
    else:
        head += bytes([127]) + n.to_bytes(8, "big")
    return head + data


async def read_frame(reader):
    h = await reader.readexactly(2)
    op, masked, n = h[0] & 0x0F, h[1] & 0x80, h[1] & 0x7F
    if n == 126:
        n = int.from_bytes(await reader.readexactly(2), "big")
    elif n == 127:
        n = int.from_bytes(await reader.readexactly(8), "big")
    mask = await reader.readexactly(4) if masked else b""
    data = await reader.readexactly(n)
    if masked:
        data = bytes(b ^ mask[i & 3] for i, b in enumerate(data))
    return op, data


def spiral(cx, cy, turns=2.5, points=60):
    import math

    ops = [{"x": 0, "y": 0, "type": 3}, {"x": cx, "y": cy, "type": 2}]
    for i in range(1, points):
        a = i / points * turns * 2 * math.pi
        r = i / points * 36
        ops.append({"x": round(cx + r * math.cos(a)), "y": round(cy + r * math.sin(a)), "type": 0})
    ops.append({"x": 0, "y": 0, "type": 1})
    return ops


def message(name, color, text=None, drawing=None, lines=1):
    return {
        "type": "sv_receivedMessage",
        "message": {
            "player": {"name": name, "color": color},
            "drawing": drawing or [],
            "lines": lines,
            "textboxes": [{"text": text, "x": 113, "y": 211}] if text else [],
        },
    }


async def handle(reader, writer):
    request = b""
    while b"\r\n\r\n" not in request:
        chunk = await reader.read(4096)
        if not chunk:
            return
        request += chunk
    key = [l.split(b":", 1)[1].strip() for l in request.split(b"\r\n") if l.lower().startswith(b"sec-websocket-key")][0]
    accept = base64.b64encode(hashlib.sha1(key + GUID.encode()).digest()).decode()
    writer.write(
        (
            "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Accept: %s\r\n\r\n" % accept
        ).encode()
    )
    await writer.drain()
    print("client connected", flush=True)
    me = {"name": "?", "color": 0}

    async def send(obj):
        writer.write(frame(obj if isinstance(obj, str) else json.dumps(obj)))
        await writer.drain()

    try:
        while True:
            op, data = await read_frame(reader)
            if op == 8:
                break
            if op != 1:
                continue
            text = data.decode()
            if text in ("handshake", "pong"):
                print("<-", text, flush=True)
                continue
            msg = json.loads(text)
            kind = msg.get("type")
            summary = {
                k: (
                    v
                    if k != "message"
                    else {"textboxes": v.get("textboxes"), "lines": v.get("lines"), "ops": len(v.get("drawing", []))}
                )
                for k, v in msg.items()
            }
            print("<-", json.dumps(summary), flush=True)
            if kind == "cl_verifyName":
                me = msg["player"]
                await send({"type": "sv_nameVerified", "player": me})
                await send({"type": "sv_roomIds", "count": [3, 0, 16, 1]})
            elif kind == "cl_joinRoom":
                await send({"type": "sv_roomData", "id": msg.get("id", "room_a"), "private": False})
                await send({"type": "sv_playerJoined", "player": {"name": "Alice", "color": 0xFB0018}})
                await send(message("Alice", 0xFB0018, "Hello from the mock!"))
                await send(message("Bob", 0x0059F3, "Here is a spiral", spiral(190, 250), 5))
                await send({"type": "sv_playerLeft", "player": {"name": "Alice", "color": 0xFB0018}})
    except (asyncio.IncompleteReadError, ConnectionError):
        pass
    print("client gone", flush=True)
    writer.close()


async def main():
    server = await asyncio.start_server(handle, "0.0.0.0", PORT)
    print("mock pict.chat on ws://0.0.0.0:%d/" % PORT, flush=True)
    async with server:
        await server.serve_forever()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        sys.exit(0)
