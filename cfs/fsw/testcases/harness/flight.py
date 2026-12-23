"""Boot cFS, command it over UDP and compare what it sends back.

Shared by the depth suites (suite.py) and the case tools (../gen/flightkit.py). A case is a list
of steps; each step sends one packet to ci_lab and lists the records the reference answered:

    {"send": "<hex>", "note": "...", "expect": [["CFE_ES", "3/2 No-op command: ..."], ...]}
    {"send": ..., "file": "/cf/x.bin", "expect": [...], "content": "<masked hex>"}
    {"send": ..., "restart": <exit status>, ...}   cFS must exit; it is then started again

A record is [stream, value]: an event ("<app>", "<id>/<type> <text>") or a telemetry packet
("<name>", masked hex). The records of a step are compared as a set, because cFS services are
separate threads, some with a background task; the order of steps is enforced, since a step is
over only when its expected records have arrived. There are no fixed sleeps. Boots run side by side: core-cpu1 -C N listens on UDP 1234+N-1 and sends to 2234+N-1.
"""
import ctypes
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import time
from collections import Counter
from pathlib import Path

CMD, TLM, EVENT = 0x1800, 0x0800, 0x0808
PACKETS = {0x800: "ES_HK", 0x801: "EVS_HK", 0x803: "SB_HK", 0x804: "TBL_HK", 0x805: "TIME_HK", 0x806: "TIME_DIAG",
           0x80A: "SB_STATS", 0x80B: "ES_APP", 0x80C: "TBL_REG", 0x80D: "SB_ALLSUBS", 0x80E: "SB_ONESUB",
           0x810: "ES_MEMSTATS", 0x880: "TO_HK", 0x881: "TO_DATA"}
# Bytes that are not behaviour: [start, end) per packet. 6-12 is the header time, in every packet.
MASKS = {
    "ES_HK": [(18, 20)],                     # CFECoreChecksum: a checksum of the machine code
    "TIME_HK": [(20, 22), (24, 32)],         # ClockStateAPI (see tone_flags), MET
    "TBL_HK": [(84, 92)],                    # LastUpdateTime
    # LogFullFlag, MessageSendCounter and LogOverflowCounter count every event, and (68-72) is the
    # count of CFE_TIME, the fifth application: see TIMING_EVENTS. Other applications' counts stay.
    "EVS_HK": [(22, 23), (24, 28), (68, 70), (71, 72)],
    "SB_HK": [(36, 44)],                     # MemInUse, UnmarkedMem: messages in flight
    "ES_APP": [(192, 200), (208, 212)],      # StartAddress, ExecutionCounter
    "TBL_REG": [(32, 72)],                   # buffer and function addresses, update and file times
    # clock readings, tone counters, and the states that follow the tone
    "TIME_DIAG": [(16, 24), (32, 48), (50, 92), (94, 96), (100, 102), (128, 196)],
    # memory and buffers in use now and at peak; the pipe list, whose order varies
    "SB_STATS": [(40, 48), (64, 72), (76, 460)],
}
TEXT_MASKS = [(re.compile(r"cFE chksm \d+"), "cFE chksm *"),
              # The lab apps create their pipes at the same time, so which gets which ID varies.
              (re.compile(r"\b((?:on pipe|on PipeId|Deleted:id) )\d+"), r"\1*")]
# Events that depend on how busy the machine is: TIME missing its one-hertz tone and flying without
# it for a while, and SB dropping that tick for an app that is shutting down.
TIMING_EVENTS = re.compile(r"CFE_TIME 2[01]/2 |CFE_SB 17/3 Msg Limit Err,MsgId 0x1811,")
# Files start with a 64-byte cFE header: processor ID (16-20) and creation time (24-32).
FILE_MASK = [(16, 20), (24, 32)]


def command(topic, code=0, payload=b"", *, mid=None, length=None, checksum=None):
    """A CCSDS command packet with cFE's secondary header (function code, XOR checksum)."""
    head = struct.pack(">HHH", CMD | topic if mid is None else mid, 0xC000, (len(payload) + 1) if length is None else length)
    packet = bytearray(head + bytes([code, 0]) + payload)
    value = 0xFF
    for byte in packet:
        value ^= byte
    packet[7] = value if checksum is None else checksum
    return bytes(packet)


def text(value, size):
    return value.encode().ljust(size, b"\0")


ENABLE = command(0x80, 6, text("127.0.0.1", 16))


def masked(data, spans):
    data = bytearray(data)
    for start, end in spans:
        data[start:end] = bytes(len(data[start:end]))
    return bytes(data).hex()


def tone_flags(data, at):
    """Clear FLYING, SRVFLY and GDTONE in the clock state flags: they follow the one-hertz tone."""
    flags = struct.unpack_from("<H", data, at)[0] & ~0x4820
    return data[:at] + struct.pack("<H", flags) + data[at + 2:]


def records(data, tables_loaded=True):
    """The records of one datagram."""
    mid = struct.unpack(">H", data[:2])[0]
    if mid == EVENT and len(data) >= 48:
        app = data[16:36].split(b"\0")[0].decode("latin1")
        event, kind, craft = struct.unpack("<HHI", data[36:44])
        words = data[48:].split(b"\0")[0].decode("latin1")
        for pattern, value in TEXT_MASKS:
            words = pattern.sub(value, words)
        value = f"{event}/{kind} {words}" + ("" if craft == 0x42 else f" [spacecraft {craft:#x}]")
        return [] if TIMING_EVENTS.match(f"{app} {value}") else [[app, value]]
    name = PACKETS.get(mid, f"{mid:#06x}")
    if name == "SB_ALLSUBS":  # up to 20 entries: message ID, QoS, pipe ID; their order varies
        entries = [data[at:at + 8] for at in range(28, 28 + 12 * min(20, struct.unpack("<I", data[24:28])[0]), 12)]
        return [[name, masked(data[:28], [(6, 12)])]] + [["SUBSCRIPTION", e.hex()] for e in entries]
    if name == "TIME_DIAG" and len(data) > 106:
        data = tone_flags(data, 104)
    elif name == "TIME_HK" and len(data) > 20:
        data = tone_flags(data, 18)
    spans = [(6, 12)] + MASKS.get(name, [])
    if name == "TBL_HK" and not tables_loaded:   # which lab app loaded its table last at startup
        spans += [(92, 196), (260, 300)]
    return [[name, masked(data, spans)]]


def clean(pid, memory=True):
    """Remove the message queues (and shared memory) a dead cFS left; they count against a user limit."""
    for queue in Path("/dev/mqueue").glob(f"{pid}.*"):
        queue.unlink(missing_ok=True)
    if memory:
        libc = ctypes.CDLL(None, use_errno=True)
        for line in Path("/proc/sysvipc/shm").read_text().splitlines()[1:]:
            fields = line.split()
            if fields[4] == str(pid):   # cpid: the process that created the segment
                libc.shmctl(int(fields[1]), 0, None)   # IPC_RMID


class Flight:
    """One cFS instance in its own directory."""

    def __init__(self, tree, work, processor=1):
        self.dir, self.processor = Path(work), processor
        # Only cf/ is copied. Copying the program as well could fail to start it ("text file busy")
        # when another thread starts a process while the copy is being written.
        self.program = str(Path(tree).resolve() / "core-cpu1")
        shutil.copytree(Path(tree) / "cf", self.dir / "cf")
        self.log = Path(work) / "console"
        self.rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.rx.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.rx.bind(("127.0.0.1", 2233 + processor))
        self.tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.process, self.pids, self.tables_loaded = None, [], False

    def start(self, *args, limit=30):
        """Start cFS and wait until it is operational, synchronized to its tone, and downlinking."""
        self.offset = self.log.stat().st_size if self.log.exists() else 0
        with open(self.log, "ab") as log:
            self.process = subprocess.Popen([self.program, "-C", str(self.processor), *args], cwd=self.dir, stdin=subprocess.DEVNULL,
                                            stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        self.pids.append(self.process.pid)
        end = time.monotonic() + limit
        for mark in (b"CFE_ES_Main entering OPERATIONAL state", b"CI_LAB listening", b"messages from the table", b"Stop FLYWHEEL"):
            while mark not in self.console():
                if self.process.poll() is not None:
                    last = self.console().decode(errors="replace").strip().splitlines()[-6:]
                    return f"cFS exited with status {self.process.returncode} while starting: {' / '.join(last)}"
                if time.monotonic() > end:
                    return f"cFS did not print {mark.decode()!r} within {limit} s"
                time.sleep(0.02)
        self.send(ENABLE)
        if not self.collect(lambda seen: any(r[0] == "TO_LAB" for r in seen), 10):
            return "TO_LAB did not enable telemetry"
        return None

    def console(self):
        with open(self.log, "rb") as log:
            log.seek(self.offset)
            return log.read()

    def send(self, packet):
        self.tx.sendto(packet, ("127.0.0.1", 1233 + self.processor))

    def collect(self, done, limit):
        """Receive until done(records) or limit seconds; return the records."""
        seen, end = [], time.monotonic() + limit
        while not done(seen):
            left = end - time.monotonic()
            if left <= 0:
                break
            self.rx.settimeout(left)
            try:
                seen += records(self.rx.recv(65536), self.tables_loaded)
            except socket.timeout:
                break
        return seen

    def read(self, path):
        """A file cFS wrote, masked; None if it is missing."""
        target = self.dir / path.lstrip("/")
        return target.read_bytes() if target.is_file() else None

    def stop(self):
        if self.process and self.process.poll() is None:
            os.killpg(self.process.pid, signal.SIGKILL)
        if self.process:
            self.process.wait()
        for pid in self.pids:
            clean(pid)
        self.rx.close()
        self.tx.close()


def streams(records):
    out = {}
    for stream, value in records:
        out.setdefault(stream, []).append(value)
    return {s: sorted(v) for s, v in out.items()}


def file_content(data, stride=0, repeat=()):
    """Masked hex of a cFE file. With stride, its records are masked at repeat and sorted."""
    if data is None:
        return None
    head, body = masked(data[:64], FILE_MASK), data[64:]
    if not stride:
        return head + body.hex()
    return head + "".join(sorted(masked(body[at:at + stride], repeat) for at in range(0, len(body), stride)))


def difference(expected, seen):
    """The first difference between two record lists, each stream compared as a set; None if equal."""
    want, got = streams(expected), streams(seen)
    for stream in sorted(set(want) | set(got)):
        a, b = want.get(stream, []), got.get(stream, [])
        if a == b:
            continue
        a, b = (list((Counter(p) - Counter(q)).elements()) for p, q in ((a, b), (b, a)))
        x, y = a[0] if a else "nothing", b[0] if b else "nothing"
        if stream in PACKETS.values() and "nothing" not in (x, y):
            p, q = bytes.fromhex(x), bytes.fromhex(y)
            where = [i for i in range(max(len(p), len(q))) if p[i:i + 1] != q[i:i + 1]]
            return f"{stream} packet: bytes {where[:12]} differ (expected {[p[i:i + 1].hex() for i in where[:12]]}, got {[q[i:i + 1].hex() for i in where[:12]]})"
        return f"{stream}: expected {x[:160]!r}, got {y[:160]!r}"
    return None


def run_case(case, tree, work, processor=1, *, freeze=False, wait=20.0, settle=2.5, tail=0.7):
    """Run a case. Judging returns None or the first difference; freezing fills in the answers
    (each step then waits for `settle` (or its own "quiet") silent seconds instead of known records)."""
    flight = Flight(tree, work, processor)
    expected, seen = [], []
    try:
        problem = flight.start("-R", "PO")
        if problem:
            return problem
        for number, step in enumerate(case["steps"]):
            flight.tables_loaded |= step.get("loads_table", False)
            flight.send(bytes.fromhex(step["send"]))
            if freeze:
                got, quiet = [], step.pop("quiet", settle)
                while True:
                    more = flight.collect(lambda s: bool(s), quiet)
                    if not more:
                        break
                    got += more
                step["expect"] = sorted(got)
            else:
                want = streams(expected + step["expect"])
                have = streams(seen)

                def arrived(new):
                    now = streams(new)
                    return all(len(have.get(s, [])) + len(now.get(s, [])) >= len(v) for s, v in want.items())
                got = flight.collect(arrived, wait)
            expected += step["expect"]
            seen += got
            if not freeze:
                problem = difference(expected, seen)
                if problem:
                    return f"step {number} ({step['note']}): {problem}"
            if "restart" in step:
                try:
                    status = flight.process.wait(20)
                except subprocess.TimeoutExpired:
                    return f"step {number} ({step['note']}): cFS did not exit"
                clean(flight.process.pid, memory=False)   # the next start needs the shared memory
                if freeze:
                    step["restart"] = status
                elif status != step["restart"]:
                    return f"step {number} ({step['note']}): exit status {status}, expected {step['restart']}"
                problem = flight.start(*step.get("args", []))
                if problem:
                    return f"step {number} ({step['note']}): after the restart, {problem}"
            if "file" in step:
                end = time.monotonic() + (0 if freeze else wait)
                while True:   # some files are written by a background task
                    content = file_content(flight.read(step["file"]), step.get("stride", 0), step.get("repeat", ()))
                    if freeze or content == step["content"] or time.monotonic() > end:
                        break
                    time.sleep(0.05)
                if freeze:
                    step["content"] = content
                elif content != step["content"]:
                    return f"step {number} ({step['note']}): {step['file']} is {'missing' if content is None else 'different'}"
        seen += flight.collect(lambda s: False, tail)
        if not freeze:
            problem = difference(expected, seen)
            if problem:
                return f"after the last step: {problem}"
            if flight.process.poll() is not None:
                return f"cFS exited with status {flight.process.returncode}"
        return None
    finally:
        flight.stop()
