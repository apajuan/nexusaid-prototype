#!/usr/bin/env python3
"""Virtual bench: run the real hub drivers against the wiring, then break the
wiring on purpose and check the bench notices.

    python3 hardware/bench/run_bench.py          build, run, write RESULTS.md
    python3 hardware/bench/run_bench.py --quick  skip the broken-wiring runs

Needs g++ (C++17) and Python 3.11+. Exit code 0 only if the real design passes
every check and every planted mistake is caught.
"""
import copy
import os
import subprocess
import sys
import tempfile
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "hardware"))
import check_design as cd  # noqa: E402
import export_netlist  # noqa: E402

FW = os.path.join(ROOT, "firmware")
SOURCES = [
    os.path.join(HERE, "bench_main.cpp"),
    os.path.join(HERE, "virtual_board.cpp"),
    *(os.path.join(FW, "hal", "esp", f) for f in ("esp_i2c.cpp", "esp_sensors.cpp", "esp_outputs.cpp", "esp_storage.cpp")),
    os.path.join(FW, "hal", "common", "posix_fs.cpp"),
    *sorted(os.path.join(FW, "app", f) for f in os.listdir(os.path.join(FW, "app")) if f.endswith(".cpp")),
]
INCLUDES = [os.path.join(HERE, "fake_idf"), HERE, *(os.path.join(FW, p) for p in ("app", "hal", "hal/esp", "hal/common"))]


def build(out):
    cmd = ["g++", "-std=c++17", "-O1", "-Wall", "-Wno-unused-function", *(f"-I{i}" for i in INCLUDES), *SOURCES, "-o", out]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stderr)
        sys.exit("bench build failed")


def run(binary, design, tmp):
    path = os.path.join(tmp, "netlist.txt")
    with open(path, "w") as f:
        f.write(export_netlist.export(design))
    r = subprocess.run([binary, path], capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout


# ---------------------------------------------------------------- planted mistakes
# Each one is a mistake that is easy to make with a soldering iron. The bench
# must fail on every one. Pins are named as in design.toml.

def pin(d, part, p, net):
    d["parts"][part]["pins"][p]["net"] = net


def hinge(d, pin_no, a, b):
    for w in d["cables"]["HINGE"]["wires"]:
        if w["pin"] == pin_no:
            w["a"], w["b"] = a, b


def m_swap_sda_scl_hinge(d):
    hinge(d, 3, "SDA_S", "SCL_B")
    hinge(d, 5, "SCL_S", "SDA_B")


def m_hinge_no_3v3(d):
    hinge(d, 1, "NC", "NC")


def m_sht_no_gnd(d):
    pin(d, "SHT4X", "GND", "NC")


def m_base_on_5v(d):
    pin(d, "SHT4X", "VIN", "+5V_BASE")
    pin(d, "INA219", "VCC", "+5V_BASE")


def m_rtc_on_5v(d):
    pin(d, "RTC", "VCC", "+5V_HUB")


def m_sht_power_swapped(d):
    pin(d, "SHT4X", "VIN", "GND")
    pin(d, "SHT4X", "GND", "+3V3_BASE")


def m_sht_on_3vo(d):
    pin(d, "SHT4X", "VIN", "NC")
    pin(d, "SHT4X", "3Vo", "+3V3_BASE")


def m_ina_reversed(d):
    pin(d, "INA219", "VIN+", "VBAT_SENSED")
    pin(d, "INA219", "VIN-", "VBAT_PROT")


def m_ina_same_side(d):
    pin(d, "INA219", "VIN-", "VBAT_PROT")


def m_no_base_pulldown(d):
    del d["parts"]["R_BPD"]


def m_100k_pulldown(d):
    d["parts"]["R_BPD"]["value_ohm"] = 100000


def m_buzzer_reversed(d):
    pin(d, "BZ1", "+", "BUZ_C")
    pin(d, "BZ1", "-", "+3V3")


def m_passive_buzzer(d):
    d["parts"]["BZ1"]["type"] = "piezo"


def m_no_buzzer_caps(d):
    del d["parts"]["C_BZ1"]


def m_q1_ce_swapped(d):
    pin(d, "Q1", "C", "GND")
    pin(d, "Q1", "E", "BUZ_C")


def m_buzzer_wrong_gpio(d):
    pins = d["parts"]["HUB"]["pins"]
    pins["GPIO43"] = pins.pop("GPIO6")  # UART2 plug TXD instead of Sensor AD


def m_i2c_plug_on_5v(d):
    d["parts"]["HUB"]["pins"]["I2C_VCC"]["v"] = 5.0  # the "I2C 3V3 5V" pads left on 5V


def m_sensors_on_uart2(d):
    pins = d["parts"]["HUB"]["pins"]
    pins["GPIO44"] = pins.pop("GPIO8")
    pins["GPIO43"] = pins.pop("GPIO9")


def m_wired_to_tf_pin(d):
    pins = d["parts"]["HUB"]["pins"]
    pins["GPIO12"] = pins.pop("GPIO6")


def m_switch_on_ground(d):
    pin(d, "SW1", "2", "GND")


def m_shunt_bypassed(d):
    pin(d, "PWR", "BAT+", "VBAT_PROT")


def m_cell_minus_on_gnd(d):
    pin(d, "BAT", "-", "GND")


def m_cell_minus_and_gnd_joined(d):
    for p in ("BAT", "PROT"):
        pin(d, p, "-" if p == "BAT" else "B-", "GND")


def m_blue_board_swapped(d):
    p = d["parts"]["PROT"]["pins"]
    p["B-"]["net"], p["OUT-"]["net"] = p["OUT-"]["net"], p["B-"]["net"]


def m_usb_lead_missing(d):
    del d["cables"]["USBC_LEAD"]


def m_strong_pullups(d):
    d["parts"]["RTC"]["pullup_ohm"] = 1000  # extra 1k pull-ups added "to be safe"


MUTATIONS = [
    ("SDA and SCL swapped in the 6-pin hinge plug", m_swap_sda_scl_hinge),
    ("3V3 wire left out of the hinge cable", m_hinge_no_3v3),
    ("SHT4x GND not connected", m_sht_no_gnd),
    ("SHT4x and INA219 fed from 5 V instead of 3V3", m_base_on_5v),
    ("DS3231 fed from the hub's 5 V", m_rtc_on_5v),
    ("SHT4x VIN and GND swapped", m_sht_power_swapped),
    ("3V3 on the SHT4x board's 3Vo pin instead of VIN", m_sht_on_3vo),
    ("INA219 VIN+ and VIN- swapped", m_ina_reversed),
    ("INA219 VIN- on the same side of the shunt as VIN+", m_ina_same_side),
    ("Buzzer transistor base pull-down left out", m_no_base_pulldown),
    ("Buzzer pull-down 100k instead of 10k", m_100k_pulldown),
    ("Buzzer red and black wires swapped", m_buzzer_reversed),
    ("A passive piezo fitted instead of the active buzzer", m_passive_buzzer),
    ("10 uF capacitor at the buzzer left out", m_no_buzzer_caps),
    ("2N5551 put in backwards (collector and emitter swapped)", m_q1_ce_swapped),
    ("Buzzer on the UART2 plug (GPIO43) instead of Sensor AD (GPIO6)", m_buzzer_wrong_gpio),
    ("I2C plug VCC pads left on 5V", m_i2c_plug_on_5v),
    ("Sensor wires on the UART2 plug instead of the I2C plug", m_sensors_on_uart2),
    ("Buzzer wire on a TF slot pin (GPIO12)", m_wired_to_tf_pin),
    ("Rocker switch wired from 5 V to ground", m_switch_on_ground),
    ("IP5306 BAT+ wired before the shunt (INA219 bypassed)", m_shunt_bypassed),
    ("Cell minus wired to GND instead of B- on the blue board", m_cell_minus_on_gnd),
    ("Cell minus, B- and GND all joined (protection bypassed)", m_cell_minus_and_gnd_joined),
    ("B- and OUT- swapped on the blue board", m_blue_board_swapped),
    ("USB-C power lead to the hub missing", m_usb_lead_missing),
    ("Extra 1k pull-ups added on SDA and SCL", m_strong_pullups),
]


# Other sensors that can be fitted without changing the firmware. Each must
# pass every check, like the real design.
def v_addr(addr):
    def f(d):
        d["parts"]["SHT4X"]["i2c"] = [addr]
    return f


def v_sht31(d):
    d["parts"]["SHT4X"].update(what="SHT31-D module", vrange=[2.4, 5.5])


VARIANTS = [
    ("SHT4x with address 0x45", v_addr(0x45)),
    ("SHT4x with address 0x46", v_addr(0x46)),
    ("SHT31 instead of the SHT4x", v_sht31),
]


def first_fail(out):
    """The clearest reason: a wiring fault the board model found, else the first failed check."""
    fails = [line[len("- FAIL: "):] for line in out.splitlines() if line.startswith("- FAIL: ")]
    faults = [f[len("wiring fault: "):] for f in fails if f.startswith("wiring fault: ")]
    shorts = [f for f in faults if f.startswith("Short circuit")]
    if shorts:
        return shorts[0]
    power = out.split("## Buzzer at power-up")[0]
    for line in power.splitlines():  # no power explains everything after it
        if line.startswith("- FAIL: ") and "wiring fault" not in line:
            return "failed: " + line[len("- FAIL: "):]
    faults = [f[len("wiring fault: "):] for f in fails if f.startswith("wiring fault: ")]
    if faults:
        return faults[0]
    return ("failed: " + fails[0]) if fails else ""


def static_catches(d):
    try:
        rep = cd.run_checks(d, cd.read_firmware_pins())
        return bool(rep.failed())
    except Exception:  # a planted mistake can break the rule checker's assumptions
        return True


def main():
    quick = "--quick" in sys.argv
    with open(os.path.join(ROOT, "hardware", "design.toml"), "rb") as f:
        design = tomllib.load(f)
    with tempfile.TemporaryDirectory() as tmp:
        binary = os.path.join(tmp, "bench")
        build(binary)
        code, out = run(binary, design, tmp)
        print(out)
        rows = []
        variants = []
        for name, fn in VARIANTS:
            d = copy.deepcopy(design)
            fn(d)
            c, o = run(binary, d, tmp)
            variants.append((name, c == 0, first_fail(o)))
        if not quick:
            for name, fn in MUTATIONS:
                d = copy.deepcopy(design)
                fn(d)
                c, o = run(binary, d, tmp)
                rows.append((name, c != 0, first_fail(o), static_catches(d)))
    caught = sum(1 for r in rows if r[1])
    lines = ["# Virtual bench results", "",
             "Written by `hardware/bench/run_bench.py`. Do not edit by hand.", "",
             "The real hub drivers (`firmware/hal/esp/esp_i2c.cpp`, `esp_sensors.cpp`, `esp_outputs.cpp`, "
             "`esp_storage.cpp`) run against a model of every part, wired exactly as `hardware/design.toml` says. "
             "See `hardware/bench/README.md` for what is modelled and what is not.", "",
             "## The real wiring", "", out.strip(), ""]
    lines += ["## Other sensors that also work", "",
              "The same firmware, with another sensor in the same place. Each one goes through every check above.", "",
              "| Sensor | Bench |", "| --- | --- |",
              *(f"| {n} | {'all checks pass' if ok else 'FAILED: ' + why} |" for n, ok, why in variants), ""]
    if rows:
        lines += ["## Planted wiring mistakes", "",
                  f"**{caught} of {len(rows)} caught.** Each row is the real design with one mistake put in on purpose. "
                  "The bench must fail on every one; the last column says whether the older rule check "
                  "(`check_design.py`) also catches it.", "",
                  "| Mistake | Bench | First thing the bench reports | Rule check |", "| --- | --- | --- | --- |"]
        for name, ok, why, st in rows:
            lines.append(f"| {name} | {'caught' if ok else 'MISSED'} | {why.replace('|', '/')} | {'caught' if st else 'missed'} |")
        lines.append("")
    with open(os.path.join(HERE, "RESULTS.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    if rows:
        print(f"{caught} of {len(rows)} planted wiring mistakes caught")
        for name, ok, why, _ in rows:
            print(("  caught  " if ok else "  MISSED  ") + name + (f"  -> {why}" if ok else ""))
    for n, ok, why in variants:
        print(f"  variant {'ok' if ok else 'FAILED'}  {n}" + ("" if ok else f"  -> {why}"))
    good = code == 0 and caught == len(rows) and all(v[1] for v in variants)
    print("virtual bench: " + ("all good" if good else "FAILED"))
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
