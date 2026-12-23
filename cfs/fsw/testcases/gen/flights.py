"""The booted-cFS cases. Each function defines one case once; P(public, held-out) supplies the
values that differ between a public case and its held-out twin. generate.py freezes the answers.

A step is one command. "quiet" is how long freezing waits for late answers (default 2.5 s). Success events of the cFE services are DEBUG events, which are off by
default, so most cases first enable all event types for the service they test. A command that is answered
by nothing is followed by a housekeeping request to the same service: without an answer to wait
for, the next service could act first.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "harness"))
from flight import CMD, command, text  # noqa: E402

EVS, SB, TBL, TIME, ES, TO, CI = 1, 3, 4, 5, 6, 0x80, 0x84
HK = {"ES": 8, "EVS": 9, "SB": 11, "TBL": 12, "TIME": 13, "TO_LAB": 0x81}
# The core services create their command pipes one after another, so these IDs are fixed.
PIPES = {"ES": 0x160001, "EVS": 0x160002, "SB": 0x160003, "TBL": 0x160004, "TIME": 0x160005}
HELD_OUT = False
CASES = []


def P(public, held_out):
    return held_out if HELD_OUT else public


def case(function):
    CASES.append(function)
    return function


def do(note, topic, code=0, payload=b"", **extra):
    fields = {k: extra.pop(k) for k in ("mid", "length", "checksum") if k in extra}
    return {"send": command(topic, code, payload, **fields).hex(), "note": note, **extra}


def hk(app, **extra):
    return do(f"{app} housekeeping request", HK[app], **extra)


def debug(*apps):
    """Enable every event type of CFE_EVS, then of apps; CFE_EVS first, so that each step has an answer."""
    for name in ("CFE_EVS", *apps):
        yield do(f"enable every event type of {name}", EVS, 5, text(name, 20) + bytes([0x0F, 0]))


def app(name):
    return text(name, 20)


def path(name):
    return text(name, 64)


def table(name):
    return text(name, 40)


def u16(*values):
    return struct.pack(f"<{len(values)}H", *(v & 0xFFFF for v in values))


def u32(*values):
    return struct.pack(f"<{len(values)}I", *(v & 0xFFFFFFFF for v in values))


SUBS = table("TO_LAB.Subscriptions")
APP_FILE = {"stride": 224, "repeat": [(176, 184), (192, 196)]}   # StartAddress, ExecutionCounter
TASK_FILE = {"stride": 72, "repeat": [(4, 8)]}                   # ExecutionCounter
PIPE_FILE = {"stride": 60, "repeat": [(0, 4), (50, 54)]}         # pipe ID, current and peak depth
ROUTE_FILE = {"stride": 52, "repeat": [(4, 8), (10, 12)]}        # pipe ID, message count
MAP_FILE = {"stride": 8, "repeat": [(4, 8)]}                     # route index


# ---- every service ----

@case
def noop_all():
    """Every service answers a no-op and counts it."""
    steps = [("ES", ES), ("EVS", EVS), ("SB", SB), ("TBL", TBL), ("TIME", TIME), ("TO_LAB", TO)]
    for name, topic in P(steps, steps[::-1]):
        yield do(f"{name} no-op", topic)
    for name in P(["ES", "EVS", "SB", "TBL", "TIME", "TO_LAB"], ["TO_LAB", "TIME", "TBL", "SB", "EVS", "ES"]):
        yield hk(name)


@case
def bad_codes():
    """An unknown function code is reported and counted as an error."""
    for name, topic, code in (("ES", ES, P(99, 77)), ("EVS", EVS, P(66, 101)), ("SB", SB, P(55, 120)),
                              ("TBL", TBL, P(44, 33)), ("TIME", TIME, P(33, 90)), ("TO_LAB", TO, P(22, 60))):
        yield do(f"{name} function code {code}", topic, code)
    for name in ("ES", "EVS", "SB", "TBL", "TIME", "TO_LAB"):
        yield hk(name)


@case
def bad_lengths():
    """A command of the wrong length is refused; its text gives both lengths."""
    for name, topic, code in (("ES", ES, P(8, 18)), ("EVS", EVS, P(2, 7)), ("SB", SB, P(4, 3)), ("TBL", TBL, P(5, 2)), ("TIME", TIME, P(10, 7)), ("TO_LAB", TO, 0)):
        yield do(f"{name} code {code} with {P(3, 5)} payload bytes", topic, code, bytes(range(1, P(4, 6))))
        yield do(f"{name} no-op with {P(2, 7)} payload bytes", topic, 0, bytes(P(2, 7)))
    for name in ("ES", "EVS", "SB", "TBL", "TIME", "TO_LAB"):
        yield hk(name)


@case
def reset_counters():
    """Reset-counters clears the command counters that the next housekeeping packet shows."""
    yield from debug("CFE_ES", "CFE_SB", "CFE_TBL", "CFE_TIME")
    for name, topic in (("ES", ES), ("EVS", EVS), ("SB", SB), ("TBL", TBL), ("TIME", TIME)):
        for _ in range(P(1, 2)):
            yield do(f"{name} no-op", topic)
        yield do(f"{name} unknown code", topic, P(80, 81))
        yield do(f"{name} reset counters", topic, 1)
        yield hk(name)


@case
def uplink_framing():
    """ci_lab passes on a packet only if it is a complete CCSDS command."""
    yield do("ES no-op", ES)
    yield {"send": P("1806c0000001", "1806c00000"), "note": "a truncated header", }
    yield do("length field longer than the datagram", ES, 0, length=P(40, 9))
    yield do("length field shorter than the datagram", P(ES, SB), 0, P(b"abcd", b"0123456"), length=1)
    yield do("wrong checksum", EVS, 0, checksum=P(0x00, 0x5A))
    yield do("a message ID nobody subscribes to", 0, 0, mid=P(0x18F0, 0x18E7))
    yield do("SB no-op", SB)
    yield hk("SB")
    yield hk("ES")


# ---- Executive Services ----

@case
def es_query():
    """Query one application: its record, and an error for an unknown name."""
    yield from debug("CFE_ES")
    for name in P(["CFE_ES", "TO_LAB", "NOSUCHAPP"], ["CFE_TIME", "CI_LAB", "MISSING_APP"]):
        yield do(f"query {name}", ES, 8, app(name))
    yield do("query an empty name", ES, 8, app(""))
    yield hk("ES")


@case
def es_query_files():
    """Query all applications and tasks into files."""
    yield from debug("CFE_ES")
    a, t = P(("/cf/apps.bin", "/cf/tasks.bin"), ("/cf/all_a.dat", "/cf/all_t.dat"))
    yield do("write the application file", ES, 9, path(a), file=a, **APP_FILE)
    yield do("write the task file", ES, 24, path(t), file=t, **TASK_FILE)
    yield do("application file on a missing volume", ES, 9, path(P("/nodir/apps.bin", "/missing/a.dat")))
    yield do("task file on a missing volume", ES, 24, path(P("/nodir/tasks.bin", "/missing/t.dat")))
    yield do("overwrite the application file", ES, 9, path(a), file=a, **APP_FILE)
    yield hk("ES")


@case
def es_apps():
    """Stop, start, restart and reload applications, with the refusals."""
    yield from debug("CFE_ES")
    yield do("restart an unknown application", ES, 6, app(P("NOSUCHAPP", "GHOST")))
    yield do("stop a core application", ES, 5, app(P("CFE_SB", "CFE_TBL")))
    yield do("stop an unknown application", ES, 5, app(P("NOBODY", "NOT_HERE")))
    yield do("reload with a missing file", ES, 7, app("SCH_LAB") + path(P("/cf/none.so", "/cf/absent.so")))
    yield do("start without an entry point", ES, 4, app("NEWAPP") + app("") + path("/cf/x.so") + struct.pack("<QBBH4x", 8192, 0, 0, P(100, 90)))
    yield do("start with an existing name", ES, 4, app("SCH_LAB") + app("SCH_LAB_AppMain") + path("/cf/x.so") + struct.pack("<QBBH4x", P(16384, 32768), 0, 0, 100))
    yield do("start with a bad exception action", ES, 4, app("NEWAPP") + app("Main") + path("/cf/x.so") + struct.pack("<QBBH4x", 8192, P(7, 9), 0, 100))
    yield do("start with a bad priority", ES, 4, app("NEWAPP") + app("Main") + path("/cf/x.so") + struct.pack("<QBBH4x", 8192, 0, 0, P(300, 256)))
    yield do("start from a missing file", ES, 4, app(P("NEWAPP", "OTHER")) + app("Main") + path("/cf/none.so") + struct.pack("<QBBH4x", 8192, 0, 0, 100))
    yield hk("ES")


@case
def es_stop_app():
    """A stopped application leaves the application count and the query."""
    yield from debug("CFE_ES")
    yield do("query SCH_LAB", ES, 8, app("SCH_LAB"))
    yield do("stop SCH_LAB", ES, 5, app("SCH_LAB"), quiet=8)
    yield do("query SCH_LAB again", ES, 8, app("SCH_LAB"))
    yield do("ES no-op", ES)
    yield hk("ES")
    yield do(P("SB no-op", "TBL no-op"), P(SB, TBL))


@case
def es_syslog():
    """System log: mode, clear, write to a file."""
    yield from debug("CFE_ES")
    yield do("overwrite mode", ES, 18, u32(P(0, 1)))
    yield hk("ES")
    yield do("the other mode", ES, 18, u32(P(1, 0)))
    yield do("an unknown mode", ES, 18, u32(P(2, 77)))
    yield do("clear the log", ES, 10)
    yield hk("ES")
    log = P("/cf/sys.log", "/cf/syslog2.txt")
    yield do("write the cleared log", ES, 11, path(log), file=log)
    yield do("write the log on a missing volume", ES, 11, path(P("/nodir/s.log", "/zz/sys.log")))
    yield do("clear the exception and reset log", ES, 12)
    yield do("write the reset log on a missing volume", ES, 13, path(P("/nodir/er.log", "/zz/er.log")))
    yield hk("ES")


@case
def es_perf_masks():
    """Performance filter and trigger masks."""
    yield from debug("CFE_ES")
    yield do("filter mask", ES, 16, u32(P(0, 2), P(0x0000FFFF, 0xF0F0F0F0)))
    yield do("trigger mask", ES, 17, u32(P(1, 3), P(0x12345678, 0x80000001)))
    yield hk("ES")
    yield do("filter mask out of range", ES, 16, u32(P(4, 9), 1))
    yield do("trigger mask out of range", ES, 17, u32(P(99, 4), 1))
    yield do("start with an unknown trigger mode", ES, 14, u32(P(3, 50)))
    yield do("stop writing to a missing volume", ES, 15, path(P("/nodir/p.dat", "/zz/p.dat")))
    yield hk("ES")


@case
def es_reset_limits():
    """Processor-reset count and limit, and Critical Data Store commands."""
    yield from debug("CFE_ES")
    yield do("set the reset limit", ES, 20, u16(P(5, 9)))
    yield do("reset the reset count", ES, 19)
    yield hk("ES")
    yield do("delete an unknown data store", ES, 21, text(P("NOAPP.nostore", "XX.missing"), 40))
    name = P("/cf/cds.bin", "/cf/stores.dat")
    yield do("write the data store registry", ES, 23, path(name), file=name)
    yield do("registry on a missing volume", ES, 23, path(P("/nodir/cds.bin", "/zz/c.dat")))
    yield do("restart with an unknown type", ES, 2, u16(P(7, 12)))
    yield do("pool statistics for a bad handle", ES, 22, app("") + u32(P(0, 12345)))
    yield hk("ES")


@case
def es_processor_reset():
    """A commanded processor reset ends cFS, and the next start knows about it."""
    yield do("ES no-op", ES)
    for index in range(P(1, 2)):
        yield do("processor reset", ES, 2, u16(1), restart=0)
        yield hk("ES")
    yield do("clear nothing, count one command", ES)
    yield hk("ES")


@case
def es_power_on_reset():
    """A commanded power-on reset clears the reset count of an earlier processor reset."""
    if P(0, 1):
        yield do("processor reset", ES, 2, u16(1), restart=0)
        yield hk("ES")
    yield do("reset limit", ES, 20, u16(P(6, 8)))
    yield do("power-on reset", ES, 2, u16(2), restart=0)
    yield hk("ES")
    yield do("EVS no-op", EVS)


# ---- Event Services ----

@case
def evs_types():
    """Turn event types on and off for all applications and for one."""
    yield do("enable debug for every application", EVS, 2, bytes([1, 0]))
    yield do("SB reset counters (a debug event)", SB, 1)
    yield do("disable debug for one application", EVS, 6, app(P("CFE_SB", "CFE_TBL")) + bytes([1, 0]))
    yield do("SB reset counters", SB, 1)
    yield hk("SB")
    yield do("TBL reset counters", TBL, 1)
    yield hk("TBL")
    yield do("disable informational for one application", EVS, 6, app(P("CFE_TIME", "CFE_ES")) + bytes([2, 0]))
    yield do("TIME no-op", TIME)
    yield hk("TIME")
    yield do("ES no-op", ES)
    yield hk("ES")
    yield do("disable debug for every application", EVS, 3, bytes([1, 0]))
    yield hk("EVS")
    yield do("TBL reset counters", TBL, 1)
    yield hk("TBL")
    yield do("a zero mask", EVS, 2, bytes([0, 0]))
    yield do("a mask out of range", EVS, 3, bytes([P(0x1F, 0x3C), 0]))
    yield do("one application, zero mask", EVS, 5, app("CFE_ES") + bytes([0, 0]))
    yield do("one application, unknown", EVS, 6, app(P("NOSUCHAPP", "GHOST")) + bytes([1, 0]))
    yield hk("EVS")


@case
def evs_apps():
    """Turn all events of an application off and on, and reset its counter."""
    yield from debug()
    victim, topic = P(("CFE_SB", SB), ("CFE_TBL", TBL))
    name = victim[4:]
    yield do("no-op, events on", topic)
    yield do("events off", EVS, 8, app(victim))
    yield do("no-op, events off", topic)
    yield hk(name)
    yield hk("EVS")
    yield do("events on", EVS, 7, app(victim))
    yield do("no-op, events on again", topic)
    yield do("reset its event counter", EVS, 9, app(victim))
    yield hk("EVS")
    for code in (7, 8, 9):
        yield do(f"code {code} for an unknown application", EVS, code, app(P("NOSUCHAPP", "GHOST")))
    yield hk("EVS")


@case
def evs_filters():
    """Add, change, use, reset and delete an event filter."""
    yield from debug()
    victim, topic, event = P(("CFE_SB", SB, 28), ("CFE_TBL", TBL, 10))
    name = victim[4:]
    yield do("add a filter: first event only", EVS, 15, app(victim) + u16(event, 0xFFFF))
    yield do("no-op, sent", topic)
    yield do("no-op, filtered", topic)
    yield hk(name)
    yield do("add it again", EVS, 15, app(victim) + u16(event, 0xFFFF))
    yield do("change the filter to one in two", EVS, 10, app(victim) + u16(event, 1))
    yield do("reset the filter count", EVS, 13, app(victim) + u16(event))
    for i in range(P(3, 4)):
        yield do(f"no-op {i}, one in two", topic)
        yield hk(name)
    yield do("reset all its filters", EVS, 14, app(victim))
    yield do("no-op after the reset", topic)
    yield do("delete the filter", EVS, 16, app(victim) + u16(event))
    yield do("no-op, not filtered", topic)
    yield do("delete it again", EVS, 16, app(victim) + u16(event))
    yield do("change a filter that does not exist", EVS, 10, app(victim) + u16(P(999, 500), 1))
    yield do("reset a filter of an unknown application", EVS, 13, app(P("NOSUCHAPP", "GHOST")) + u16(1))
    yield hk("EVS")


@case
def evs_ports_format():
    """Output ports, message format and local log commands."""
    yield from debug()
    yield do("enable ports", EVS, 11, bytes([P(0x03, 0x0C), 0]))
    yield hk("EVS")
    yield do("disable ports", EVS, 12, bytes([P(0x02, 0x0C), 0]))
    yield do("ports out of range", EVS, 11, bytes([P(0x10, 0xFF), 0]))
    yield do("a zero port mask", EVS, 12, bytes([0, 0]))
    yield do("an unknown format", EVS, 4, bytes([P(7, 200), 0]))
    yield do("long format", EVS, 4, bytes([1, 0]))
    yield do("log mode", EVS, 19, bytes([P(1, 0), 0]))
    yield do("an unknown log mode", EVS, 19, bytes([P(9, 200), 0]))
    yield do("write the log on a missing volume", EVS, 18, path(P("/nodir/e.log", "/zz/e.log")))
    yield do("write application data on a missing volume", EVS, 17, path(P("/nodir/a.dat", "/zz/a.dat")))
    yield do("clear the log", EVS, 20)
    yield hk("EVS")


@case
def evs_app_file():
    """The application data file lists each application's filters and event types."""
    yield from debug()
    victim = P("CFE_SB", "CFE_TBL")
    yield do("add a filter", EVS, 15, app(victim) + u16(P(3, 8), P(0xFFF0, 0xFFFE)))
    yield do("turn an event type off", EVS, 6, app(P("CI_LAB", "SCH_LAB")) + bytes([P(2, 4), 0]))
    name = P("/cf/evs.dat", "/cf/events_app.bin")
    yield do("write the file", EVS, 17, path(name), file=name, stride=92, repeat=[(22, 25)])   # event counts
    yield hk("EVS")


# ---- Software Bus ----

@case
def sb_routes():
    """Disable and enable a route; a disabled route does not deliver."""
    yield from debug("CFE_SB", "CFE_ES")
    name = P("/cf/route.dat", "/cf/routes_b.bin")
    yield do("write the routing file", SB, 3, path(name), file=name, **ROUTE_FILE)
    topic, pipe, victim = P((ES, PIPES["ES"], "ES"), (TBL, PIPES["TBL"], "TBL"))
    route = u32(CMD | topic) + u32(pipe) + bytes(4)
    yield do(f"{victim} no-op", topic)
    yield do("disable its command route", SB, 5, route)
    yield do(f"{victim} no-op, not delivered", topic)
    yield do("enable the route", SB, 4, route)
    yield do(f"{victim} no-op, delivered", topic)
    yield do("a message ID out of range", SB, 5, u32(P(0xFFFFFF, 0x7FFFFF)) + u32(pipe) + bytes(4))
    yield do("an unknown pipe", SB, 4, u32(CMD | topic) + u32(P(0x0016001F, 0)) + bytes(4))
    yield do("no such route", SB, 5, u32(P(0x1ABC, 0x1BBB)) + u32(pipe) + bytes(4))
    yield hk("SB")


@case
def sb_files():
    """Pipe, map and routing files."""
    yield from debug("CFE_SB", "CFE_ES")
    pipes, maps, routes = P(("/cf/pipe.dat", "/cf/map.dat", "/cf/rt.dat"), ("/cf/p2.bin", "/cf/m2.bin", "/cf/r2.bin"))
    yield do("write the pipe file", SB, 7, path(pipes), file=pipes, **PIPE_FILE)
    yield do("write the map file", SB, 8, path(maps), file=maps, **MAP_FILE)
    yield do("write the routing file", SB, 3, path(routes), file=routes, **ROUTE_FILE)
    for code in (3, 7, 8):
        yield do(f"code {code} on a missing volume", SB, code, path(P("/nodir/x.dat", "/zz/y.dat")))
    yield hk("SB")


@case
def sb_reports():
    """Statistics and subscription reports."""
    yield from debug("CFE_SB", "CFE_ES")
    yield do("statistics", SB, 2)
    yield do("subscription reporting on", 14, 9)
    yield do("previous subscriptions", 14, 11)
    yield do("reporting command on the main command topic", SB, P(9, 10))
    yield do("subscription reporting off", 14, 10)
    yield do("an unknown reporting code", 14, P(50, 60))
    yield do("a report code with a payload", 14, P(9, 11), P(b"xy", b"xyz"))
    yield hk("SB")


# ---- Table Services ----

@case
def tbl_load():
    """Load, validate and activate a table; its record and the counters change."""
    yield from debug("CFE_TBL")
    yield do("registry entry", TBL, 7, SUBS)
    yield do("activate with nothing loaded", TBL, 5, SUBS)
    yield do("load the file", TBL, 2, path("/cf/to_lab_sub.tbl"))
    yield do("activate before validating", TBL, 5, SUBS)
    yield do("validate the inactive buffer", TBL, 4, u16(0) + SUBS, quiet=4)
    yield do("activate", TBL, 5, SUBS, loads_table=True)
    yield do("registry entry", TBL, 7, SUBS)
    yield do("load again", TBL, 2, path("/cf/to_lab_sub.tbl"))
    if P(0, 1):
        yield do("validate the inactive buffer again", TBL, 4, u16(0) + SUBS, quiet=4)
    yield do("abort the load", TBL, 9, SUBS)
    yield do("abort with nothing loaded", TBL, 9, SUBS)
    yield hk("TBL")


@case
def tbl_errors():
    """Refused loads, dumps, validations and activations."""
    yield from debug("CFE_TBL")
    missing = table(P("TO_LAB.NoTable", "NOAPP.Table"))
    yield do("load a missing file", TBL, 2, path(P("/cf/none.tbl", "/cf/absent.tbl")))
    yield do("load a file that is no table", TBL, 2, path(P("/cf/cfe_es_startup.scr", "/cf/functional.scr")))
    yield do("dump an unknown table", TBL, 3, u16(1) + missing + path("/cf/d.tbl"))
    yield do("validate an unknown table", TBL, 4, u16(1) + missing)
    yield do("activate an unknown table", TBL, 5, missing)
    yield do("registry entry of an unknown table", TBL, 7, missing)
    yield do("delete the data store of a table in use", TBL, 8, table(P("TO_LAB.Subscriptions", "SCH_LAB.Schedule")))
    yield do("delete the data store of an unknown table", TBL, 8, missing)
    yield do("abort a load of an unknown table", TBL, 9, missing)
    yield do("abort with no load", TBL, 9, table(P("SCH_LAB.Schedule", "TO_LAB.Subscriptions")))
    yield do("validate with nothing loaded", TBL, 4, u16(0) + SUBS)
    yield do("dump an unknown buffer", TBL, 3, u16(P(5, 9)) + SUBS + path("/cf/d.tbl"))
    yield hk("TBL")


@case
def tbl_dump():
    """Dump a table to a file, and overwrite it."""
    yield from debug("CFE_TBL")
    name, target = P((SUBS, "/cf/subs.bin"), (table("SCH_LAB.Schedule"), "/cf/sched.bin"))
    # Table Services writes the file when it next handles a housekeeping request.
    yield do("dump the active buffer", TBL, 3, u16(1) + name + path(target))
    yield hk("TBL", file=target)
    yield do("dump again, overwriting", TBL, 3, u16(1) + name + path(target))
    yield hk("TBL", file=target)
    yield do("dump the inactive buffer with none loaded", TBL, 3, u16(0) + name + path(P("/cf/i.bin", "/cf/j.bin")))
    yield do("dump on a missing volume", TBL, 3, u16(1) + name + path(P("/nodir/t.bin", "/zz/t.bin")))
    yield hk("TBL")
    yield do("validate the active buffer", TBL, 4, u16(1) + SUBS, quiet=4)
    yield do("dump the registry on a missing volume", TBL, 6, path(P("/nodir/r.bin", "/zz/r.bin")))
    yield hk("TBL")


# ---- Time Services ----

@case
def time_adjust():
    """Leap seconds, STCF adjustments and one-hertz adjustments."""
    yield from debug("CFE_TIME")
    yield do("leap seconds", TIME, 10, u16(P(37, -5)))
    yield do("set STCF", TIME, 9, u32(P(1000, 77), P(800000, 250000)))
    yield do("add to STCF", TIME, 11, u32(P(5, 9), P(250000, 750000)))
    yield hk("TIME")
    yield do("subtract from STCF", TIME, 12, u32(P(2, 3), P(500000, 125000)))
    yield do("set STCF, microseconds out of range", TIME, 9, u32(1, P(1000000, 2000000)))
    yield do("add, microseconds out of range", TIME, 11, u32(1, P(1000001, 4000000)))
    yield do("subtract, microseconds out of range", TIME, 12, u32(1, P(1000000, 3000000)))
    yield hk("TIME")
    yield do("diagnostics", TIME, 2)


@case
def time_state():
    """Clock state, and the source, signal, MET, time and delay commands."""
    yield from debug("CFE_TIME")
    yield do("clock state", TIME, 4, u16(P(0, 2)))
    yield hk("TIME")
    yield do("diagnostics", TIME, 2)
    yield do("clock state", TIME, 4, u16(P(2, 0)))
    yield do("an unknown clock state", TIME, 4, u16(P(5, -9)))
    yield do("external source", TIME, 3, u16(P(1, 2)))
    yield do("an unknown source", TIME, 3, u16(P(9, 7)))
    yield do("redundant signal", TIME, 15, u16(P(1, 2)))
    yield do("an unknown signal", TIME, 15, u16(P(9, 7)))
    yield do("a tone delay", TIME, P(5, 6), u32(0, P(1000, 2500)))
    yield do("a tone delay, microseconds out of range", TIME, P(6, 5), u32(0, 1000000))
    yield do("set MET, microseconds out of range", TIME, 8, u32(1, P(1000000, 5000000)))
    yield do("set the time, microseconds out of range", TIME, 7, u32(1, P(1000000, 5000000)))
    yield hk("TIME")
    # Last: from here on STCF changes every second.
    yield do("one-hertz adjustment", TIME, P(13, 14), u32(0, P(65536, 131072)))


# ---- Telemetry Output ----

@case
def to_lab():
    """Subscriptions of the downlink: add and remove; the data-types packet."""
    yield from debug("TO_LAB")
    mid = P(0x805, 0x804)
    name = P("TIME", "TBL")
    yield hk(name)
    yield do("remove a packet", TO, 4, u32(mid))
    yield hk(name)
    yield do("remove it again", TO, 4, u32(mid))
    yield do("add it", TO, 2, u32(mid) + bytes([0, 0, 4, 0]))
    yield hk(name)
    yield do("add it again", TO, 2, u32(mid) + bytes([0, 0, 4, 0]))
    yield do("remove an unknown packet", TO, 4, u32(P(0x0ABC, 0x0AAA)))
    yield do("data types packet", TO, 3)
    yield do("reset counters", TO, 1)
    yield hk("TO_LAB")
    yield do("remove every packet", TO, 5)
    yield do("ES no-op", ES)
    yield do("add the event packet", TO, 2, u32(0x808) + bytes([0, 0, 32, 0]))
    yield do("EVS no-op", EVS)
    yield hk(name)


def build(held_out):
    """The cases of one set, without answers."""
    global HELD_OUT
    HELD_OUT = held_out
    out = []
    for function in CASES:
        steps = list(function())
        out.append({"name": function.__name__, "about": function.__doc__.strip(), "steps": steps})
    return out
