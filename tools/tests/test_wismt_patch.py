# SPDX-License-Identifier: GPL-3.0-or-later
"""Compiles and runs xc2/tests/test_wismt_patch.cpp (NS1 -> NS2 .wismt SPCH transplant & zlib inflate)."""

from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cpp_env import compiler_hint, ensure_msvc_env  # noqa: E402  (needs sys.path first)

REPO = Path(__file__).resolve().parents[2]
TEST_SRC = REPO / "xc2" / "tests" / "test_wismt_patch.cpp"
PATCH_SRC = REPO / "third_party" / "fefw-recomp" / "runtime" / "src" / "services" / "wismt_patch.cpp"
PATCH_INC = PATCH_SRC.parent


def _find_compiler() -> tuple[str, list[str]] | None:
    for name in ("clang++", "g++"):
        exe = shutil.which(name)
        if exe:
            return exe, ["-std=c++20", "-O2", "-Wall", "-Wextra"]
    exe = shutil.which("clang-cl")
    if exe:
        return exe, ["/std:c++20", "/O2", "/EHsc"]
    return None


class WismtPatchCppTests(unittest.TestCase):
    def test_wismt_patch_suite(self) -> None:
        comp = _find_compiler()
        if comp is None:
            self.skipTest("no C++20 compiler (clang++/g++/clang-cl) on PATH")
        exe, flags = comp
        with tempfile.TemporaryDirectory() as td:
            out_bin = Path(td) / ("test_wismt_patch.exe" if os.name == "nt" else "test_wismt_patch")
            if Path(exe).stem.lower() == "clang-cl":
                cmd = [exe, *flags, f"/I{PATCH_INC}", str(TEST_SRC), str(PATCH_SRC), f"/Fe:{out_bin}"]
            else:
                cmd = [exe, *flags, f"-I{PATCH_INC}", str(TEST_SRC), str(PATCH_SRC), "-o", str(out_bin)]
            env_status = ensure_msvc_env()
            build = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(
                build.returncode,
                0,
                msg=f"compile failed ({compiler_hint(env_status)}):\n{build.stdout}\n{build.stderr}",
            )

            # Generate a multi-pattern payload compressed with standard zlib (dynamic Huffman + backreferences).
            raw = (b"HCPS\xf2\x03\x00\x00" + bytes((i * 37 + (i >> 3)) & 0xFF for i in range(4096))) * 8
            raw += b"A" * 5000 + b"XYZ123" * 400
            raw_path = Path(td) / "vec.raw"
            z_path = Path(td) / "vec.z"
            raw_path.write_bytes(raw)
            z_path.write_bytes(zlib.compress(raw, level=9))

            run = subprocess.run([str(out_bin), str(raw_path), str(z_path)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, msg=f"test failed:\n{run.stdout}\n{run.stderr}")


if __name__ == "__main__":
    unittest.main()
