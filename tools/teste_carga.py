"""Teste de carga da ponte: o PC faz os dois papéis, dispositivo (porta serial) e cliente (WebSocket).

Requisitos: WiFi do PC na rede do ESP32, porta SPP de entrada livre e pyserial (o Python do
PlatformIO já tem). O ESP32 precisa conhecer o PC, ou use --address para conectar.
"""
import argparse
import base64
import json
import os
import select
import socket
import ssl
import struct
import sys
import time
from pathlib import Path

import serial

HOST = "192.168.4.1"
CA = Path(__file__).resolve().parent.parent / "firmware" / "certs" / "ca.crt"


class WebSocket:
    """Cliente mínimo, só com a biblioteca padrão."""

    def __init__(self):
        context = ssl.create_default_context(cafile=str(CA))
        raw = socket.create_connection((HOST, 443), timeout=10)
        self.sock = context.wrap_socket(raw, server_hostname=HOST)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall((f"GET /ws HTTP/1.1\r\nHost: {HOST}\r\nUpgrade: websocket\r\n"
                           f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\n"
                           "Sec-WebSocket-Version: 13\r\n\r\n").encode())
        response = b""
        while b"\r\n\r\n" not in response:
            chunk = self.sock.recv(1)
            if not chunk:
                raise ConnectionError("o ESP32 fechou durante o handshake")
            response += chunk
        if b" 101 " not in response.split(b"\r\n")[0]:
            raise ConnectionError(response.decode(errors="replace"))
        self.buffer = bytearray()

    def send(self, opcode, payload):
        mask = os.urandom(4)
        length = len(payload)
        header = bytes([0x80 | opcode])
        header += bytes([0x80 | length]) if length < 126 else bytes([0x80 | 126]) + struct.pack(">H", length)
        self.sock.sendall(header + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))

    def command(self, **message):
        self.send(1, json.dumps(message).encode())

    def receive(self, wait=0.0):
        """Devolve os quadros já disponíveis como (opcode, payload)."""
        if self.sock.pending() or select.select([self.sock], [], [], wait)[0]:
            chunk = self.sock.recv(16384)
            if not chunk:
                raise ConnectionError("WebSocket fechado")
            self.buffer += chunk
            while self.sock.pending():
                self.buffer += self.sock.recv(16384)
        frames = []
        while len(self.buffer) >= 2:
            opcode, length, start = self.buffer[0] & 0x0F, self.buffer[1] & 0x7F, 2
            if length == 126:
                if len(self.buffer) < 4:
                    break
                length, start = struct.unpack(">H", self.buffer[2:4])[0], 4
            if len(self.buffer) < start + length:
                break
            payload = bytes(self.buffer[start:start + length])
            del self.buffer[:start + length]
            if opcode == 8:
                raise ConnectionError(f"WebSocket fechado: {payload[:2].hex()}")
            if opcode == 9:
                self.send(10, payload)
                continue
            frames.append((opcode, payload))
        return frames


def pattern(offset, size):
    return bytes((offset + i) % 251 for i in range(size))


def run(ws, port, direction, total, rate, packet):
    """Envia total bytes a rate bytes/s em um sentido e confere o que chega."""
    received, wrong, errors, sent = 0, 0, [], 0
    start = time.monotonic()
    last_data = start
    mark = start + 5
    while received < total and time.monotonic() - last_data < 5:
        if time.monotonic() >= mark:
            print(f"   {mark - start:3.0f} s: enviados {sent}, recebidos {received}", flush=True)
            mark += 5
        # Envia tudo o que já venceu: a espera do select no Windows passa de 1 ms.
        for _ in range(64):
            if sent >= total or sent > (time.monotonic() - start) * rate:
                break
            chunk = pattern(sent, min(packet, total - sent))
            if direction == "up":
                port.write(chunk)
            else:
                ws.send(2, chunk)
            sent += len(chunk)
            last_data = time.monotonic()
        data = bytearray()
        for opcode, payload in ws.receive(0.001):
            if opcode == 2 and direction == "up":
                data += payload
            elif opcode == 1:
                message = json.loads(payload)
                if message["type"] == "error":
                    errors.append(message["code"])
                elif message["type"] == "state" and message["state"] != "connected":
                    raise ConnectionError(f"Bluetooth saiu de connected: {message['state']}")
        if port.in_waiting:
            chunk = port.read(port.in_waiting)
            if direction == "down":
                data += chunk
        if data:
            wrong += sum(a != b for a, b in zip(data, pattern(received, len(data))))
            received += len(data)
            last_data = time.monotonic()
    seconds = last_data - start
    ok = received == total and not wrong and not errors
    name = "dispositivo -> cliente" if direction == "up" else "cliente -> dispositivo"
    print(f"{name}: {received}/{total} bytes em {seconds:.1f} s "
          f"({received / max(seconds, 0.001) / 1000:.1f} KB/s), diferentes: {wrong}, "
          f"erros: {sorted(set(errors)) or 'nenhum'} -> {'OK' if ok else 'FALHOU'}")
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="COM23", help="porta SPP de entrada do PC")
    parser.add_argument("--address", help="endereço Bluetooth do PC, se o ESP32 ainda não o conhece")
    parser.add_argument("--seconds", type=int, default=20, help="duração de cada sentido")
    parser.add_argument("--rate", type=int, default=11520, help="bytes por segundo (115200 baud)")
    parser.add_argument("--packet", type=int, default=20, help="tamanho de cada escrita")
    parser.add_argument("--direction", choices=["up", "down", "both"], default="both",
                        help="up: dispositivo -> cliente; down: cliente -> dispositivo")
    args = parser.parse_args()

    port = serial.Serial(args.port, 115200, timeout=0, write_timeout=5)
    ws = WebSocket()
    state, asked, deadline = None, False, time.monotonic() + 45
    while state != "connected":
        if time.monotonic() > deadline:
            sys.exit(f"o Bluetooth não conectou (estado: {state})")
        for opcode, payload in ws.receive(0.2):
            if opcode == 1:
                message = json.loads(payload)
                print("  ", payload.decode())
                state = message.get("state", state)
        if state == "idle" and args.address and not asked:
            ws.command(type="connect", address=args.address)
            asked = True

    time.sleep(1)
    port.reset_input_buffer()
    total = args.seconds * args.rate
    directions = ["up", "down"] if args.direction == "both" else [args.direction]
    results = [run(ws, port, direction, total, args.rate, args.packet) for direction in directions]
    port.close()
    sys.exit(0 if all(results) else 1)


if __name__ == "__main__":
    main()
