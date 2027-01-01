#!/usr/bin/env python3
"""ngspice circuit simulations for the NexusAid kit.

    python3 hardware/spice/sim.py            build the decks, run them, check limits
    python3 hardware/spice/sim.py --plots    also draw PNG plots (needs matplotlib)

Part values come from hardware/design.toml, so the decks follow the wiring.
Each deck is written to hardware/spice/decks/ so it can be opened and run by
hand (ngspice -b decks/<name>.cir). Results and pass/fail go to
hardware/spice/RESULTS.md. Exit code 0 only if every check passes.

Values marked [est] are estimates. They are the reason for the bench day
measurements in docs/BENCH_DAY.md.
"""
import argparse
import math
import os
import re
import subprocess
import sys
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
DECKS = os.path.join(HERE, "decks")
OUT = os.path.join(HERE, "out")
DESIGN = os.path.join(HERE, "..", "design.toml")

# Vendor SPICE models, as published in the standard LTspice/ON Semi libraries.
MODELS = """
.model Q2N5551 NPN(IS=2.511f XTI=3 EG=1.11 VAF=100 BF=242.6 NE=1.249 ISE=2.511f IKF=.3458
+ XTB=1.5 BR=3.197 NC=2 ISC=0 IKR=0 RC=1 CJC=4.883p MJC=.3047 VJC=.75 FC=.5
+ CJE=18.79p MJE=.3416 VJE=.75 TR=1.202n TF=560p ITF=50m VTF=5 XTF=8 RB=10)
.model BSS138 NMOS(LEVEL=1 VTO=1.2 KP=0.3)
.model D1N4148 D(IS=2.52n RS=.568 N=1.752 CJO=4p M=.4 TT=20n BV=100 IBV=100u)
"""

# Estimates that are not in design.toml because they belong to the chip
# inside a module, not to the wiring.
EST = {
    "esp_ron": 30.0,        # [est] ESP32-S3 output low, drive strength 2 (about 20 mA at 0.6 V)
    "slave_ron": 60.0,      # [est] SHT4x/INA219 SDA low driver (spec: 3 mA at 0.4 V max = 133 ohm)
    "esp_wpu": 45e3,        # [ds] ESP32-S3 internal weak pull-up, typical
    "cable_cc_pf_m": 20.0,  # [est] SDA to SCL coupling per metre in a 6-core cable
    "rail_ohm": 0.10,       # [est] hub 3V3 rail: regulator output plus header and wire
    "rail_nh": 100.0,       # [est] 10 cm of wire from the header to the protoboard
    "hub_cin_uf": 47.0,     # [est] capacitance on the hub's 5 V input (no schematic published)
    "hub_c33_uf": 22.0,     # [est] capacitance on the hub's 3.3 V rail
    "ldo_drop_v": 1.1,      # [est] if the board uses an AMS1117-type 3.3 V regulator
    "hub_33_share": 0.55,   # [est] share of hub current that goes through the 3.3 V regulator
    "bod_v": 2.9,           # [est] ESP32-S3 brown-out level 7 (about 2.9-3.0 V)
    "coin_ohm": 15.0,       # [est] CR2032 internal resistance
    "batt_wire_ohm": 0.02,  # [est] tabs and leads
    "cell_nom_v": 3.6,      # [ds] average cell voltage over a discharge
}

LIMITS = {
    "i2c_tr_std_ns": 1000,   # I2C spec (NXP UM10204), standard mode 100 kHz, 30% to 70%
    "i2c_tr_fast_ns": 300,   # fast mode 400 kHz
    "i2c_tf_ns": 300,
    "i2c_vol": 0.4,          # spec VOL at 3 mA
    "esp_vil": 0.25 * 3.3,   # ESP32-S3 input low max (ds: 0.25 x VDD)
    "esp_vih": 0.75 * 3.3,   # ESP32-S3 input high min (ds: 0.75 x VDD)
    "gpio_ma": 20.0,         # ESP32-S3 per pin, comfortable
    "q1_ic_ma": 600.0,       # 2N5551 absolute maximum collector current
    "usb_vbus_min": 4.75,    # USB 2.0 minimum at the device
    "ina_range_mv": 320.0,   # INA219 PGA /8
}


def load_design():
    with open(DESIGN, "rb") as f:
        return tomllib.load(f)


def run(name, text):
    os.makedirs(DECKS, exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(DECKS, name + ".cir")
    with open(path, "w") as f:
        f.write(text)
    p = subprocess.run(["ngspice", "-b", path], capture_output=True, text=True, cwd=OUT)
    out = p.stdout + p.stderr
    vals = {}
    for m in re.finditer(r"^\s*(\w+)\s*=\s*([-+]?[0-9.]+(?:e[-+]?\d+)?)", out, re.M | re.I):
        vals[m.group(1).lower()] = float(m.group(2))
    if p.returncode != 0 or "error" in out.lower() and not vals:
        raise RuntimeError(f"ngspice failed on {name}:\n{out[-2000:]}")
    return vals


class Results:
    def __init__(self):
        self.rows = []      # (section, text, ok)
        self.notes = []     # (section, text)

    def check(self, section, ok, text):
        self.rows.append((section, bool(ok), text))
        return ok

    def note(self, section, text):
        self.notes.append((section, text))


# ---------------------------------------------------------------- I2C

def buz_gpio(d):
    return next((p for p, a in d["parts"]["HUB"]["pins"].items() if a["net"] == "BUZ_DRV"), "GPIO?")


def board_pullup(d):
    """The hub board's own SDA/SCL pull-up, if its I2C bus is the sensor bus."""
    return d["parts"]["HUB"].get("board_pullup_ohm")


def hub_pf(d, scale):
    return d["buses"]["sensor_i2c"]["pin_pf"].get("HUB", 10) * scale


def i2c_deck(d, case, cable_m, pin_pf, pf_per_m, scale=1):
    parts = d["parts"]
    seg = 5
    r_seg = d["cables"]["HINGE"]["ohm_per_m_each"] * cable_m / seg
    c_seg = pf_per_m * cable_m / seg
    c_lid = hub_pf(d, scale) + pin_pf   # hub board (touch, expander, traces) + DS3231
    c_base = pin_pf * 2     # SHT4x + INA219
    lines = [f"* I2C sensor bus, {case}", MODELS,
             "V3 vdd 0 3.3",
             f"Rrtc vdd hub {parts['RTC']['pullup_ohm']}",
             f"Rsht vdd b {parts['SHT4X']['pullup_ohm']}",
             f"Rina vdd b {parts['INA219']['pullup_ohm']}",
             f"Chub hub 0 {c_lid}p"]
    if board_pullup(d):
        lines.append(f"Rbrd vdd hub {board_pullup(d)}")
    prev = "hub"
    for i in range(seg):
        nxt = "b" if i == seg - 1 else f"n{i}"
        lines += [f"Rc{i} {prev} {nxt} {r_seg}", f"Cc{i} {nxt} 0 {c_seg}p"]
        prev = nxt
    # SHT4x board: a BSS138 level shifter with its own pull-up on the chip's side
    lines += [f"Mls b vdd chip chip BSS138", f"Rchip vdd chip {parts['SHT4X']['pullup_chip_ohm']}", f"Cchip chip 0 {pin_pf}p"]
    lines += [f"Cb b 0 {c_base}p",
              ".model SWM SW(Ron=1 Roff=1G Vt=0.5 Vh=0.1)",
              # ESP32 pulls low from 2 to 7 us; a base sensor pulls low from 15 to 20 us
              "Vm ctl 0 PULSE(0 1 2u 1n 1n 5u 100u)",
              "Vs ctl2 0 PULSE(0 1 15u 1n 1n 5u 100u)",
              f"S1 hub hd ctl 0 SWM", f"Rd1 hd 0 {EST['esp_ron']}",
              f"S2 b bd ctl2 0 SWM", f"Rd2 bd 0 {EST['slave_ron']}",
              ".tran 2n 30u",
              f".meas tran tf_hub TRIG v(hub) VAL={0.7*3.3} FALL=1 TARG v(hub) VAL={0.3*3.3} FALL=1",
              f".meas tran tr_hub TRIG v(hub) VAL={0.3*3.3} RISE=1 TARG v(hub) VAL={0.7*3.3} RISE=1",
              f".meas tran tr_far TRIG v(b) VAL={0.3*3.3} RISE=1 TARG v(b) VAL={0.7*3.3} RISE=1",
              ".meas tran vol_hub FIND v(hub) AT=6u",
              ".meas tran vol_far_by_hub FIND v(b) AT=6u",
              ".meas tran vol_chip FIND v(chip) AT=6u",
              ".meas tran chip_high FIND v(chip) AT=13u",
              ".meas tran vol_slave FIND v(b) AT=19u",
              ".meas tran vol_slave_at_hub FIND v(hub) AT=19u",
              ".meas tran vhigh FIND v(hub) AT=13u",
              ".control", "run", f"wrdata i2c_{case} v(hub) v(b)", ".endc", ".end"]
    return "\n".join(lines) + "\n"


def i2c_xtalk_deck(d, cable_m, pin_pf, pf_per_m, cc_pf_m):
    parts = d["parts"]
    seg = 5
    r_seg = d["cables"]["HINGE"]["ohm_per_m_each"] * cable_m / seg
    c_seg = pf_per_m * cable_m / seg
    cc_seg = cc_pf_m * cable_m / seg
    g = 1 / parts["RTC"]["pullup_ohm"] + 1 / parts["SHT4X"]["pullup_ohm"] + 1 / parts["INA219"]["pullup_ohm"]
    if board_pullup(d):
        g += 1 / board_pullup(d)
    rp = 1 / g
    L = ["* I2C crosstalk: SCL edge into a high SDA line", "V3 vdd 0 3.3"]
    for line in ("sda", "scl"):
        L += [f"R{line}p vdd {line}0 {rp}", f"C{line}h {line}0 0 {hub_pf(d, 1) + pin_pf}p"]
        for i in range(seg):
            L += [f"R{line}{i} {line}{i} {line}{i+1} {r_seg}", f"C{line}{i} {line}{i+1} 0 {c_seg}p"]
        L += [f"C{line}b {line}{seg} 0 {pin_pf*2}p"]
    for i in range(1, seg + 1):
        L.append(f"Cx{i} sda{i} scl{i} {cc_seg}p")
    L += [".model SWM SW(Ron=1 Roff=1G Vt=0.5 Vh=0.1)",
          "Vm ctl 0 PULSE(0 1 2u 1n 1n 5u 100u)",
          f"S1 scl0 sd ctl 0 SWM", f"Rd sd 0 {EST['esp_ron']}",
          ".tran 1n 12u",
          ".meas tran sda_min_near MIN v(sda0) FROM=1.9u TO=6u",
          f".meas tran sda_min_far MIN v(sda{seg}) FROM=1.9u TO=6u",
          f".meas tran sda_max_far MAX v(sda{seg}) FROM=6.9u TO=12u",
          f".meas tran dip_ns TRIG v(sda{seg}) VAL={LIMITS['esp_vih']} FALL=1 TARG v(sda{seg}) VAL={LIMITS['esp_vih']} RISE=1",
          ".control", "run", f"wrdata i2c_xtalk v(sda0) v(sda{seg}) v(scl0)", ".endc", ".end"]
    return "\n".join(L) + "\n"


def sim_i2c(d, R):
    bus = d["buses"]["sensor_i2c"]
    pin_pf = max(v for k, v in bus["pin_pf"].items() if k != "HUB")
    cable = d["cables"]["HINGE"]
    cases = [("nominal", cable["length_m"], pin_pf, cable["pf_per_m"], 1),
             ("worst", 1.0, 2 * pin_pf, 150, 2)]   # [est] twice the cable, double pin and board capacitance, poor cable
    sec = "I2C sensor bus"
    for case, m, pf, ppm, scale in cases:
        v = run(f"i2c_{case}", i2c_deck(d, case, m, pf, ppm, scale))
        tr = max(v["tr_hub"], v["tr_far"]) * 1e9
        tf = v["tf_hub"] * 1e9
        label = f"{case} ({m} m cable, {pf} pF per pin, {ppm} pF/m)"
        R.check(sec, tr <= LIMITS["i2c_tr_std_ns"], f"{label}: rise time {tr:.0f} ns (100 kHz limit {LIMITS['i2c_tr_std_ns']} ns)")
        if case == "nominal":
            R.note(sec, f"At 400 kHz the limit is {LIMITS['i2c_tr_fast_ns']} ns; nominal rise is {tr:.0f} ns, so "
                        f"{'fast mode would also work' if tr <= LIMITS['i2c_tr_fast_ns'] else 'stay at 100 kHz'}.")
        R.check(sec, tf <= LIMITS["i2c_tf_ns"], f"{label}: fall time {tf:.0f} ns (limit {LIMITS['i2c_tf_ns']} ns)")
        R.check(sec, v["vol_hub"] <= LIMITS["i2c_vol"] and v["vol_far_by_hub"] <= LIMITS["esp_vil"],
                f"{label}: ESP32 pulls low to {v['vol_hub']*1000:.0f} mV, far end sees {v['vol_far_by_hub']*1000:.0f} mV")
        R.check(sec, v["vol_slave_at_hub"] <= LIMITS["esp_vil"],
                f"{label}: a base sensor pulls low to {v['vol_slave']*1000:.0f} mV, the ESP32 sees "
                f"{v['vol_slave_at_hub']*1000:.0f} mV (reads low below {LIMITS['esp_vil']:.2f} V)")
        R.check(sec, v["vol_chip"] <= 0.3 * 3.3 and v["chip_high"] >= 0.7 * 3.3,
                f"{label}: behind the SHT4x board's level shifter the chip sees {v['vol_chip']*1000:.0f} mV low and {v['chip_high']:.2f} V high")
        R.check(sec, v["vhigh"] >= LIMITS["esp_vih"], f"{label}: idle high level {v['vhigh']:.2f} V")
    v = run("i2c_xtalk", i2c_xtalk_deck(d, cable["length_m"], pin_pf, cable["pf_per_m"], EST["cable_cc_pf_m"]))
    dip = min(v["sda_min_near"], v["sda_min_far"])
    glitch = v.get("dip_ns")
    R.check(sec, dip >= LIMITS["esp_vih"] or (glitch is not None and glitch * 1e9 < 87),
            f"crosstalk: when SCL falls, SDA dips to {dip:.2f} V"
            + (f" for {glitch*1e9:.0f} ns" if glitch else "")
            + f" (reads high above {LIMITS['esp_vih']:.2f} V; the I2C driver ignores glitches under 87 ns)")
    R.note(sec, "Keep the GND wire between SDA and SCL in the hinge cable (pins 3, 4, 5). It lowers the coupling below "
                f"the {EST['cable_cc_pf_m']:.0f} pF/m used here. A dip while SCL is falling is harmless anyway: SDA is "
                "only read while SCL is high.")


# ---------------------------------------------------------------- buzzer

def buzzer_deck(d, name, local_cap=True, rpd=None, boot=False):
    """The active buzzer makes its own tone. Seen from the circuit it is a load
    that is switched on for a whole beep, drawn here as a resistor."""
    parts = d["parts"]
    rpd = rpd or parts["R_BPD"]["value_ohm"]
    L = [f"* Buzzer driver {name}", MODELS,
         "Vreg reg 0 3.3",
         f"Rrail reg r1 {EST['rail_ohm']}", f"Lrail r1 r2 {EST['rail_nh']}n",
         "Vsr r2 v3 0",
         f"Rbase_pd b 0 {rpd}",
         "Vsb bb b 0",
         f"Rb g bb {parts['R_BASE']['value_ohm']}",
         "Q1 cq b 0 Q2N5551", "Vsc c cq 0",
         f"Rbuz v3 c {3.3 / parts['BZ1']['on_ma'] * 1000:.0f}",
         f"Rbz v3 c {parts['R_BZ']['value_ohm']}",
         "Bbuz bz 0 V=v(v3)-v(c)"]
    if local_cap:
        L += ["Cl1 v3 0 10u", "Cl2 v3 0 100n"]
    if boot:
        # GPIO not driven yet; worst case the pin has its weak pull-up on.
        L[L.index(next(x for x in L if x.startswith("Rbuz")))] = "* buzzer left out: all the leak goes through the 1k"
        L += [f"Rwpu reg g {EST['esp_wpu']}", ".tran 1u 2m",
              ".meas tran ic_boot FIND i(Vsc) AT=1.9m",
              ".meas tran vb_boot FIND v(b) AT=1.9m",
              ".meas tran vbuz_boot FIND v(bz) AT=1.9m"]
    else:
        L += ["Vg gs 0 PULSE(0 3.3 0.2m 10n 10n 1m 4m)", f"Rg gs g {EST['esp_ron']}",
              ".tran 20n 2m",
              ".meas tran ib_max MAX i(Vsb)",
              ".meas tran ic_on FIND i(Vsc) AT=1.1m",
              ".meas tran vce_on FIND v(c) AT=1.1m",
              ".meas tran vbuz_on FIND v(bz) AT=1.1m",
              ".meas tran vbuz_off FIND v(bz) AT=1.9m",
              ".meas tran rail_min MIN v(v3)"]
    L += [".control", "run", f"wrdata buzzer_{name} v(c) v(v3) i(Vsc)", ".endc", ".end"]
    return "\n".join(L) + "\n"


def sim_buzzer(d, R):
    sec = "Buzzer driver (3.3 V)"
    gpio = buz_gpio(d)
    v = run("buzzer_beep", buzzer_deck(d, "beep"))
    R.check(sec, v["ib_max"] * 1000 <= LIMITS["gpio_ma"], f"{gpio} gives {v['ib_max']*1000:.1f} mA to the base (limit {LIMITS['gpio_ma']:.0f} mA)")
    R.check(sec, v["ic_on"] * 1000 <= LIMITS["q1_ic_ma"], f"the transistor switches {v['ic_on']*1000:.0f} mA, buzzer at {d['parts']['BZ1']['on_ma']} mA [est] plus the 1k (2N5551 max {LIMITS['q1_ic_ma']:.0f} mA)")
    R.check(sec, v["vce_on"] <= 0.3, f"transistor fully on, Vce {v['vce_on']*1000:.0f} mV")
    R.check(sec, v["vbuz_on"] >= 3.0, f"the buzzer gets {v['vbuz_on']:.2f} V during a beep (it already sounds at 1.5 V)")
    R.check(sec, v["vbuz_off"] <= 0.1, f"between beeps the buzzer gets {v['vbuz_off']:.2f} V (silent)")
    R.check(sec, v["rail_min"] >= 3.2, f"3V3 rail stays above {v['rail_min']:.2f} V")
    v = run("buzzer_no_local_cap", buzzer_deck(d, "no_local_cap", local_cap=False))
    R.note(sec, f"Without the 10 uF + 100 nF at the driver, the 3V3 rail dips to {v['rail_min']:.2f} V when a beep starts.")
    for rpd in (d["parts"]["R_BPD"]["value_ohm"], 100000):
        v = run(f"buzzer_boot_{rpd//1000}k", buzzer_deck(d, f"boot_{rpd//1000}k", rpd=rpd, boot=True))
        txt = (f"boot, {gpio} not driven and (worst case) its weak pull-up on, {rpd//1000}k pull-down: base at {v['vb_boot']:.2f} V, "
               f"leak {v['ic_boot']*1000:.3f} mA, {v['vbuz_boot']:.2f} V across the buzzer")
        if rpd == d["parts"]["R_BPD"]["value_ohm"]:
            R.check(sec, v["vbuz_boot"] <= 0.1, txt + " (silent)")
        else:
            R.note(sec, txt + ": enough to sound at power-up, which is why the design uses "
                              f"{d['parts']['R_BPD']['value_ohm']//1000}k" if v["vbuz_boot"] > 1 else txt + " (silent)")


# ---------------------------------------------------------------- power path

def power_deck(d, name, p_in_w=None, i_charge=None):
    parts = d["parts"]
    rint = parts["BAT"]["cell_ir_ohm"] / parts["BAT"]["cells"]
    L = [f"* Power path, {name}",
         "Vb cell 0 3.7",
         f"Rint cell p1 {rint}",
         f"Rw p1 p2 {EST['batt_wire_ohm']}",
         f"Rf p2 prot {parts['F1']['resistance_ohm']}",
         # The switch transistors sit in the minus wire; seen from the kit's ground that is the same drop here.
         f"Rfet prot fused {parts['PROT']['fet_ohm']}",
         f"Rsh fused sensed {parts['SHUNT']['value_ohm']}"]
    if i_charge is not None:
        L.append(f"Ich 0 fused {i_charge}")   # the blue board's charger, between OUT- and B+
        if p_in_w:
            L.append(f"Bin sensed 0 I = {p_in_w} / max(v(sensed), 1.0)")
        L += [".op", ".control", "op", "print i(Vb)", "print v(fused)-v(sensed)", ".endc", ".end"]
        return "\n".join(L) + "\n"
    # IP5306 battery side as a constant-power load
    L.append(f"Bin sensed 0 I = {p_in_w} / max(v(sensed), 1.0)")
    L += [".dc Vb 2.8 4.2 0.002",
          f".meas dc voc_stop WHEN v(sensed)={parts['PWR']['uvlo_v']} CROSS=1",
          ".meas dc i_at_37 FIND i(Vb) WHEN v(cell)=3.7",
          ".meas dc vsh_at_37 FIND par('v(fused)-v(sensed)') WHEN v(cell)=3.7",
          ".meas dc vsh_at_32 FIND par('v(fused)-v(sensed)') WHEN v(cell)=3.2",
          ".meas dc vbus_at_37 FIND v(sensed) WHEN v(cell)=3.7",
          ".control", "run", f"wrdata power_{name} v(sensed) i(Vb)", ".endc", ".end"]
    return "\n".join(L) + "\n"


def holdup_deck(d, i_hub):
    i33 = i_hub * EST["hub_33_share"]               # a linear regulator passes the same current
    i5 = i_hub - i33
    L = ["* Hub supply when the 5 V lead is pulled or the switch is turned off",
         "Vs src 0 5.05",
         ".model SWM SW(Ron=0.15 Roff=1G Vt=0.5 Vh=0.1)",
         "Vc ctl 0 PWL(0 1 1m 1 1.0001m 0)",
         "S1 src vbus ctl 0 SWM",
         f"Cin vbus 0 {EST['hub_cin_uf']}u",
         f"R5 vbus 0 {5.0 / i5:.3f}",
         f"Breg v33 0 I = -min({i33 * 20}, max(0, (v(vbus) - {EST['ldo_drop_v']} - v(v33)) * 20))",
         f"C33 v33 0 {EST['hub_c33_uf']}u",
         f"R33 v33 0 {3.3 / i33:.3f}",
         ".ic v(v33)=3.3 v(vbus)=5.05",
         ".tran 1u 3m",
         f".meas tran t_bod WHEN v(v33)={EST['bod_v']} FALL=1",
         ".meas tran v33_before FIND v(v33) AT=0.9m",
         ".control", "run", "wrdata holdup v(vbus) v(v33)", ".endc", ".end"]
    return "\n".join(L) + "\n"


def coin_deck(vcc):
    L = [f"* DS3231 module coin cell charging path, VCC {vcc} V", MODELS,
         f"Vcc vcc 0 {vcc}",
         "R1 vcc a 200",
         "D1 a k D1N4148",
         "Vsi k k2 0",
         f"Rcell k2 cellp {EST['coin_ohm']}",
         "Vcell cellp 0 3.0",
         ".dc Vcell 2.5 3.3 0.01",
         ".meas dc i_25 FIND i(Vsi) AT=2.5",
         ".meas dc i_28 FIND i(Vsi) AT=2.8",
         ".meas dc i_30 FIND i(Vsi) AT=3.0",
         ".meas dc i_32 FIND i(Vsi) AT=3.2",
         ".control", "run", f"wrdata coin_{str(vcc).replace('.', 'v')} i(Vsi)", ".endc", ".end"]
    return "\n".join(L) + "\n"


def runtime_hours(d, p_out_w, stop_pct):
    b = d["parts"]["BAT"]
    wh = b["cells"] * b["cell_mah"] / 1000 * EST["cell_nom_v"] * (1 - stop_pct / 100)
    return wh * d["parts"]["PWR"]["boost_eff"] / p_out_w


def percent_from_ocv(v):
    table = [(3.00, 0), (3.30, 2), (3.50, 5), (3.62, 10), (3.67, 20), (3.71, 30), (3.75, 40),
             (3.79, 50), (3.85, 60), (3.92, 70), (4.00, 80), (4.10, 90), (4.20, 100)]   # same table as firmware battery.cpp
    if v <= table[0][0]:
        return 0
    for (va, pa), (vb, pb) in zip(table, table[1:]):
        if v <= vb:
            return pa + (v - va) * (pb - pa) / (vb - va)
    return 100


def sim_power(d, R):
    parts = d["parts"]
    hub = parts["HUB"]["current_5v_ma"]
    vout = parts["PWR"]["pins"]["VOUT"]["v"]
    eff = parts["PWR"]["boost_eff"]
    lead = d["cables"]["USBC_LEAD"]
    r_out = parts["SW1"]["contact_ohm"] + 2 * lead["ohm_per_m_each"] * lead["length_m"]
    sec = "Power path"
    peak_ma = hub["screen_on"] + 100 + 30   # [est] screen on + SD card write + buzzer, at 5 V
    stops = {}
    for name, ma in (("screen_on", hub["screen_on"]), ("screen_dim", hub["screen_dim"]),
                     ("screen_off", hub["screen_off"]), ("peak", peak_ma)):
        vbus = vout - ma / 1000 * r_out
        p_in = vout * ma / 1000 / eff
        v = run(f"power_{name}", power_deck(d, name, p_in_w=p_in))
        stop = v.get("voc_stop", 0.0)
        stops[name] = stop
        pct = percent_from_ocv(stop)
        R.check(sec, vbus >= LIMITS["usb_vbus_min"], f"{name} ({ma} mA at 5 V): hub gets {vbus:.2f} V after the switch and lead (USB minimum {LIMITS['usb_vbus_min']} V)")
        R.check(sec, abs(v["vsh_at_32"]) * 1000 <= LIMITS["ina_range_mv"],
                f"{name}: INA219 shunt {v['vsh_at_37']*1000:.0f} mV at 3.7 V, {v['vsh_at_32']*1000:.0f} mV at 3.2 V (range {LIMITS['ina_range_mv']:.0f} mV)")
        R.note(sec, f"{name}: the IP5306 stops at {parts['PWR']['uvlo_v']} V on its pin, which happens when the cells rest at "
                    f"{stop:.2f} V, about {pct:.0f}% left in the cell (cell current {v['i_at_37']*-1000:.0f} mA at 3.7 V)")
    R.check(sec, percent_from_ocv(stops["screen_on"]) < 20,
            f"with the screen on, the kit shuts down at about {percent_from_ocv(stops['screen_on']):.0f}%: below the 20% low battery alarm, so the alarm always comes first")
    # The blue board charges the cell. The hub should be off; this shows what happens if it is not.
    ich = parts["PROT"]["charge_a"]
    got = {}
    for name, p_in in (("charge_hub_off", None), ("charge_hub_on", vout * hub["screen_on"] / 1000 / eff)):
        run(f"power_{name}", power_deck(d, name, i_charge=ich, p_in_w=p_in))
        out = subprocess.run(["ngspice", "-b", os.path.join(DECKS, f"power_{name}.cir")], capture_output=True, text=True, cwd=OUT).stdout
        m = re.search(r"i\(vb\)\s*=\s*([-0-9.e+]+)", out)
        got[name] = float(m.group(1)) * 1000 if m else float("nan")
    R.check(sec, got["charge_hub_off"] >= 950, f"charging with the hub off: the cell gets {got['charge_hub_off']:.0f} mA")
    R.note(sec, f"Charging with the hub on: the cell gets only {got['charge_hub_on']:.0f} mA at 3.7 V, because the hub takes the rest. "
                "The charger never sees its current drop to the 100 mA that ends a charge, so it never finishes. Switch the hub off first.")
    R.note(sec, f"The blue board turns the difference between 5 V and the cell into heat: about {(5 - 3.7) * ich:.1f} W at 3.7 V. "
                "Keep it off the cell, and keep the lid open while charging.")
    trip = parts["PROT"]["trip_v"] / parts["PROT"]["fet_ohm"]
    i_max = vout * peak_ma / 1000 / eff / parts["PWR"]["uvlo_v"]
    R.check(sec, trip >= 2 * i_max, f"highest cell current {i_max:.2f} A (peak load, nearly empty cell); the protection trips at about {trip:.1f} A [est]")
    cut = parts["PWR"]["cutoff_ma"]
    R.check(sec, hub["screen_off"] >= 2 * cut,
            f"IP5306 auto-off: hub draws about {hub['screen_off']} mA with the screen off [est], {hub['screen_off'] / cut:.1f} times the {cut} mA cut-off. Measure on bench day")
    rpath = (parts["BAT"]["cell_ir_ohm"] / parts["BAT"]["cells"] + EST["batt_wire_ohm"] + parts["F1"]["resistance_ohm"]
             + parts["PROT"]["fet_ohm"] + parts["SHUNT"]["value_ohm"])
    with open(os.path.join(HERE, "..", "..", "firmware", "app", "config_defaults.h"), encoding="utf-8") as f:
        fw_r = float(re.search(r"kPackPathOhms = ([0-9.]+)f", f.read()).group(1))
    R.check(sec, abs(rpath - fw_r) <= 0.02, f"resistance from the cell to the INA219 bus pin is {rpath:.2f} ohm in this model; the firmware "
                                            f"undoes the drop with kPackPathOhms = {fw_r:.2f}. Measure on bench day")
    # 3V3 over the hinge
    i_base_ma = parts["SHT4X"]["current_ma"] + parts["INA219"]["current_ma"]
    drop_mv = i_base_ma * 2 * d["cables"]["HINGE"]["ohm_per_m_each"] * d["cables"]["HINGE"]["length_m"]
    R.check(sec, drop_mv < 50, f"3V3 to the base over the hinge: {i_base_ma:.1f} mA loses {drop_mv:.2f} mV")
    # hold-up
    v = run("holdup", holdup_deck(d, hub["screen_on"] / 1000))
    t = (v["t_bod"] - 1e-3) * 1e6
    R.note(sec, f"When the 5 V is pulled, the ESP32 has about {t:.0f} us before brown-out [est capacitors]. Far too short "
                "to finish a flash or SD write, which is why the log is written to LittleFS first (power-loss safe) "
                "and copied to the SD card later.")
    R.check(sec, t < 5000, f"hold-up after unplug: {t:.0f} us (the firmware does not rely on any warning)")
    # runtime
    sec2 = "Battery runtime [est]"
    p = {k: vout * hub[k] / 1000 for k in ("screen_on", "screen_dim", "screen_off")}
    stop_pct = percent_from_ocv(stops["screen_off"])
    for k in p:
        R.note(sec2, f"{k.replace('_', ' ')} all the time: {runtime_hours(d, p[k], percent_from_ocv(stops[k])):.0f} hours")
    mix = 0.10 * p["screen_on"] + 0.15 * p["screen_dim"] + 0.75 * p["screen_off"]
    R.note(sec2, f"typical day (screen on 10%, dim 15%, off 75%): {runtime_hours(d, mix, stop_pct):.0f} hours per charge "
                 f"with {parts['BAT']['cells']} x {parts['BAT']['cell_mah']} mAh cell(s)")
    return stops


def sim_coin(d, R):
    sec = "DS3231 coin cell"
    rtc = d["parts"]["RTC"]
    res = {}
    for vcc in (3.3, 5.0):
        v = run(f"coin_{vcc}", coin_deck(vcc))
        res[vcc] = v
        R.note(sec, f"module charge path at VCC {vcc} V pushes into the cell: "
                    f"{v['i_32']*1e6:.1f} uA at 3.2 V, {v['i_30']*1e6:.0f} uA at 3.0 V, {v['i_28']*1e6:.0f} uA at 2.8 V, {v['i_25']*1e3:.2f} mA at 2.5 V")
    i30 = res[3.3]["i_30"] * 1e6
    R.check(sec, not rtc.get("coin_charge_path", True),
            f"the 200 ohm resistor of the module's charge path is removed (with it, even at 3.3 V a CR2032 at 3.0 V gets {i30:.0f} uA; "
            "lithium coin cells must not be charged)")


# ---------------------------------------------------------------- report

def write_results(R, path):
    secs = []
    for s, _, _ in R.rows:
        if s not in secs:
            secs.append(s)
    for s, _ in R.notes:
        if s not in secs:
            secs.append(s)
    n_ok = sum(1 for _, ok, _ in R.rows if ok)
    L = ["# Circuit simulation results", "",
         "Written by `hardware/spice/sim.py` (ngspice). Do not edit by hand.", "",
         f"**{n_ok} of {len(R.rows)} checks pass.** Values marked [est] are estimates; "
         "docs/BENCH_DAY.md lists how to measure them.", ""]
    for s in secs:
        L += [f"## {s}", ""]
        for sec, ok, text in R.rows:
            if sec == s:
                L.append(f"- {'PASS' if ok else 'FAIL'}: {text}")
        for sec, text in R.notes:
            if sec == s:
                L.append(f"- Note: {text}")
        L.append("")
    L += ["## Estimates used", "", "| Name | Value |", "| --- | --- |"]
    L += [f"| {k} | {v} |" for k, v in EST.items()]
    with open(path, "w") as f:
        f.write("\n".join(L) + "\n")


def plots():
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("matplotlib not installed; skipping plots")
        return

    def load(name):
        rows = []
        with open(os.path.join(OUT, name)) as f:
            for line in f:
                rows.append([float(x) for x in line.split()])
        return list(zip(*rows))

    os.makedirs(os.path.join(HERE, "plots"), exist_ok=True)
    figs = []
    c = load("i2c_nominal")
    fig, ax = plt.subplots(figsize=(7, 3.2))
    ax.plot([t * 1e6 for t in c[0]], c[1], label="SDA at the hub")
    ax.plot([t * 1e6 for t in c[2]], c[3], label="SDA at the base sensors", linestyle="--")
    ax.axhline(LIMITS["esp_vih"], color="grey", lw=0.8)
    ax.axhline(LIMITS["esp_vil"], color="grey", lw=0.8)
    ax.set_xlabel("time (us)"); ax.set_ylabel("volts"); ax.set_title("I2C sensor bus, 50 cm hinge cable")
    ax.legend(loc="center right"); figs.append((fig, "i2c.png"))
    c = load("buzzer_beep")
    fig, ax = plt.subplots(figsize=(7, 3.2))
    ax.plot([t * 1e3 for t in c[0]], [a - b for a, b in zip(c[3], c[1])])
    ax.set_xlabel("time (ms)"); ax.set_ylabel("volts across buzzer"); ax.set_title("Buzzer switched on and off, 3.3 V")
    figs.append((fig, "buzzer.png"))
    fig, ax = plt.subplots(figsize=(7, 3.2))
    for name in ("screen_on", "screen_off", "peak"):
        c = load(f"power_{name}")
        ax.plot(c[0], c[1], label=name.replace("_", " "))
    ax.axhline(3.0, color="grey", lw=0.8)
    ax.set_xlabel("cell rest voltage (V)"); ax.set_ylabel("IP5306 battery pin (V)")
    ax.set_title("Voltage the charge board sees"); ax.legend(); figs.append((fig, "power.png"))
    fig, ax = plt.subplots(figsize=(7, 3.2))
    for vcc in ("3v3", "5v0"):
        c = load(f"coin_{vcc}")
        ax.semilogy(c[0], [max(abs(i) * 1e6, 1e-3) for i in c[1]], label=f"VCC {vcc.replace('v', '.')} V")
    ax.set_xlabel("coin cell voltage (V)"); ax.set_ylabel("current into cell (uA)")
    ax.set_title("DS3231 module charge path (before removing its resistor)"); ax.legend(); figs.append((fig, "coin.png"))
    for fig, name in figs:
        fig.tight_layout()
        fig.savefig(os.path.join(HERE, "plots", name), dpi=110)
    print("plots written to hardware/spice/plots/")


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--plots", action="store_true")
    a = ap.parse_args(argv)
    d = load_design()
    R = Results()
    sim_i2c(d, R)
    sim_buzzer(d, R)
    sim_power(d, R)
    sim_coin(d, R)
    write_results(R, os.path.join(HERE, "RESULTS.md"))
    for s, ok, t in R.rows:
        print(f"  {'ok  ' if ok else 'FAIL'}  [{s}] {t}")
    for s, t in R.notes:
        print(f"  note  [{s}] {t}")
    bad = [r for r in R.rows if not r[1]]
    print(f"\n{len(R.rows) - len(bad)} of {len(R.rows)} simulation checks pass")
    if a.plots:
        plots()
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
