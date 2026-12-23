#!/usr/bin/env python3
"""Talk to an Actua board over USB serial (or to the host simulator) and check the core works.

  python tools/actua_probe.py COM16                 ping, hello, read the schema, read every parameter
  python tools/actua_probe.py COM16 --set motor.current_ma=600
  python tools/actua_probe.py COM16 --reboot
  python tools/actua_probe.py COM16 --factory-reset
  python tools/actua_probe.py --sim ./sim_node     talk to the host simulator instead of a board

Needs pyserial (python -m pip install pyserial). It sends no motion commands: nothing here can move a motor.
"""
import argparse
import json
import struct
import subprocess
import sys
import time

PROTO = 1
HOST = 0x00
BROADCAST = 0xFF
T_CMD, T_REPLY = 1, 2
CMD_PING, CMD_HELLO, CMD_SCHEMA, CMD_GET, CMD_SET = 0x0001, 0x0002, 0x0003, 0x0010, 0x0011
STATUS = {0: "ok", 1: "unknown id", 2: "bad length", 3: "out of range", 4: "read-only", 5: "command failed", 6: "bad request"}
FMT = {"u8": "<B", "i8": "<b", "u16": "<H", "i16": "<h", "u32": "<I", "i32": "<i", "f32": "<f", "bool": "<B"}


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data):
    out, idx, code = bytearray([0]), 0, 1
    for b in data:
        if b == 0:
            out[idx] = code
            idx, code = len(out), 1
            out.append(0)
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[idx] = code
                idx, code = len(out), 1
                out.append(0)
    out[idx] = code
    return bytes(out)


def cobs_decode(data):
    out, i = bytearray(), 0
    while i < len(data):
        code = data[i]
        i += 1
        if code == 0 or i + code - 1 > len(data):
            return None
        out += data[i:i + code - 1]
        i += code - 1
        if code != 0xFF and i < len(data):
            out.append(0)
    return bytes(out)


def build(ptype, src, dst, seq, pid, payload=b"", flags=0):
    raw = struct.pack("<BBBBHH", (PROTO << 4) | flags, ptype, src, dst, seq, pid) + payload
    raw += struct.pack("<H", crc16(raw))
    return b"\x00" + cobs_encode(raw) + b"\x00"   # leading 0x00 ends any stray text before the frame


def parse(frame):
    raw = cobs_decode(frame)
    if raw is None or len(raw) < 10 or crc16(raw[:-2]) != struct.unpack("<H", raw[-2:])[0] or raw[0] >> 4 != PROTO:
        return None
    v, t, src, dst, seq, pid = struct.unpack("<BBBBHH", raw[:8])
    return dict(flags=v & 15, type=t, src=src, dst=dst, seq=seq, id=pid, payload=raw[8:-2])


class SerialLink:
    def __init__(self, port):
        import serial
        self.s = serial.Serial(port, 115200, timeout=0.05)
        self.s.reset_input_buffer()

    def write(self, b): self.s.write(b); self.s.flush()
    def read(self): return self.s.read(256)
    def close(self): self.s.close()


class SimLink:
    def __init__(self, cmd):
        self.p = subprocess.Popen([cmd], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        import threading, queue  # pipe reads block, so a thread feeds a queue
        self.q = queue.Queue()
        def pump():
            while True:
                b = self.p.stdout.read(1)
                if not b:
                    return
                self.q.put(b)
        threading.Thread(target=pump, daemon=True).start()

    def write(self, b): self.p.stdin.write(b); self.p.stdin.flush()
    def read(self):
        out = bytearray()
        end = time.time() + 0.05
        while time.time() < end:
            try: out += self.q.get(timeout=0.01)
            except Exception: pass
        return bytes(out)
    def close(self): self.p.kill()


class Probe:
    def __init__(self, link):
        self.link, self.seq, self.buf, self.node = link, 0, bytearray(), BROADCAST

    def request(self, pid, payload=b"", timeout=1.5):
        self.seq = (self.seq + 1) & 0xFFFF
        self.link.write(build(T_CMD, HOST, self.node, self.seq, pid, payload))
        end = time.time() + timeout
        while time.time() < end:
            self.buf += self.link.read()
            while b"\x00" in self.buf:
                frame, _, rest = bytes(self.buf).partition(b"\x00")
                self.buf = bytearray(rest)
                if not frame:
                    continue
                p = parse(frame)
                if p and p["type"] == T_REPLY and p["seq"] == self.seq:
                    return p
        raise TimeoutError(f"no reply to command 0x{pid:04X} within {timeout} s")

    def ok(self, pid, payload=b""):
        p = self.request(pid, payload)
        st = p["payload"][0]
        if st:
            raise RuntimeError(f"command 0x{pid:04X} failed: {STATUS.get(st, st)}")
        return p


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port", nargs="?")
    ap.add_argument("--sim")
    ap.add_argument("--set", metavar="NAME=VALUE")
    ap.add_argument("--reboot", action="store_true")
    ap.add_argument("--factory-reset", action="store_true")
    a = ap.parse_args()
    if not a.port and not a.sim:
        ap.error("give a serial port or --sim")
    link = SimLink(a.sim) if a.sim else SerialLink(a.port)
    pr = Probe(link)
    fails = 0

    def check(name, cond, detail=""):
        nonlocal fails
        print(("PASS  " if cond else "FAIL  ") + name + (f"  ({detail})" if detail else ""))
        fails += 0 if cond else 1

    try:
        t0 = time.time()
        r = pr.ok(CMD_PING, b"actua")
        rtt = (time.time() - t0) * 1000
        pr.node = r["src"]
        check("ping (broadcast) answered, payload echoed", r["payload"][1:] == b"actua", f"node {pr.node}, {rtt:.0f} ms")
        r = pr.ok(CMD_HELLO)
        proto, node, fw = r["payload"][1], r["payload"][2], r["payload"][3:].decode()
        check("hello", proto == PROTO and node == pr.node, f"proto {proto}, node {node}, firmware {fw}")

        raw, off, total = b"", 0, None
        while total is None or off < total:
            r = pr.ok(CMD_SCHEMA, struct.pack("<H", off))
            total = r["payload"][1] | (r["payload"][2] << 8)
            chunk = r["payload"][3:]
            if not chunk:
                break
            raw += chunk
            off += len(chunk)
        try:
            schema = json.loads(raw.decode())
            check("schema is valid JSON", True, f"{total} bytes, {len(schema['params'])} params, {len(schema['cmds'])} commands")
        except Exception as e:
            check("schema is valid JSON", False, str(e))
            return 1
        by = {p["name"]: p for p in schema["params"]}

        def get(p):
            r = pr.ok(CMD_GET, struct.pack("<H", p["id"]))
            return struct.unpack(FMT[p["type"]], r["payload"][1:])[0]

        for p in schema["params"]:
            print(f"      {p['name']:20s} = {get(p)} {p.get('unit', '')}")

        if a.set:
            name, _, val = a.set.partition("=")
            p = by[name]
            v = float(val) if p["type"] == "f32" else int(val)
            pr.ok(CMD_SET, struct.pack("<H", p["id"]) + struct.pack(FMT[p["type"]], v))
            if name == "device.node_id":
                pr.node = v  # the board answers to its new address straight away
            check(f"set {name}={val} and read back", get(p) == v, f"now {get(p)}")
        # a bad value must be refused by the board, not stored
        if "demo.value" in by:
            r = pr.request(CMD_SET, struct.pack("<H", by["demo.value"]["id"]) + struct.pack("<H", 5000))
            check("out-of-range write is refused", r["payload"][0] == 3)
        if "device.uptime_s" in by:
            r = pr.request(CMD_SET, struct.pack("<H", by["device.uptime_s"]["id"]) + struct.pack("<I", 1))
            check("read-only write is refused", r["payload"][0] == 4)
        if a.factory_reset:
            r = pr.ok(0x0101)
            print(f"      factory reset: {r['payload'][1]} saved values erased, board restarts")
        if a.reboot:
            pr.ok(0x0100)
            print("      reboot sent")
    except (TimeoutError, RuntimeError) as e:
        print("FAIL  " + str(e))
        return 1
    finally:
        link.close()
    print("all checks passed" if not fails else f"{fails} check(s) failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
