#!/usr/bin/env python3
"""Tests of tools/recording_download.py: which recording --latest takes.

    python3 tools/test_recording_download.py

No device and no "websockets" package: only the order of the names is tested.
"""
import os
import sys
import types
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.modules.setdefault("websockets", types.ModuleType("websockets"))
import recording_download  # noqa: E402


class OrderTest(unittest.TestCase):
    def test_names_in_the_order_they_were_recorded(self):
        in_order = [
            "log-19700101-000512.csv",   # before 2.1.1, the clock not set
            "log-boot9-000345.csv",
            "log-boot12-000020.csv",
            "log-boot12-000345.csv",
            "log-boot12-1000345.csv",
            "log-20261204-184909.csv",
            "log-20261204-184909-1.csv",
            "log-20261204-184909-2.csv",
            "log-20261221-090000.csv",
        ]
        shuffled = sorted(in_order, reverse=True)
        self.assertEqual(sorted(shuffled, key=recording_download.name_order), in_order)

    def test_a_name_of_ones_own_is_never_the_latest(self):
        names = ["zebra.csv", "log-20261221-090000.csv", "log-copy.csv"]
        self.assertEqual(max(names, key=recording_download.name_order), "log-20261221-090000.csv")


if __name__ == "__main__":
    unittest.main(verbosity=2)
