#!/usr/bin/env python3
"""Turn hardware/design.toml into the flat netlist the virtual bench reads.

    python3 export_netlist.py [design.toml] > netlist.txt

One record per line:
    PART  <part> <model>
    PARAM <part> <key> <number>
    PIN   <part> <pin> <net> <kind> <vmax or -> <volts out or ->
    WIRE  <cable> <pin> <net on one end> <net on the other end> <signal>
    CABLE <cable> <length m> <pF per m> <ohm per m>
    BUSPF <part> <pF>

The model says which simulation model the bench uses for the part. It comes
from what the part is (its "what" text and fields), not from its name, so a
renamed part still gets the right model.
"""
import sys
import tomllib


def model_of(name, p):
    what = p.get("what", "")
    if "gpio_max_v" in p:
        return "esp32s3_board"
    if "DS3231" in what:
        return "ds3231_module"
    if "SHT4x" in what:
        return "sht4x_module"
    if "SHT31" in what:
        return "sht31_module"
    if "INA219" in what and "i2c" in p:
        return "ina219_module"
    if "microSD" in what:
        return "microsd_breakout"
    if "vceo" in p:
        return "npn"
    if p.get("type") == "active":
        return "active_buzzer"
    if p.get("type") == "piezo":
        return "piezo"
    if "value_uf" in p:
        return "capacitor"
    if "trip_v" in p:
        return "protector"
    if "cells" in p:
        return "battery"
    if "contact_ohm" in p:
        return "switch"
    if "rating_a" in p:
        return "fuse"
    if "shunt" in what.lower() and "value_ohm" in p and "i2c" not in p:
        return "shunt"
    if "value_ohm" in p:
        return "resistor"
    if "cutoff_ma" in p:
        return "ip5306"
    return "unknown"


def export(d):
    out = []
    for name, p in d["parts"].items():
        out.append(f"PART {name} {model_of(name, p)}")
        for k, v in p.items():
            if isinstance(v, bool):
                out.append(f"PARAM {name} {k} {int(v)}")
            elif isinstance(v, (int, float)):
                out.append(f"PARAM {name} {k} {v}")
            elif isinstance(v, list) and v and all(isinstance(x, (int, float)) for x in v):
                for i, x in enumerate(v):
                    out.append(f"PARAM {name} {k}.{i} {x}")
            elif isinstance(v, dict) and k == "current_5v_ma":
                for kk, x in v.items():
                    out.append(f"PARAM {name} {k}.{kk} {x}")
        for pin, a in p.get("pins", {}).items():
            vmax = a.get("vmax", "-")
            v = a.get("v", "-")
            out.append(f"PIN {name} {pin} {a['net']} {a['kind']} {vmax} {v}")
    for cname, c in d.get("cables", {}).items():
        out.append(f"CABLE {cname} {c.get('length_m', 0)} {c.get('pf_per_m', 0)} {c.get('ohm_per_m_each', 0)}")
        for i, w in enumerate(c["wires"]):
            sig = w["signal"].replace(" ", "_")
            out.append(f"WIRE {cname} {w.get('pin', i + 1)} {w['a']} {w['b']} {sig}")
    for bus in d.get("buses", {}).values():
        for part, pf in bus.get("pin_pf", {}).items():
            out.append(f"BUSPF {part} {pf}")
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    path = sys.argv[1] if len(sys.argv) > 1 else __file__.rsplit("/", 2)[0] + "/design.toml"
    with open(path, "rb") as f:
        sys.stdout.write(export(tomllib.load(f)))
