# Virtual bench

Runs the real hub drivers against the kit's wiring, with no hardware.

    python3 hardware/bench/run_bench.py

It needs g++ and Python 3.11 or newer. It takes about 10 seconds and writes
`RESULTS.md` in this folder.

## How it works

1. `export_netlist.py` turns `hardware/design.toml` into a flat list of parts,
   pins and nets.
2. `bench_main.cpp` is compiled together with the real driver files from
   `firmware/hal/esp/` (`esp_i2c.cpp`, `esp_sensors.cpp`, `esp_outputs.cpp`,
   `esp_storage.cpp`) and the app code. The ESP-IDF headers they include are
   replaced by the small stand-ins in `fake_idf/`.
3. When a driver calls the I2C, PWM (LEDC) or SD functions, the call goes to
   `virtual_board.cpp`. The virtual board looks up what the wiring connects to
   that GPIO and answers the way the real part would.
4. `run_bench.py` then makes 22 copies of the design, each with one wiring
   mistake put in on purpose, and checks that the bench fails on every one.

## What the models cover

| Part | What the model does |
| --- | --- |
| Power path | Battery, fuse, shunt, IP5306, switch, USB-C lead. Works out which nets have 3.3 V or 5 V, finds shorts, and checks every pin against its voltage limit. |
| I2C bus | Adds up the pull-ups each module brings, works out the idle level, rise time (from pin and cable capacitance) and sink current. An unpowered module's pull-up drags the line down. Finds crossed SDA/SCL and address clashes. |
| DS3231 | Register map, BCD time, 24 h mode, OSF (lost power) flag, keeps time on the coin cell while the hub is unplugged. The AT24C32 EEPROM answers at 0x57. |
| SHT4x | Measure command 0xFD, refuses to answer before the 8.3 ms measurement time, serial number 0x89, Sensirion CRC, address 0x44, 0x45 or 0x46. Any command that turns the heater on is a fault. |
| SHT31 | Single-shot command 0x2400, 15 ms, status register, Sensirion CRC. Run as a spare choice; the kit has an SHT4x. |
| INA219 | Config register, PGA range and overflow flag, shunt and bus registers. The shunt voltage comes from the real current along the battery path and the way VIN+ and VIN- are wired. |
| Buzzer | Follows the buzzer GPIO (GPIO6, Sensor AD plug) through the base resistor to the transistor, checks the pull-down keeps it off at power-up (weak pull-up on), the emitter goes to ground, the buzzer is the active kind and the right way round, and the 3V3 rail has its 10 uF. Records every beep the driver plays, with the main loop standing still. |
| microSD | The board's own TF slot. Checks the driver asks for the slot's SPI pins (11, 12, 13) and that nothing of ours is wired to them. (An external SD breakout, if one is ever added back, is checked for pins, power and pull-ups.) |

## What it does not cover

- It is not a circuit simulator. Analogue behaviour (edges, ringing, current
  spikes, coin-cell charging) is in `hardware/spice/` (ngspice). The bench
  uses the same values, and its I2C rise time agrees with ngspice (154 ns).
- The part models are written from datasheets. They are not the makers' own
  models, and real modules can differ (pull-up values, address jumpers).
- The display, touch panel and Bluetooth are not modelled. The bench sets up
  the same buses and pins as `firmware/main/main.cpp` but does not run it.
- The hub board's own parts are modelled only as far as the wiring needs:
  its I2C pull-ups (2.2k, an estimate), the touch chip and expander
  answering on the shared bus, and the TF slot pins. Whether the Sensor AD
  plug's AD pin goes straight to GPIO6 is checked on bench day.
