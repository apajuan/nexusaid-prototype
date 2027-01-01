#!/usr/bin/env python3
"""Tests for check_design.py: the real design must pass, and each planted
wiring mistake must be caught by the check written for it.

    python3 -m unittest test_check_design -v
"""
import copy
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_design as cd  # noqa: E402

BASE = cd.load()
FW = cd.read_firmware_pins()


def failures(d=None, fw=None):
    r = cd.run_checks(d if d is not None else BASE, fw if fw is not None else FW)
    return [text for _, ok, text in r.items if not ok]


def mutate():
    return copy.deepcopy(BASE)


class RealDesign(unittest.TestCase):
    def test_all_checks_pass(self):
        self.assertEqual(failures(), [])

    def test_firmware_file_was_read(self):
        for key in ("kBuzzerGpio", "kSensorSda", "kSensorScl", "kSdMode", "kTouchIntGpio", "kSensorsOnTouchBus"):
            self.assertIn(key, FW)


class PlantedMistakes(unittest.TestCase):
    def assertCaught(self, fails, *words):
        hit = [f for f in fails if all(w in f for w in words)]
        self.assertTrue(hit, f"no failure mentions {words}; failures were {fails}")

    def test_sda_scl_swapped_on_hinge(self):
        d = mutate()
        w = d["cables"]["HINGE"]["wires"]
        w[2]["b"], w[4]["b"] = "SCL_B", "SDA_B"
        f = failures(d)
        self.assertCaught(f, "SHT4X SDA is on the sensor bus SDA")
        self.assertCaught(f, "INA219 SCL is on the sensor bus SCL")

    def test_sht4x_on_5v(self):
        d = mutate()
        d["parts"]["SHT4X"]["pins"]["VIN"]["net"] = "+5V_BASE"
        f = failures(d)
        self.assertCaught(f, "SHT4X runs from 5.1 V")

    def test_no_base_resistor(self):
        d = mutate()
        del d["parts"]["R_BASE"]
        d["parts"]["HUB"]["pins"]["GPIO6"]["net"] = "BUZ_B"
        f = failures(d)
        self.assertCaught(f, "base resistor")

    def test_firmware_pin_differs_from_wiring(self):
        fw = dict(FW, kBuzzerGpio=5)
        self.assertCaught(failures(fw=fw), "GPIO6", "kBuzzerGpio")

    def test_firmware_i2c_speed_differs(self):
        fw = dict(FW, kSensorI2cHz=400000)
        self.assertCaught(failures(fw=fw), "bus speed")

    def test_shared_bus_left_at_400k(self):
        fw = dict(FW, kTouchI2cHz=400000)
        self.assertCaught(failures(fw=fw), "shared bus runs at 400000")

    def test_firmware_thinks_sensors_have_own_bus(self):
        fw = dict(FW, kSensorsOnTouchBus=False)
        self.assertCaught(failures(fw=fw), "kSensorsOnTouchBus")

    def test_firmware_still_on_sd_breakout(self):
        fw = dict(FW, kSdMode="SdMode::Sdmmc1Bit")
        self.assertCaught(failures(fw=fw), "TF slot")

    def test_buzzer_on_touch_int_pin(self):
        d = mutate()
        pins = d["parts"]["HUB"]["pins"]
        pins["GPIO4"] = pins.pop("GPIO6")
        f = failures(d, dict(FW, kBuzzerGpio=4))
        self.assertCaught(f, "GPIO4 is not used by the screen")

    def test_5v_on_hinge_spare(self):
        d = mutate()
        d["cables"]["HINGE"]["wires"][5].update(a="+5V_HUB", b="+5V_BASE")
        self.assertCaught(failures(d), "pin 6 spare is unconnected")

    def test_buzzer_on_strapping_pin(self):
        d = mutate()
        pins = d["parts"]["HUB"]["pins"]
        pins["GPIO0"] = pins.pop("GPIO6")
        f = failures(d, dict(FW, kBuzzerGpio=0))
        self.assertCaught(f, "GPIO0 is not a strapping pin")

    def test_buzzer_on_native_usb_pin(self):
        d = mutate()
        pins = d["parts"]["HUB"]["pins"]
        pins["GPIO19"] = pins.pop("GPIO6")
        f = failures(d, dict(FW, kBuzzerGpio=19))
        self.assertCaught(f, "GPIO19 is not used by native USB")

    def test_buzzer_on_screen_pin(self):
        d = mutate()
        pins = d["parts"]["HUB"]["pins"]
        pins["GPIO5"] = pins.pop("GPIO6")
        f = failures(d, dict(FW, kBuzzerGpio=5))
        self.assertCaught(f, "GPIO5 is not used by the screen")

    def test_two_parts_same_address(self):
        d = mutate()
        d["parts"]["SHT4X"]["i2c"] = [0x40]
        self.assertCaught(failures(d), "address 0x40 used once")

    def test_ina219_wired_backwards(self):
        d = mutate()
        p = d["parts"]["INA219"]["pins"]
        p["VIN+"]["net"], p["VIN-"]["net"] = "VBAT_SENSED", "VBAT_PROT"
        self.assertCaught(failures(d), "VIN+ on the battery side")

    def test_pullups_too_strong(self):
        d = mutate()
        d["parts"]["RTC"]["pullup_ohm"] = 1000
        self.assertCaught(failures(d), "pull-ups in parallel")

    def test_power_on_3vo_instead_of_vin(self):
        d = mutate()
        p = d["parts"]["SHT4X"]["pins"]
        p["VIN"]["net"], p["3Vo"]["net"] = "NC", "+3V3_BASE"
        self.assertCaught(failures(d), "SHT4X.VIN left unconnected")

    def test_bus_too_long(self):
        d = mutate()
        d["cables"]["HINGE"]["length_m"] = 5.0
        f = failures(d)
        self.assertCaught(f, "bus capacitance")

    def test_bus_too_fast_for_pullups(self):
        d = mutate()
        d["buses"]["sensor_i2c"]["hz"] = 400000
        d["cables"]["HINGE"]["length_m"] = 4.0
        f = failures(d)
        self.assertCaught(f, "rise time")
        self.assertCaught(f, "bus speed")

    def test_sda_scl_shorted(self):
        d = mutate()
        d["cables"]["HINGE"]["wires"][4]["b"] = "SDA_B"
        self.assertCaught(failures(d), "SDA and SCL are separate")

    def test_switch_before_charger(self):
        d = mutate()
        d["parts"]["SW1"]["pins"]["1"]["net"] = "VBAT_SENSED"
        self.assertCaught(failures(d), "switch on the 5 V side")

    def test_cell_minus_on_ground(self):
        d = mutate()
        d["parts"]["BAT"]["pins"]["-"]["net"] = "GND"
        self.assertCaught(failures(d), "cell minus goes only to B-")

    def test_three_cells_again(self):
        d = mutate()
        d["parts"]["BAT"]["cells"] = 3
        self.assertCaught(failures(d), "one cell")

    def test_cell_too_small_for_the_charger(self):
        d = mutate()
        d["parts"]["BAT"]["cell_mah"] = 1200
        self.assertCaught(failures(d), "within half the cell's capacity")

    def test_fuse_too_small(self):
        d = mutate()
        d["parts"]["F1"]["rating_a"] = 1
        self.assertCaught(failures(d), "under 75%")

    def test_black_board_port_open(self):
        d = mutate()
        d["parts"]["PWR"]["usb_covered"] = False
        self.assertCaught(failures(d), "USB-C port is covered")

    def test_buzzer_without_resistor(self):
        d = mutate()
        del d["parts"]["R_BZ"]
        self.assertCaught(failures(d), "1k across the buzzer")

    def test_passive_buzzer(self):
        d = mutate()
        d["parts"]["BZ1"]["type"] = "piezo"
        self.assertCaught(failures(d), "active buzzer")

    def test_sensor_wire_skips_the_cable(self):
        d = mutate()
        d["parts"]["SHT4X"]["pins"]["SDA"]["net"] = "SDA_S"
        self.assertCaught(failures(d), "net SDA_S stays on one side")

    def test_dangling_net(self):
        d = mutate()
        d["parts"]["RTC"]["pins"]["SQW"] = {"net": "RTC_INT", "kind": "gpio_in"}
        self.assertCaught(failures(d), "net RTC_INT connects 1 pins")

    def test_rtc_on_5v_charges_coin_cell(self):
        d = mutate()
        d["parts"]["RTC"]["pins"]["VCC"]["net"] = "+5V_HUB"
        f = failures(d)
        self.assertCaught(f, "DS3231 module at 5.1 V")

    def test_coin_charge_resistor_left_in(self):
        d = mutate()
        d["parts"]["RTC"]["coin_charge_path"] = True
        self.assertCaught(failures(d), "charge resistor removed")

    def test_no_buzzer_decoupling(self):
        d = mutate()
        del d["parts"]["C_BZ1"]
        self.assertCaught(failures(d), "10 uF and 100 nF")


if __name__ == "__main__":
    unittest.main()
