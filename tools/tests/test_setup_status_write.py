#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for the setup status writer.

status.json is what the launcher polls for its progress bar; nothing else reads it. A file that cannot be
replaced - locked by the polling launcher, held by an antivirus scan, or marked read-only - used to raise
out of write_status() and fail the whole run with "Setting up... failed (exit code: 1)" while every build
step had succeeded (issue #202, 2026-12-07).
"""
import importlib.util
import json
import os
import pathlib
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_setup():
    spec = importlib.util.spec_from_file_location("xc2_setup", ROOT / "tools" / "setup" / "xc2_setup.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class StatusWriteTest(unittest.TestCase):
    def setUp(self):
        self.setup = load_setup()
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.install = pathlib.Path(self.tmp.name)
        self.runner = self.setup.Runner(self.install, dry=False)
        self.status_path = self.install / "setup" / "status.json"

    def read_status(self):
        return json.loads(self.status_path.read_text(encoding="utf-8"))

    def test_writes_status_json_atomically(self):
        self.runner.write_status(state="running", step="doctor")
        self.assertEqual(self.read_status()["step"], "doctor")
        self.assertFalse((self.install / "setup" / "status.tmp").exists())

    def test_a_locked_status_file_does_not_fail_the_step(self):
        locked = PermissionError(5, "Access is denied")
        with mock.patch.object(self.runner, "log") as log:
            with mock.patch("os.replace", side_effect=locked):
                with mock.patch("time.sleep"):
                    self.runner.write_status(state="running", step="ingest")
                    # end_step is what raised out of main() in the report: it must still report success.
                    self.assertTrue(self.runner.end_step("ingest", 0.0, True, "the game files are already installed"))
        self.assertEqual(self.runner.status["steps"][-1]["state"], "done")
        self.assertIn("status:", str(log.call_args_list[0].args[0]))

    def test_retries_and_recovers(self):
        real = os.replace
        calls = []

        def flaky(src, dst):
            calls.append(dst)
            if len(calls) < 3:
                raise PermissionError(5, "Access is denied")
            return real(src, dst)

        with mock.patch("time.sleep"):
            with mock.patch("os.replace", side_effect=flaky):
                self.runner.write_status(state="running", step="doctor")
        self.assertEqual(len(calls), 3)
        self.assertEqual(self.read_status()["step"], "doctor")
        self.assertFalse(self.runner._status_warned)

    def test_the_warning_is_written_once_per_failure_streak(self):
        with mock.patch.object(self.runner, "log") as log:
            with mock.patch("os.replace", side_effect=PermissionError(5, "Access is denied")):
                with mock.patch("time.sleep"):
                    for _ in range(4):
                        self.runner.write_status(state="running")
        self.assertEqual(len(log.call_args_list), 1)

    def test_dry_run_touches_nothing(self):
        dry = self.setup.Runner(self.install, dry=True)
        dry.write_status(state="running", step="doctor")
        self.assertFalse(self.status_path.exists())


if __name__ == "__main__":
    unittest.main()
