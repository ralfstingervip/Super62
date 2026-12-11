#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Band scope (CONFIG_SPECTRUM) test bench for C62_REMOTE builds.

Polls the radio's last sweep (sp) and status (s) over the programming cable
and shows them live: the sweep with max-hold on a fixed dBm scale, a
waterfall on the same scale, and a second waterfall drawn the way the radio's
own UI would draw it (ui_modes.c), to see whether the UI hides a signal.
Sets the sweep knobs (sk), and runs a guided test: per knob setting, sweeps
with and without a handheld keyed near the radio.

  c62_scope_test.py                    # window, COM17
  c62_scope_test.py --test             # window, guided test at once
  c62_scope_test.py --headless         # console only, guided test
  c62_scope_test.py --once             # print one sk, s and sp, exit
  c62_scope_test.py --state            # print ss (scope state) every 500 ms
  c62_scope_test.py --selftest         # offline checks, no radio

Transmit on a frequency inside the view but NOT on the cursor frequency:
spectrum.c holds the sweep while the squelch is open at the cursor.
The knobs active at start are set again on exit.
"""

import argparse
import csv
import json
import math
import pathlib
import queue
import statistics
import sys
import threading
import time
from collections import deque

from c62_remote import Remote, parse_status

# spectrum.h
BINS = 80          # SPECTRUM_BINS
NONE = -160        # SPECTRUM_NONE, also a railed REG_67 read
WF_ROWS = 60       # SPECTRUM_WF_ROWS

POLL_S = 0.33      # sp + s about 3 times a second
KNOBS = ("settle", "gain", "r43", "lna", "nor30")
CONFIGS = "0:1500,0:12000,0:20000,1:1500,1:5000"  # nor30:settle_us
CAPTURES = pathlib.Path(__file__).resolve().parent / "scope_captures"
STALL_MSG = ("sweep count n is not advancing: squelch open at the cursor "
             "frequency? (spectrum.c holds the sweep while squelch is open). "
             "Transmit off the cursor, or raise the squelch.")


def bin_hz(c, st, i):
    """spectrum.h:49 spectrum_binHz(): c is the view CENTER, at bin 40;
    bin 0 is c - 40 * st, bin 79 is c + 39 * st."""
    return c + (i - BINS // 2) * st


def cdiv(a, b):
    """C integer division (truncates toward zero; Python's // floors)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def parse_sweep(header, parts):
    """'sp n= c= st= min= med= max=' and 'sp0'..'sp3' (20 dBm each,
    c62_remote.c spectrumDump()) -> dict with bins (80 ints)."""
    sw = parse_status(header)
    if not all(k in sw for k in ("n", "c", "st")):
        raise ValueError(f"bad sweep header {header!r}")
    bins = []
    for i, p in enumerate(parts):
        words = p.split()
        if words[0] != f"sp{i}" or len(words) != 21:
            raise ValueError(f"bad sweep part {p!r}")
        bins += [int(w) for w in words[1:]]
    sw["bins"] = bins
    return sw


def sweep_period(settle_us):
    """Rough s a sweep: 80 points of settle + ~1 ms, then 300 ms listening
    (spectrum.c LISTEN_MS)."""
    return BINS * (settle_us / 1e6 + 0.001) + 0.3


# ---------------------------------------------------------------------------
# Port of the radio's own drawing (openrtx/src/ui/default/ui_modes.c) and
# waterfall max-hold (openrtx/src/core/spectrum.c)

SPEC_SPAN = 30  # ui_modes.c:838
SPEC_GATE = 6   # ui_modes.c:839
SPEC_LONE = 6   # ui_modes.c:840
SPEC_RISE = 16  # ui_modes.c:842
SPEC_DROP = 2   # ui_modes.c:843

# ui_modes.c:892 wfColours, index 0 is the background
WF_COLOURS = [
    (0, 0, 0), (0, 0, 110), (0, 0, 170), (0, 40, 230), (0, 110, 255),
    (0, 180, 255), (0, 240, 240), (0, 255, 150), (0, 255, 60),
    (170, 255, 0), (255, 220, 0), (255, 150, 0), (255, 70, 0), (255, 0, 0),
    (255, 128, 128), (255, 255, 255),
]


class RadioUi:
    """What the radio's screen would show for the sweeps fed to push().
    ponytail: fed only the sweeps the PC polled (~3 Hz); the radio's
    max-hold pairs every consecutive sweep, so a fast sweep can differ."""

    def __init__(self):
        self.floor = -125 * 16              # ui_modes.c:845 specFloor
        self.top = (-125 + SPEC_SPAN) * 16  # ui_modes.c:846 specTop
        self.bar = [0] * BINS               # ui_modes.c:847 specBar
        self.wf = deque(maxlen=WF_ROWS)     # newest first
        self.done = None                    # spectrum.c `done`
        self.seen = None                    # ui_modes.c:975 seen*

    def push(self, sw):
        c, st, n, v = sw["c"], sw["st"], sw["n"], sw["bins"]
        # spectrum.c:79-83 spectrum_setView(): a new view clears the rows
        if self.done and (self.done["c"], self.done["st"]) != (c, st):
            self.wf.clear()
        self._wf_push(sw)
        self.done = sw
        # ui_modes.c:976-978: track once per new sweep; reset on a new view,
        # the count starting over, or the first sweep
        reset = (self.seen is None or self.seen[1:] != (c, st)
                 or n < self.seen[0] or n == 1)
        self.track(v, reset)
        self.seen = (n, c, st)

    def _wf_push(self, work):
        """spectrum.c:125-157 wfPush(): 2-sweep max-hold, stored as an
        uint8 -dBm (0: none)."""
        d = self.done
        hold = (d is not None and d["n"] > 0 and d["c"] == work["c"]
                and d["st"] == work["st"])               # spectrum.c:135
        row = []
        for i in range(BINS):
            dbm = work["bins"][i]
            if hold and d["bins"][i] > dbm:
                dbm = d["bins"][i]
            if dbm <= NONE:
                row.append(NONE)                         # stored 0
            elif dbm < -255:
                row.append(-255)
            elif dbm > -1:
                row.append(-1)
            else:
                row.append(dbm)
        self.wf.appendleft(row)

    def track(self, v, reset):
        """ui_modes.c:850-888 _ui_specTrack()."""
        s = sorted(x for x in v if x != NONE)
        if not s:
            return
        n = len(s)
        f = s[n // 3] * 16                                # ui_modes.c:866
        if reset:
            self.floor = f
        else:
            self.floor += cdiv(f - self.floor,
                               SPEC_DROP if f < self.floor else SPEC_RISE)
        t = s[n - 1] * 16
        if t < self.floor + SPEC_SPAN * 16:
            t = self.floor + SPEC_SPAN * 16
        if reset or t > self.top:
            self.top = t
        else:
            self.top += cdiv(t - self.top, SPEC_RISE)
        gate = self.gate()                                # ui_modes.c:883
        for i in range(BINS):
            x = (-160 if v[i] == NONE else v[i]) * 4
            if reset or (v[i] > gate and x > self.bar[i]):
                self.bar[i] = x
            else:
                self.bar[i] += cdiv(x - self.bar[i], 2)

    def gate(self):
        return cdiv(self.floor, 16) + SPEC_GATE

    def wf_row(self, newer, row, older):
        """ui_modes.c:911-931 _ui_wfRow(): colour index 0-15 a bin; a weak
        level alone in frequency and time is background."""
        gate = self.gate()                                # ui_modes.c:914
        span = cdiv(self.top, 16) - gate
        out = [0] * BINS
        for i in range(BINS):
            v = row[i]
            if v <= gate:
                continue
            if (v < gate + SPEC_LONE
                    and not (i > 0 and row[i - 1] > gate)
                    and not (i < BINS - 1 and row[i + 1] > gate)
                    and not ((newer is not None or older is not None)
                             and (newer is None or newer[i] > gate)
                             and (older is None or older[i] > gate))):
                continue
            k = 1 + cdiv((v - gate) * 13, span)           # ui_modes.c:928
            out[i] = min(k, 15)
        return out

    def render(self):
        """ui_modes.c:1029-1052: every row, recoloured each redraw with the
        rows either side. -> colour indices, newest row first."""
        rows = list(self.wf)
        return [self.wf_row(rows[a - 1] if a > 0 else None, rows[a],
                            rows[a + 1] if a + 1 < len(rows) else None)
                for a in range(len(rows))]


# ---------------------------------------------------------------------------
# The radio


class Scope:
    """Owns the port: polls sp + s, keeps the new sweeps (new n only)."""

    def __init__(self, port, log=None):
        self.r = Remote(port)
        self.io = threading.Lock()       # one command at a time
        self.cond = threading.Condition()
        self.history = deque(maxlen=2000)
        self.seq = 0                     # sweeps received
        self.status = {}
        self.errors = 0
        self.listeners = []              # f(sweep), poll thread
        self.n_changed = time.time()
        self.log = None
        try:
            with self.io:
                self.knobs = self._sk("sk")
        except Exception:
            self.r.close()
            raise
        self.start_knobs = dict(self.knobs)
        if log:
            pathlib.Path(log).parent.mkdir(parents=True, exist_ok=True)
            self._logf = open(log, "a", newline="")
            self.log = csv.writer(self._logf)
            if self._logf.tell() == 0:
                self.log.writerow(["t", "n", "c", "st", "f", "rssi", *KNOBS]
                                  + [f"b{i}" for i in range(BINS)])
        self._stop = False
        self._th = threading.Thread(target=self._poll, daemon=True)
        self._th.start()

    def _sk(self, line):
        rep = self.r.cmd(line, expect="sk")
        if not rep.startswith("sk"):
            raise ValueError(f"{line!r}: {rep}")
        return parse_status(rep)

    def set_knobs(self, **kv):
        with self.io:
            for k, v in kv.items():
                self.knobs = self._sk(f"sk {k} {v}")
        return self.knobs

    def _read_sweep(self):
        for _ in range(3):
            while not self.r.replies.empty():
                self.r.replies.get_nowait()
            self.r.send("sp")
            got = {}
            end = time.time() + 1.0
            while len(got) < 5 and time.time() < end:
                try:
                    line = self.r.replies.get(timeout=0.05)
                except queue.Empty:
                    continue
                if line.startswith("sp n="):
                    got = {"h": line}
                elif line[:3] in ("sp0", "sp1", "sp2", "sp3") and got:
                    got[line[:3]] = line
                elif line.startswith("E"):
                    break
            if len(got) == 5:
                return parse_sweep(got["h"],
                                   [got[f"sp{i}"] for i in range(4)])
        raise TimeoutError("no sp reply")

    def _poll(self):
        while not self._stop:
            t0 = time.time()
            try:
                with self.io:
                    sw = self._read_sweep()
                    st = self.r.status(timeout=1.0)
            except (TimeoutError, ValueError, OSError):
                self.errors += 1
                time.sleep(0.2)
                continue
            self.status = st
            with self.cond:
                last = self.history[-1] if self.history else None
                new = last is None or any(sw[k] != last[k]
                                          for k in ("n", "c", "st"))
                if new:
                    self.seq += 1
                    sw.update(t=t0, seq=self.seq, f=st.get("f"),
                              rssi=st.get("rssi"), knobs=dict(self.knobs))
                    self.history.append(sw)
                    self.n_changed = t0
                    self.cond.notify_all()
            if new:
                if self.log:
                    self.log.writerow([f"{t0:.3f}", sw["n"], sw["c"], sw["st"],
                                       sw["f"], sw["rssi"]]
                                      + [self.knobs.get(k) for k in KNOBS]
                                      + sw["bins"])
                    self._logf.flush()
                for f in self.listeners:
                    f(sw)
            time.sleep(max(0.0, POLL_S - (time.time() - t0)))

    def stalled(self):
        """Seconds without a new sweep, if well past the expected period."""
        late = time.time() - self.n_changed
        limit = max(3.0, 2 * sweep_period(self.knobs.get("settle", 1500)))
        return late if late > limit else 0

    def mark(self):
        """(seq, n) now. A sweep with n >= n + 3 started after this: n + 1
        may be done but not polled yet, n + 2 under way."""
        with self.cond:
            last = self.history[-1] if self.history else None
            return self.seq, (last["n"] if last else 0)

    def collect(self, seq0, min_n, count, show, timeout=120):
        """The first count sweeps after seq0 with n >= min_n."""
        end = time.time() + timeout
        warned = 0
        with self.cond:
            while True:
                got = [s for s in self.history
                       if s["seq"] > seq0 and s["n"] >= min_n]
                if len(got) >= count:
                    return got[:count]
                if time.time() > end:
                    raise TimeoutError(f"no {count} sweeps from n={min_n}")
                self.cond.wait(1.0)
                if self.stalled() and time.time() - warned > 5:
                    show("say", STALL_MSG)
                    warned = time.time()

    def since(self, seq0):
        with self.cond:
            return [s for s in self.history if s["seq"] > seq0]

    def close(self):
        """Stop polling, set the start knobs again, close the port."""
        self._stop = True
        self._th.join(3)
        try:
            back = {k: v for k, v in self.start_knobs.items()
                    if self.knobs.get(k) != v}
            if back:
                self.set_knobs(**back)
                print("knobs restored:", self.knobs)
        finally:
            self.r.close()
            if self.log:
                self._logf.close()


# ---------------------------------------------------------------------------
# Guided test


def analyze(unkeyed, keyed):
    """Per bin: unkeyed median U, keyed max K. Peak of K, its rise over U,
    the -6 dB width (bins), and the excess power right vs left of the peak
    (dB, + = toward later points of the sweep: lag/smear, the sweep runs
    up in frequency, bin 0 first)."""
    def col(sweeps, i):
        return [s["bins"][i] for s in sweeps if s["bins"][i] != NONE]

    U = [statistics.median(col(unkeyed, i)) if col(unkeyed, i) else NONE
         for i in range(BINS)]
    K = [max(col(keyed, i)) if col(keyed, i) else NONE for i in range(BINS)]
    allu = [v for s in unkeyed for v in s["bins"] if v != NONE]
    pk = max(range(BINS), key=lambda i: K[i])
    peak = K[pk]
    lo = hi = pk
    while lo > 0 and K[lo - 1] != NONE and K[lo - 1] >= peak - 6:
        lo -= 1
    while hi < BINS - 1 and K[hi + 1] != NONE and K[hi + 1] >= peak - 6:
        hi += 1

    def excess(i):
        if K[i] == NONE or U[i] == NONE:
            return 0.0
        return max(0.0, 10 ** (K[i] / 10) - 10 ** (U[i] / 10))

    eps = 1e-20  # mW, -200 dBm
    right = sum(excess(i) for i in range(pk + 1, min(BINS, pk + 11)))
    left = sum(excess(i) for i in range(max(0, pk - 10), pk))
    c, st = keyed[-1]["c"], keyed[-1]["st"]
    return {
        "floor_med": statistics.median(allu) if allu else None,
        "peak_dbm": peak,
        "peak_bin": pk,
        "peak_mhz": bin_hz(c, st, pk) / 1e6,
        "delta_db": peak - U[pk] if U[pk] != NONE else None,
        "width6_bins": hi - lo + 1,
        "asym_db": round(10 * math.log10((right + eps) / (left + eps)), 1),
    }


def sweep_time(sweeps):
    if len(sweeps) < 2 or sweeps[-1]["n"] <= sweeps[0]["n"]:
        return None
    return round((sweeps[-1]["t"] - sweeps[0]["t"])
                 / (sweeps[-1]["n"] - sweeps[0]["n"]), 2)


def ui_pixel(sweeps, keyed, pk):
    """Brightest colour (0 = background, hidden) the radio's waterfall
    would show at the peak +-1 bin in the rows of the keyed sweeps."""
    ui = RadioUi()
    for s in sweeps:
        ui.push(s)
    rows = ui.render()[:len(keyed)]
    return max((r[i] for r in rows
                for i in range(max(0, pk - 1), min(BINS, pk + 2))), default=0)


COLS = ["nor30", "settle", "floor_med", "peak_dbm", "peak_bin", "peak_mhz",
        "delta_db", "width6_bins", "asym_db", "sweep_s", "ui_px"]


def table(results):
    head = " ".join(f"{c:>11}" for c in COLS)
    lines = [head]
    for r in results:
        cells = []
        for c in COLS:
            v = r.get(c)
            cells.append(f"{v:>11.4f}" if c == "peak_mhz" and v else
                         f"{'' if v is None else v:>11}")
        lines.append(" ".join(cells))
    return "\n".join(lines)


def run_test(scope, configs, show):
    """show(kind, text, colour): banner, clear, bell, say."""
    out = CAPTURES / time.strftime("%Y%m%d-%H%M%S")
    records, results = [], []
    try:
        for idx, (nor30, settle) in enumerate(configs):
            name = f"nor30={nor30} settle={settle}"
            show("banner", f"{idx + 1}/{len(configs)} {name}\n"
                 "settling, do not transmit", "#444444")
            scope.set_knobs(nor30=nor30, settle=settle)
            seq0, n0 = scope.mark()
            unkeyed = scope.collect(seq0, n0 + 3, 3, show)
            pre = scope.since(seq0)
            for k in (3, 2, 1):
                show("banner", f"KEY UP NOW  {k}\n(off the cursor frequency)",
                     "#c00000")
                show("bell")
                time.sleep(1)
            seq1, n1 = scope.mark()
            show("banner", "KEYED: keep transmitting\nuntil UNKEY", "#c00000")
            keyed = scope.collect(seq1, n1 + 3, 3, show)
            show("banner", "UNKEY", "#008000")
            show("bell")
            res = {"nor30": nor30, "settle": settle, **analyze(unkeyed, keyed),
                   "sweep_s": sweep_time(pre)}
            res["ui_px"] = ui_pixel(scope.since(seq0), keyed, res["peak_bin"])
            results.append(res)
            records.append({"knobs": dict(scope.knobs), "result": res,
                            "unkeyed": unkeyed, "keyed": keyed})
            show("say", table([res]).splitlines()[1])
            time.sleep(3)  # time to unkey
    finally:
        show("clear")
        if records:
            save(out, records, results)
            show("say", f"saved to {out}")
    show("say", table(results))
    return results


def save(out, records, results):
    out.mkdir(parents=True, exist_ok=True)
    with open(out / "results.csv", "w", newline="") as f:
        w = csv.DictWriter(f, COLS, extrasaction="ignore")
        w.writeheader()
        w.writerows(results)
    with open(out / "results.json", "w") as f:
        json.dump(records, f, indent=1)
    with open(out / "sweeps.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["config", "phase", "t", "n", "c", "st", "f", "rssi",
                    *KNOBS] + [f"b{i}" for i in range(BINS)])
        for i, rec in enumerate(records):
            for phase in ("unkeyed", "keyed"):
                for s in rec[phase]:
                    w.writerow([i, phase, f"{s['t']:.3f}", s["n"], s["c"],
                                s["st"], s["f"], s["rssi"]]
                               + [s["knobs"].get(k) for k in KNOBS]
                               + s["bins"])


def parse_configs(text):
    return [tuple(int(x, 0) for x in c.split(":")) for c in text.split(",")]


# ---------------------------------------------------------------------------
# The window

PX = 9        # pixels a bin
WF_PX = 3     # pixels a waterfall row
ML, MB = 46, 20
PLOT_H = 240


def hexc(rgb):
    return "#%02x%02x%02x" % rgb


def pc_colour(v, lo, hi):
    """The radio's palette (without the background), stretched over
    lo..hi dBm."""
    if v == NONE:
        return "#202020"
    x = max(0.0, min(14.0, (v - lo) / (hi - lo) * 14))
    i = int(x)
    j = min(14, i + 1)
    a, b = WF_COLOURS[1 + i], WF_COLOURS[1 + j]
    fr = x - i
    return hexc(tuple(int(a[k] + (b[k] - a[k]) * fr) for k in range(3)))


def segments(vals, x, y):
    """Polylines of the bins that have a reading."""
    seg, out = [], []
    for i, v in enumerate(vals):
        if v == NONE:
            if len(seg) > 2:
                out.append(seg)
            seg = []
        else:
            seg += [x(i), y(v)]
    if len(seg) > 2:
        out.append(seg)
    return out


def gui(scope, args, configs):
    import tkinter as tk
    from tkinter import ttk

    root = tk.Tk()
    root.title(f"C62 band scope test - {args.port}")
    q = queue.Queue()
    scope.listeners.append(lambda sw: q.put(("sweep", sw)))
    st = {"lo": args.lo, "hi": args.hi, "maxhold": None, "rows": deque(
        maxlen=WF_ROWS), "ui": RadioUi(), "last": None, "test": None}

    def show(kind, text="", colour=""):
        q.put(("show", kind, text, colour))

    info = tk.Label(root, font=("Consolas", 10), anchor="w", justify="left")
    info.grid(row=0, column=0, columnspan=2, sticky="we")
    warn = tk.Label(root, font=("Consolas", 10, "bold"), fg="red",
                    anchor="w")
    warn.grid(row=1, column=0, columnspan=2, sticky="we")
    left = tk.Frame(root)
    left.grid(row=2, column=0, sticky="n")
    W = ML + BINS * PX + 10
    cv = tk.Canvas(left, width=W, height=PLOT_H + MB + 10, bg="black",
                   highlightthickness=0)
    cv.pack()
    tk.Label(left, text="PC waterfall (fixed scale, newest on top)").pack(
        anchor="w")
    blank = tk.PhotoImage(width=BINS * PX, height=WF_ROWS * WF_PX)
    wf_pc = tk.Label(left, bg="black", image=blank, bd=0)
    wf_pc.pack(anchor="w", padx=(ML, 0))
    ui_lbl = tk.Label(left, anchor="w")
    ui_lbl.pack(anchor="w")
    wf_ui = tk.Label(left, bg="black", image=blank, bd=0)
    wf_ui.pack(anchor="w", padx=(ML, 0))

    right = tk.Frame(root)
    right.grid(row=2, column=1, sticky="n", padx=8)
    kv = {}
    choices = {"nor30": ["0", "1"], "lna": ["0", "1", "2"],
               "gain": ["-1", "0", "1", "2", "3"]}
    for r, k in enumerate(KNOBS):
        tk.Label(right, text=k).grid(row=r, column=0, sticky="w")
        kv[k] = tk.StringVar(value=str(scope.knobs.get(k, "")))
        if k in choices:
            w = ttk.Combobox(right, textvariable=kv[k], values=choices[k],
                             width=8, state="readonly")
        else:
            w = ttk.Entry(right, textvariable=kv[k], width=10)
        w.grid(row=r, column=1, sticky="w")
    tk.Label(right, text="settle us, r43 hex ok (0: per step)").grid(
        row=len(KNOBS), column=0, columnspan=2, sticky="w")

    def apply(**knobs):
        def work():
            try:
                scope.set_knobs(**knobs)
                show("say", f"knobs: {scope.knobs}")
            except Exception as e:
                show("say", f"sk failed: {e}")
            q.put(("knobs",))
        threading.Thread(target=work, daemon=True).start()

    row = len(KNOBS) + 1
    ttk.Button(right, text="Apply", command=lambda: apply(
        **{k: kv[k].get().strip() for k in KNOBS
           if kv[k].get().strip() != str(scope.knobs.get(k))})).grid(
        row=row, column=0, columnspan=2, sticky="we")
    presets = [("restart 20ms", 0, 20000), ("no-restart 1.5ms", 1, 1500),
               ("no-restart 5ms", 1, 5000)]
    for i, (name, n, s) in enumerate(presets):
        ttk.Button(right, text=name, command=lambda n=n, s=s: apply(
            nor30=n, settle=s)).grid(row=row + 1 + i, column=0,
                                      columnspan=2, sticky="we")
    row += 1 + len(presets)
    lo_v, hi_v = tk.StringVar(value=str(args.lo)), tk.StringVar(
        value=str(args.hi))
    tk.Label(right, text="scale lo/hi dBm").grid(row=row, column=0,
                                                 sticky="w")
    sf = tk.Frame(right)
    sf.grid(row=row, column=1, sticky="w")
    ttk.Entry(sf, textvariable=lo_v, width=5).pack(side="left")
    ttk.Entry(sf, textvariable=hi_v, width=5).pack(side="left")

    def set_scale():
        try:
            lo, hi = int(lo_v.get()), int(hi_v.get())
        except ValueError:
            return
        if hi > lo:
            st["lo"], st["hi"] = lo, hi
            redraw()

    ttk.Button(right, text="Set scale", command=set_scale).grid(
        row=row + 1, column=0, columnspan=2, sticky="we")

    def clear_hold():
        st["maxhold"] = None
        redraw()

    ttk.Button(right, text="Clear max-hold", command=clear_hold).grid(
        row=row + 2, column=0, columnspan=2, sticky="we")

    def start_test():
        if st["test"] and st["test"].is_alive():
            return

        def work():
            try:
                print(table(run_test(scope, configs, show)))
            except Exception as e:
                show("clear")
                show("say", f"test stopped: {e}")
        st["test"] = threading.Thread(target=work, daemon=True)
        st["test"].start()

    ttk.Button(right, text="Guided test", command=start_test).grid(
        row=row + 3, column=0, columnspan=2, sticky="we", pady=(10, 0))

    log = tk.Text(root, height=12, width=130, font=("Consolas", 9))
    log.grid(row=3, column=0, columnspan=2, sticky="we")
    banner = tk.Label(root, font=("Segoe UI", 40, "bold"), fg="white")

    def redraw():
        sw = st["last"]
        cv.delete("all")
        if not sw:
            return
        lo, hi = st["lo"], st["hi"]

        def y(v):
            return 10 + (hi - max(lo, min(hi, v))) * PLOT_H / (hi - lo)

        def x(i):
            return ML + i * PX + PX / 2

        for v in range(math.ceil(lo / 10) * 10, hi + 1, 10):
            cv.create_line(ML, y(v), ML + BINS * PX, y(v), fill="#303030")
            cv.create_text(ML - 4, y(v), text=str(v), anchor="e",
                           fill="#a0a0a0", font=("Consolas", 8))
        c, s = sw["c"], sw["st"]
        for i in (0, 20, 40, 60, 79):
            cv.create_line(x(i), 10, x(i), PLOT_H + 10, fill="#303030")
            cv.create_text(x(i), PLOT_H + 14, anchor="n", fill="#a0a0a0",
                           text=f"{bin_hz(c, s, i) / 1e6:.4f}",
                           font=("Consolas", 8))
        if st["maxhold"]:
            for pts in segments(st["maxhold"], x, y):
                cv.create_line(*pts, fill="#a03030")
        for pts in segments(sw["bins"], x, y):
            cv.create_line(*pts, fill="#ffff60", width=2)
        if sw.get("f"):
            fx = ML + (sw["f"] - bin_hz(c, s, 0)) / s * PX + PX / 2
            if ML <= fx <= ML + BINS * PX:
                cv.create_line(fx, 10, fx, PLOT_H + 10, fill="#00e0ff",
                               dash=(4, 3))
        put_rows(wf_pc, [[pc_colour(v, lo, hi) for v in r]
                         for r in st["rows"]])

    def put_rows(label, rows):
        img = tk.PhotoImage(width=BINS, height=WF_ROWS)
        if rows:
            img.put(" ".join("{" + " ".join(r) + "}" for r in rows),
                    to=(0, 0))
        big = img.zoom(PX, WF_PX)
        label.configure(image=big)
        label.image = big

    def on_sweep(sw):
        if not sw["st"]:  # no sweep yet (scope not open): nothing to draw
            return
        prev = st["last"]
        if prev and (prev["c"], prev["st"]) != (sw["c"], sw["st"]):
            st["rows"].clear()
            st["maxhold"] = None
        st["last"] = sw
        mh = st["maxhold"] or [NONE] * BINS
        st["maxhold"] = [max(a, b) for a, b in zip(mh, sw["bins"])]
        st["rows"].appendleft(sw["bins"])
        ui = st["ui"]
        ui.push(sw)
        put_rows(wf_ui, [[hexc(WF_COLOURS[k]) for k in r]
                         for r in ui.render()])
        ui_lbl.configure(text="Radio UI would draw (ui_modes.c): floor "
                         f"{ui.floor / 16:.1f} gate {ui.gate()} top "
                         f"{ui.top / 16:.1f} dBm")
        redraw()

    def status_line():
        sw = st["last"]
        if not sw:
            return "waiting for a sweep (Band scope open on the radio?)"
        recent = [s for s in scope.since(0) if s["t"] > time.time() - 15]
        p = sweep_time(recent)
        valid = [v for v in sw["bins"] if v != NONE]
        pk = max(range(BINS), key=lambda i: sw["bins"][i])
        knobs = " ".join(f"{k}={scope.knobs.get(k)}" for k in KNOBS)
        f = sw.get("f") or 0
        return (f"n={sw['n']}  {1 / p if p else 0:.2f} sweeps/s  "
                f"center {sw['c'] / 1e6:.4f} MHz step {sw['st']} Hz  "
                f"floor med {statistics.median(valid) if valid else '-'} "
                f"dBm  peak {sw['bins'][pk]} dBm @ "
                f"{bin_hz(sw['c'], sw['st'], pk) / 1e6:.4f} MHz\n"
                f"cursor {f / 1e6:.4f} MHz {sw.get('rssi')} dBm   "
                f"knobs: {knobs}   poll errors {scope.errors}")

    def pump():
        try:
            while True:
                m = q.get_nowait()
                if m[0] == "sweep":
                    on_sweep(m[1])
                elif m[0] == "knobs":
                    for k in KNOBS:
                        kv[k].set(str(scope.knobs.get(k, "")))
                elif m[1] == "banner":
                    banner.configure(text=m[2], bg=m[3])
                    banner.place(relx=0.5, rely=0.3, anchor="center")
                elif m[1] == "clear":
                    banner.place_forget()
                elif m[1] == "bell":
                    root.bell()
                elif m[1] == "say":
                    log.insert("end", m[2] + "\n")
                    log.see("end")
        except queue.Empty:
            pass
        info.configure(text=status_line())
        warn.configure(text=STALL_MSG if scope.stalled() else "")
        root.after(100, pump)

    if args.test:
        root.after(1500, start_test)
    root.after(100, pump)
    root.mainloop()


# ---------------------------------------------------------------------------


def headless(scope, configs):
    def show(kind, text="", colour=""):
        if kind == "banner":
            print(f"\n*** {text.replace(chr(10), ' - ')} ***", flush=True)
        elif kind == "bell":
            print("\a", end="", flush=True)
        elif kind == "say":
            print(text, flush=True)

    print("Band scope open on the radio, handheld ready on a frequency in "
          "the view, NOT the cursor frequency.")
    input("Enter to start the guided test (Ctrl-C to stop) ")
    run_test(scope, configs, show)


def once(scope):
    print("sk:", scope.knobs)
    deadline = time.time() + 5
    while not scope.history and time.time() < deadline:
        time.sleep(0.1)
    print("s:", scope.status)
    if not scope.history:
        print("no sweep")
        return
    sw = scope.history[-1]
    print(f"sp n={sw['n']} c={sw['c']} st={sw['st']} min={sw['min']} "
          f"med={sw['med']} max={sw['max']}")
    for i in (0, 39, 40, 79):
        print(f"  bin {i:2}: {bin_hz(sw['c'], sw['st'], i) / 1e6:.5f} MHz "
              f"{sw['bins'][i]} dBm")
    print("  bins:", sw["bins"])
    ui = RadioUi()
    ui.push(sw)
    print(f"  radio UI: floor {ui.floor / 16} gate {ui.gate()} "
          f"top {ui.top / 16}")


def selftest():
    assert cdiv(-7, 2) == -3 and cdiv(7, 2) == 3 and cdiv(-32, 16) == -2
    assert bin_hz(433_000_000, 12_500, 40) == 433_000_000
    assert bin_hz(433_000_000, 12_500, 0) == 432_500_000
    assert bin_hz(433_000_000, 12_500, 79) == 433_487_500

    # Parsing, in c62_remote.c's formats
    noise = [-101 - (i * 7) % 3 for i in range(BINS)]  # -101..-103
    parts = [f"sp{p} " + " ".join(map(str, noise[p * 20:p * 20 + 20]))
             for p in range(4)]
    sw = parse_sweep("sp n=7 c=433000000 st=12500 min=-103 med=-102 "
                     "max=-101", parts)
    assert sw["n"] == 7 and sw["c"] == 433000000 and sw["st"] == 12500
    assert sw["bins"] == noise
    assert parse_status("sk settle=1500 gain=-1 r43=0 lna=0 nor30=0") == {
        "settle": 1500, "gain": -1, "r43": 0, "lna": 0, "nor30": 0}
    assert parse_configs("0:1500,1:0x10") == [(0, 1500), (1, 16)]

    def mk(n, bins, t=None):
        return {"n": n, "c": 433000000, "st": 12500, "bins": list(bins),
                "t": n * 0.5 if t is None else t, "seq": n}

    # Analysis: a carrier at bin 50, smeared toward later bins
    unkeyed = [mk(i, noise) for i in (1, 2, 3)]
    sig = list(noise)
    sig[49], sig[50], sig[51], sig[52] = -95, -60, -70, -80
    keyed = [mk(i, sig) for i in (6, 7, 8)]
    r = analyze(unkeyed, keyed)
    assert r["peak_bin"] == 50 and r["peak_dbm"] == -60, r
    assert r["delta_db"] == -60 - noise[50], r
    assert r["width6_bins"] == 1 and r["asym_db"] > 5, r
    assert abs(r["peak_mhz"] - 433.125) < 1e-9, r
    assert r["floor_med"] == statistics.median(noise), r
    sig[51] = -64
    r = analyze(unkeyed, [mk(i, sig) for i in (6, 7, 8)])
    assert r["width6_bins"] == 2, r
    mirror = list(noise)
    mirror[48], mirror[49], mirror[50] = -70, -64, -60
    assert analyze(unkeyed, [mk(9, mirror)])["asym_db"] < -5
    assert sweep_time(unkeyed) == 0.5

    # Radio UI: floor tracking, gate, lone-spike filter, max-hold rows
    ui = RadioUi()
    for n in range(1, 21):
        ui.push(mk(n, noise))
    assert ui.floor // 16 in (-103, -102, -101), ui.floor
    gate = ui.gate()
    assert gate == cdiv(ui.floor, 16) + SPEC_GATE
    weak = list(noise)
    weak[30] = gate + 3          # over the gate, under gate + SPEC_LONE
    ui.push(mk(21, weak))        # one sweep: in two rows (max-hold)
    assert ui.wf[0][30] == gate + 3 and ui.wf[1][30] != gate + 3
    ui.push(mk(22, noise))
    assert ui.wf[0][30] == gate + 3 and ui.wf[1][30] == gate + 3
    ui.push(mk(23, noise))
    assert all(r[30] == 0 for r in ui.render()), "lone spike drawn"
    for n in (24, 25, 26):       # the same level, three sweeps: drawn
        ui.push(mk(n, weak))
    ui.push(mk(27, noise))
    assert any(r[30] > 0 for r in ui.render()), "steady signal hidden"
    strong = list(noise)
    strong[60] = gate + SPEC_LONE + 2
    ui.push(mk(28, strong))      # strong enough to show alone
    ui.push(mk(29, noise))
    ui.push(mk(30, noise))
    assert any(r[60] > 0 for r in ui.render()), "strong spike hidden"
    # A view change clears the rows, a new view resets the scale
    other = mk(31, noise)
    other["c"] += 1_000_000
    ui.push(other)
    assert len(ui.wf) == 1

    assert ui_pixel([mk(n, noise) for n in range(1, 10)]
                    + [mk(n, sig) for n in range(10, 13)],
                    [mk(n, sig) for n in range(10, 13)], 50) > 0
    print(table([{"nor30": 0, "settle": 1500, **r, "sweep_s": 0.5}]))
    print("selftest ok")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0].strip())
    ap.add_argument("-p", "--port", default="COM17")
    ap.add_argument("--test", action="store_true",
                    help="start the guided test at once")
    ap.add_argument("--headless", action="store_true",
                    help="no window: the guided test on the console")
    ap.add_argument("--log", help="append every sweep to this CSV")
    ap.add_argument("--configs", default=CONFIGS,
                    help=f"nor30:settle_us list (default {CONFIGS})")
    ap.add_argument("--lo", type=int, default=-130, help="scale bottom dBm")
    ap.add_argument("--hi", type=int, default=-40, help="scale top dBm")
    ap.add_argument("--once", action="store_true",
                    help="print one sk, s and sp reply, then exit")
    ap.add_argument("--state", action="store_true",
                    help="print the ss reply (c62_remote.c scopeState()) "
                         "every 500 ms, nothing else")
    ap.add_argument("--selftest", action="store_true",
                    help="offline checks, no radio")
    a = ap.parse_args()
    if a.hi <= a.lo:
        ap.error("--hi must be greater than --lo")
    if a.selftest:
        selftest()
        return
    configs = parse_configs(a.configs)
    if a.state:
        r = Remote(a.port)
        try:
            while True:
                print(r.cmd("ss"), flush=True)
                time.sleep(0.5)
        except KeyboardInterrupt:
            pass
        finally:
            r.close()
        return

    scope = Scope(a.port, a.log)
    try:
        if a.once:
            once(scope)
        elif a.headless:
            headless(scope, configs)
        else:
            gui(scope, a, configs)
    except KeyboardInterrupt:
        print("\nstopped")
    finally:
        scope.close()


if __name__ == "__main__":
    main()
