# Circuit simulation results

Written by `hardware/spice/sim.py` (ngspice). Do not edit by hand.

**42 of 42 checks pass.** Values marked [est] are estimates; docs/BENCH_DAY.md lists how to measure them.

## I2C sensor bus

- PASS: nominal (0.5 m cable, 10 pF per pin, 70 pF/m): rise time 103 ns (100 kHz limit 1000 ns)
- PASS: nominal (0.5 m cable, 10 pF per pin, 70 pF/m): fall time 3 ns (limit 300 ns)
- PASS: nominal (0.5 m cable, 10 pF per pin, 70 pF/m): ESP32 pulls low to 86 mV, far end sees 86 mV
- PASS: nominal (0.5 m cable, 10 pF per pin, 70 pF/m): a base sensor pulls low to 166 mV, the ESP32 sees 166 mV (reads low below 0.82 V)
- PASS: nominal (0.5 m cable, 10 pF per pin, 70 pF/m): idle high level 3.30 V
- PASS: worst (1.0 m cable, 20 pF per pin, 150 pF/m): rise time 283 ns (100 kHz limit 1000 ns)
- PASS: worst (1.0 m cable, 20 pF per pin, 150 pF/m): fall time 8 ns (limit 300 ns)
- PASS: worst (1.0 m cable, 20 pF per pin, 150 pF/m): ESP32 pulls low to 86 mV, far end sees 86 mV
- PASS: worst (1.0 m cable, 20 pF per pin, 150 pF/m): a base sensor pulls low to 166 mV, the ESP32 sees 166 mV (reads low below 0.82 V)
- PASS: worst (1.0 m cable, 20 pF per pin, 150 pF/m): idle high level 3.30 V
- PASS: crosstalk: when SCL falls, SDA dips to 3.05 V (reads high above 2.47 V; the I2C driver ignores glitches under 87 ns)
- Note: At 400 kHz the limit is 300 ns; nominal rise is 103 ns, so fast mode would also work.
- Note: Keep the GND wire between SDA and SCL in the hinge cable (pins 3, 4, 5). It lowers the coupling below the 20 pF/m used here. A dip while SCL is falling is harmless anyway: SDA is only read while SCL is high.

## Piezo buzzer driver (3.3 V)

- PASS: 2700 Hz: GPIO6 gives 2.7 mA to the base (limit 20 mA)
- PASS: 2700 Hz: collector peak 162 mA while the piezo charges (2N5551 max 600 mA)
- PASS: 2700 Hz: transistor fully on, Vce 18 mV
- PASS: 2700 Hz: piezo sees 3.28 V peak to peak each cycle
- PASS: 2700 Hz: 3V3 rail stays above 3.29 V with the local capacitors
- PASS: 3100 Hz: GPIO6 gives 2.7 mA to the base (limit 20 mA)
- PASS: 3100 Hz: collector peak 162 mA while the piezo charges (2N5551 max 600 mA)
- PASS: 3100 Hz: transistor fully on, Vce 18 mV
- PASS: 3100 Hz: piezo sees 3.28 V peak to peak each cycle
- PASS: 3100 Hz: 3V3 rail stays above 3.29 V with the local capacitors
- PASS: 2200 Hz: GPIO6 gives 2.7 mA to the base (limit 20 mA)
- PASS: 2200 Hz: collector peak 162 mA while the piezo charges (2N5551 max 600 mA)
- PASS: 2200 Hz: transistor fully on, Vce 18 mV
- PASS: 2200 Hz: piezo sees 3.28 V peak to peak each cycle
- PASS: 2200 Hz: 3V3 rail stays above 3.29 V with the local capacitors
- PASS: without the 1k across the piezo the swing falls to 0.00 V (confirms the 1k is needed; this case is meant to look bad)
- PASS: boot, GPIO6 not driven and (worst case) its weak pull-up on, 10k pull-down: base at 0.59 V, collector current 0.019 mA (silent)
- Note: 2700 Hz: average draw from 3V3 while sounding 1.8 mA
- Note: 3100 Hz: average draw from 3V3 while sounding 1.8 mA
- Note: 2200 Hz: average draw from 3V3 while sounding 1.8 mA
- Note: Without the 10 uF + 100 nF at the driver, the 3V3 rail dips to 2.96 V on each edge. Keep the capacitors.
- Note: boot, GPIO6 not driven and (worst case) its weak pull-up on, 100k pull-down: base at 0.72 V, collector current 3.197 mA: the transistor turns on and the buzzer clicks at power-up, which is why the design uses 10k

## Power path

- PASS: screen_on (520 mA at 5 V): hub gets 5.02 V after the switch and lead (USB minimum 4.75 V)
- PASS: screen_on: INA219 shunt 85 mV at 3.7 V, 99 mV at 3.2 V (range 320 mV)
- PASS: screen_dim (520 mA at 5 V): hub gets 5.02 V after the switch and lead (USB minimum 4.75 V)
- PASS: screen_dim: INA219 shunt 85 mV at 3.7 V, 99 mV at 3.2 V (range 320 mV)
- PASS: screen_off (170 mA at 5 V): hub gets 5.08 V after the switch and lead (USB minimum 4.75 V)
- PASS: screen_off: INA219 shunt 27 mV at 3.7 V, 31 mV at 3.2 V (range 320 mV)
- PASS: peak (650 mA at 5 V): hub gets 5.01 V after the switch and lead (USB minimum 4.75 V)
- PASS: peak: INA219 shunt 107 mV at 3.7 V, 126 mV at 3.2 V (range 320 mV)
- PASS: with the screen on, the kit shuts down at about 1%: below the 20% low battery alarm, so the alarm always comes first
- PASS: charging at 2.1 A: shunt -210 mV, inside the INA219 range
- PASS: IP5306 auto-off: hub draws about 170 mA with the screen off [est], 3.8 times the 45 mA cut-off. Measure on bench day
- PASS: 3V3 to the base over the hinge: 1.8 mA loses 0.16 mV
- PASS: hold-up after unplug: 225 us (the firmware does not rely on any warning)
- Note: screen_on: the IP5306 stops at 3.0 V on its pin, which happens when the cells rest at 3.17 V, about 1% left in the pack (pack current 847 mA at 3.7 V)
- Note: screen_dim: the IP5306 stops at 3.0 V on its pin, which happens when the cells rest at 3.17 V, about 1% left in the pack (pack current 847 mA at 3.7 V)
- Note: screen_off: the IP5306 stops at 3.0 V on its pin, which happens when the cells rest at 3.06 V, about 0% left in the pack (pack current 270 mA at 3.7 V)
- Note: peak: the IP5306 stops at 3.0 V on its pin, which happens when the cells rest at 3.21 V, about 1% left in the pack (pack current 1070 mA at 3.7 V)
- Note: Resistance from the cells to the INA219 bus pin is 0.168 ohm in this model; the firmware uses kPackPathOhms = 0.18 to undo the drop. Close enough; bench day can refine it.
- Note: When the 5 V is pulled, the ESP32 has about 225 us before brown-out [est capacitors]. Far too short to finish a flash or SD write, which is why the log is written to LittleFS first (power-loss safe) and copied to the SD card later.

## DS3231 coin cell

- PASS: the 200 ohm resistor of the module's charge path is removed (with it, even at 3.3 V a CR2032 at 3.0 V gets 2 uA; lithium coin cells must not be charged)
- Note: module charge path at VCC 3.3 V pushes into the cell: 0.0 uA at 3.2 V, 2 uA at 3.0 V, 98 uA at 2.8 V, 1.00 mA at 2.5 V
- Note: module charge path at VCC 5.0 V pushes into the cell: 5289.9 uA at 3.2 V, 6185 uA at 3.0 V, 7084 uA at 2.8 V, 8.44 mA at 2.5 V

## Battery runtime [est]

- Note: screen on all the time: 9 hours
- Note: screen dim all the time: 9 hours
- Note: screen off all the time: 28 hours
- Note: typical day (screen on 10%, dim 15%, off 75%): 19 hours per charge with 3 x 2600 mAh cells

## Estimates used

| Name | Value |
| --- | --- |
| esp_ron | 30.0 |
| slave_ron | 60.0 |
| esp_wpu | 45000.0 |
| cable_cc_pf_m | 20.0 |
| rail_ohm | 0.1 |
| rail_nh | 100.0 |
| hub_cin_uf | 47.0 |
| hub_c33_uf | 22.0 |
| ldo_drop_v | 1.1 |
| hub_33_share | 0.55 |
| bod_v | 2.9 |
| coin_ohm | 15.0 |
| batt_wire_ohm | 0.02 |
| cell_nom_v | 3.6 |
