#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for the headless-prefill gate (issue #205).

The prefill exists to collect the shader blocks no file contains (5 in 3.0.1). On a cache that already holds
them the run names nothing for the whole 40 s cap, is killed, and the step reported that as a failure - so every
update after the first one needed the shader cache deleted first.
"""
import importlib.util
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_setup():
    spec = importlib.util.spec_from_file_location("xc2_setup", ROOT / "tools" / "setup" / "xc2_setup.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class PrefillGateTest(unittest.TestCase):
    def setUp(self):
        self.setup = load_setup()

    def test_the_documented_complete_cache_is_the_archive_plus_the_runtime_blocks(self):
        self.assertEqual(self.setup.COMPLETE_SHADER_CACHE, 12132 + 5)

    def test_an_install_without_a_recorded_size_uses_the_documented_one(self):
        self.assertEqual(self.setup.complete_shader_count({}), self.setup.COMPLETE_SHADER_CACHE)
        self.assertEqual(self.setup.complete_shader_count({"shader_count": 0}), self.setup.COMPLETE_SHADER_CACHE)
        self.assertEqual(self.setup.complete_shader_count({"shader_count": None}), self.setup.COMPLETE_SHADER_CACHE)
        self.assertEqual(self.setup.complete_shader_count({"shader_count": "n/a"}), self.setup.COMPLETE_SHADER_CACHE)

    def test_truncated_manifest_cannot_lower_the_retail_floor(self):
        self.assertEqual(self.setup.prefill_gate(1, {"shader_count": 1}), (False, 12137))

    def test_a_complete_cache_is_skipped(self):
        self.assertEqual(self.setup.prefill_gate(12137, {}), (True, 12137))

    def test_one_block_short_still_runs_the_pass(self):
        self.assertEqual(self.setup.prefill_gate(12136, {}), (False, 12137))

    def test_the_installs_own_size_wins_over_the_documented_one(self):
        # A cache that grew (e.g. a mod shipping shaders) records its own size and keeps being skipped.
        self.assertEqual(self.setup.prefill_gate(13000, {"shader_count": 12500}), (True, 12500))
        # A cache that shrank below that recorded size runs the pass again.
        self.assertEqual(self.setup.prefill_gate(12000, {"shader_count": 12500}), (False, 12500))


if __name__ == "__main__":
    unittest.main()
