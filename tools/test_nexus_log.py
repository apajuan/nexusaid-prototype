"""Tests for nexus_log.py. Run: python3 -m unittest test_nexus_log.py"""
import os
import tempfile
import unittest

import nexus_log

HERE = os.path.dirname(os.path.abspath(__file__))
SAMPLE = os.path.join(HERE, "samples", "events.csv")


class SampleLog(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = nexus_log.read_lines([SAMPLE])

    def test_glucose(self):
        g = nexus_log.glucose_sheet(self.rows)
        self.assertEqual([r["Record no."] for r in g], [51, 52, 53, 54])
        self.assertEqual(g[1]["Hub value (mg/dL)"], "101")
        # Taken while the hub was off: arrives after power-on, with its own meter time.
        self.assertEqual(g[1]["Meter time"], "2026-12-15 06:55:30")
        self.assertGreater(g[1]["Seconds from meter result to hub"], 120)
        self.assertEqual(g[3]["Sample"], "control")

    def test_injections(self):
        inj = nexus_log.injection_sheet(self.rows)
        self.assertEqual(len(inj), 2)
        self.assertEqual(inj[0]["Saved once?"], "yes")
        self.assertIn("switched off and on after", inj[0]["Notes"])
        self.assertEqual(inj[1]["Saved once?"], "removed by Undo")

    def test_alarms(self):
        al = nexus_log.alarm_sheet(self.rows)
        names = [r["Alarm"] for r in al]
        self.assertIn("TEMP_WARM", names)
        warm = al[names.index("TEMP_WARM")]
        self.assertEqual(warm["Level"], "high")
        self.assertTrue(warm["Ended"])

    def test_temperature(self):
        t = nexus_log.temperature_sheet(self.rows)
        self.assertGreater(len(t), 50)
        self.assertEqual(max(float(r["Hub (C)"]) for r in t), 33.0)


class Robustness(unittest.TestCase):
    def write(self, text):
        f = tempfile.NamedTemporaryFile("w", suffix=".csv", delete=False)
        f.write(text)
        f.close()
        self.addCleanup(os.remove, f.name)
        return f.name

    def test_duplicates_across_files_counted_once(self):
        a = self.write("time,event,detail...\n2026-12-15 08:00:00,INJECTION,tap,dose=none\n")
        b = self.write("2026-12-15 08:00:00,INJECTION,tap,dose=none\n2026-12-15 09:00:00,INJECTION,tap,dose=none\n")
        rows = nexus_log.read_lines([a, b])
        self.assertEqual(len(nexus_log.injection_sheet(rows)), 2)

    def test_cut_line_and_garbage_skipped(self):
        p = self.write("2026-12-15 08:00:00,GLUCOSE,blood,99,mg/dL,seq=5,meter_time=2026-12-15 07:59:00\n"
                       "2026-12-15 08:0\n\x00\x00\nnot a line\n")
        rows = nexus_log.read_lines([p])
        self.assertEqual(len(rows), 1)

    def test_missing_record_numbers_reported(self):
        p = self.write("2026-12-15 08:00:00,GLUCOSE,blood,99,mg/dL,seq=5,meter_time=2026-12-15 07:59:00\n"
                       "2026-12-15 09:00:00,GLUCOSE,blood,120,mg/dL,seq=8,meter_time=2026-12-15 08:59:00\n")
        g = nexus_log.glucose_sheet(nexus_log.read_lines([p]))
        self.assertEqual([r["Received?"] for r in g], ["yes", "NO", "NO", "yes"])

    def test_main_writes_all_sheets(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(nexus_log.main([SAMPLE, "--out", d]), 0)
            for n in ("glucose_transfer.csv", "injections.csv", "temperature.csv", "alarms.csv", "summary.txt"):
                self.assertTrue(os.path.getsize(os.path.join(d, n)) > 0, n)


if __name__ == "__main__":
    unittest.main()
