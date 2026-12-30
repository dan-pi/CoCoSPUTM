#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Host check of src/script_v3_str.c (v3 strings): compiled with gcc against a
stub vm.h, so only the table logic is tested.
"""
import os, shutil, subprocess, sys, tempfile, unittest


def run_check():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(os.path.dirname(here))
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "save_v3.h"), "w") as f:
            f.write('#include <stdint.h>\n'
                    '#define V3_STR_N 14\n'
                    'typedef struct { uint8_t id, size; char *p; } v3_str_t;\n'
                    'extern v3_str_t v3_str_tab[V3_STR_N];\n')
        with open(os.path.join(d, "vm.h"), "w") as f:
            f.write('#include <stdint.h>\n'
                    'char *v3_str(uint8_t id);\nchar *v3_str_cat(char *dest, char *end, uint8_t id);\n'
                    'uint8_t v3_str_op(uint8_t sub, uint8_t id, uint8_t a, uint8_t b);\n'
                    'void v3_str_name(uint8_t id, const char *text);\n'
                    'uint8_t v3_str_size(uint8_t id);\n')
        exe = os.path.join(d, "t")
        shutil.copy(os.path.join(root, "src", "script_v3_str.c"), d)   # (so "vm.h" is the stub)
        subprocess.check_call(["gcc", "-I" + d, "-o", exe, os.path.join(here, "v3_str_host.c"),
                               os.path.join(d, "script_v3_str.c")])
        out = subprocess.check_output([exe]).decode().strip()
        assert out == "ok", out


class V3StrTest(unittest.TestCase):
    def test_v3_str(self):
        run_check()


if __name__ == "__main__":
    run_check()
    print("ok")
    sys.exit(0)
