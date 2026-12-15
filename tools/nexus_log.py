#!/usr/bin/env python3
"""Turn NexusAid hub logs into the testing plan's record sheets (D9).

Usage:
    python3 nexus_log.py events.csv [more.csv ...] --out sheets/

Give it the files from the SD card (events.csv, and any events_old_*.csv or
nexusaid_log_*.csv exports). Lines that appear in more than one file are
counted once. It writes:

    glucose_transfer.csv   testing plan 1.1 (one row per reading, plus a row
                           for every record number that never arrived)
    injections.csv         testing plan 1.2 (one row per tap)
    temperature.csv        testing plan 1.3 (the hub's 5-minute readings)
    alarms.csv             testing plan 2.3 (one row per alarm)
    summary.txt            the counts the testing plan asks for

Columns the hub cannot know (the reference time from the video, the
reference thermometer) are left empty for the group to fill in.

Python 3.8 or newer, standard library only.
"""
import argparse
import csv
import os
import sys
from datetime import datetime

TIME_FMT = "%Y-%m-%d %H:%M:%S"


def parse_time(s):
    try:
        return datetime.strptime(s, TIME_FMT)
    except ValueError:
        return None


def read_lines(paths):
    """All log lines from all files, in file order, each line once."""
    seen = set()
    rows = []
    for p in paths:
        with open(p, newline="", encoding="utf-8", errors="replace") as f:
            for raw in f:
                line = raw.rstrip("\r\n")
                if not line or line.startswith("time,event"):
                    continue
                if line in seen:
                    continue
                seen.add(line)
                parts = line.split(",")
                if len(parts) < 2:
                    continue  # a line cut by a power cut
                t = parse_time(parts[0])
                if t is None:
                    continue
                rows.append((t, parts[1], parts[2:]))
    return rows


def field(fields, key):
    for f in fields:
        if f.startswith(key + "="):
            return f[len(key) + 1:]
    return ""


def glucose_sheet(rows):
    out = []
    seqs = []
    for t, ev, f in rows:
        if ev != "GLUCOSE" or len(f) < 3:
            continue
        seq = int(field(f, "seq") or 0)
        mt = parse_time(field(f, "meter_time"))
        delay = (t - mt).total_seconds() if mt else ""
        out.append({
            "Trial": 0,
            "Sample": f[0],
            "Record no.": seq,
            "Meter value (mg/dL)": "",
            "Meter time": field(f, "meter_time"),
            "Hub value (mg/dL)": f[1],
            "Hub time received": t.strftime(TIME_FMT),
            "Received?": "yes",
            "Seconds from meter result to hub": int(delay) if delay != "" else "",
            "Test mode": "yes" if "test_mode" in f else "",
            "Notes": "already old on arrival" if "stale=1" in f else "",
        })
        seqs.append(seq)
    # Record numbers that never arrived (the transfer rate needs them).
    if seqs:
        have = set(seqs)
        for s in range(min(seqs), max(seqs) + 1):
            if s not in have:
                out.append({"Trial": 0, "Sample": "", "Record no.": s, "Meter value (mg/dL)": "",
                            "Meter time": "", "Hub value (mg/dL)": "", "Hub time received": "",
                            "Received?": "NO", "Seconds from meter result to hub": "", "Test mode": "",
                            "Notes": "record number missing on the hub"})
    out.sort(key=lambda r: r["Record no."])
    for i, r in enumerate(out, 1):
        r["Trial"] = i
    return out


def injection_sheet(rows):
    taps = []
    undone = set()
    boots = [t for t, ev, _ in rows if ev == "BOOT"]
    for t, ev, f in rows:
        if ev == "INJECTION":
            taps.append((t, field(f, "dose")))
        elif ev == "INJECTION_UNDO" and f:
            ut = parse_time(f[0])
            if ut:
                undone.add(ut)
    out = []
    prev = None
    for i, (t, dose) in enumerate(taps):
        nxt = taps[i + 1][0] if i + 1 < len(taps) else None
        notes = []
        if t in undone:
            notes.append("undone")
        if any(b > t and (nxt is None or b < nxt) for b in boots):
            notes.append("switched off and on after")
        if prev is not None and (t - prev).total_seconds() < 120:
            notes.append("within 2 min of the last tap: check the video for a double tap")
        out.append({
            "Tap": i + 1,
            "Reference time (from video)": "",
            "Time saved by hub": t.strftime(TIME_FMT),
            "Error (seconds)": "",
            "Saved once?": "removed by Undo" if t in undone else "yes",
            "Dose": dose,
            "Notes": "; ".join(notes),
        })
        prev = t
    return out


def temperature_sheet(rows):
    out = []
    for t, ev, f in rows:
        if ev == "TEMP" and f:
            out.append({"Pair": len(out) + 1, "Time": t.strftime(TIME_FMT), "Test point": "",
                        "Reference (C)": "", "Hub (C)": f[0], "Difference (C)": "",
                        "Humidity (%)": field(f, "rh")})
    return out


def alarm_sheet(rows):
    open_ = {}
    out = []
    for t, ev, f in rows:
        if not f:
            continue
        aid = f[0]
        if ev == "ALARM_ON":
            r = {"Alarm": aid.split(":")[0], "Detail": aid, "Level": field(f, "level"),
                 "Started": t.strftime(TIME_FMT), "Silenced": "", "Ended": "", "Minutes on": "",
                 "Test mode": "yes" if "test_mode" in f else ""}
            open_[aid] = (t, r)
            out.append(r)
        elif ev == "ALARM_SILENCED" and aid in open_:
            r = open_[aid][1]
            r["Silenced"] = (r["Silenced"] + " " if r["Silenced"] else "") + t.strftime(TIME_FMT)
        elif ev == "ALARM_CLEAR" and aid in open_:
            start, r = open_.pop(aid)
            r["Ended"] = t.strftime(TIME_FMT)
            r["Minutes on"] = round((t - start).total_seconds() / 60, 1)
    return out


def write_csv(path, rows, cols=None):
    with open(path, "w", newline="", encoding="utf-8") as f:
        if not rows and not cols:
            f.write("")
            return
        w = csv.DictWriter(f, fieldnames=cols or list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)


def summary(g, inj, temp, al, rows):
    got = [r for r in g if r["Received?"] == "yes"]
    missing = [r for r in g if r["Received?"] != "yes"]
    delays = [r["Seconds from meter result to hub"] for r in got if r["Seconds from meter result to hub"] != ""]
    saved_once = [r for r in inj if r["Saved once?"] == "yes"]
    lines = [
        "NexusAid log summary",
        "Log lines read (each counted once): %d" % len(rows),
        "",
        "1.1 Glucose: %d received, %d record numbers missing" % (len(got), len(missing)),
    ]
    if got:
        lines.append("    Transfer rate from record numbers: %.1f %%" % (100.0 * len(got) / (len(got) + len(missing))))
    if delays:
        lines.append("    Meter result to hub: average %.0f s, longest %d s (meter and hub clocks must agree)"
                     % (sum(delays) / len(delays), max(delays)))
    lines += [
        "1.2 Injections: %d taps saved, %d removed by Undo" % (len(saved_once), len(inj) - len(saved_once)),
        "1.3 Temperature: %d readings" % len(temp),
    ]
    if temp:
        vals = [float(r["Hub (C)"]) for r in temp]
        lines.append("    lowest %.1f C, highest %.1f C" % (min(vals), max(vals)))
    lines.append("2.3 Alarms: %d started" % len(al))
    kinds = {}
    for r in al:
        kinds[r["Alarm"]] = kinds.get(r["Alarm"], 0) + 1
    for k in sorted(kinds):
        lines.append("    %-16s %d" % (k, kinds[k]))
    boots = [r for r in rows if r[1] == "BOOT"]
    lines.append("Power-ons: %d" % len(boots))
    return "\n".join(lines) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("logs", nargs="+", help="events.csv files from the SD card")
    ap.add_argument("--out", default="sheets", help="folder for the record sheets")
    a = ap.parse_args(argv)
    rows = read_lines(a.logs)
    rows.sort(key=lambda r: r[0])  # files may overlap; time order is what the sheets need
    os.makedirs(a.out, exist_ok=True)
    g = glucose_sheet(rows)
    inj = injection_sheet(rows)
    temp = temperature_sheet(rows)
    al = alarm_sheet(rows)
    write_csv(os.path.join(a.out, "glucose_transfer.csv"), g)
    write_csv(os.path.join(a.out, "injections.csv"), inj)
    write_csv(os.path.join(a.out, "temperature.csv"), temp)
    write_csv(os.path.join(a.out, "alarms.csv"), al)
    text = summary(g, inj, temp, al, rows)
    with open(os.path.join(a.out, "summary.txt"), "w", encoding="utf-8") as f:
        f.write(text)
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
