#!/usr/bin/env python3
"""Host check of src/script_v3_str.c (v3 strings): compiled with gcc against a
stub vm.h, so only the table logic is tested."""
import os, shutil, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(os.path.dirname(here))
with tempfile.TemporaryDirectory() as d:
    with open(os.path.join(d, "vm.h"), "w") as f:
        f.write('#include <stdint.h>\n#define V3_STR_MAX 15\n'
                'char *v3_str(uint8_t id, uint8_t make);\n'
                'uint8_t v3_str_op(uint8_t sub, uint8_t id, uint8_t a, uint8_t b);\n')
    exe = os.path.join(d, "t")
    shutil.copy(os.path.join(root, "src", "script_v3_str.c"), d)   # (so "vm.h" is the stub)
    subprocess.check_call(["gcc", "-I" + d, "-o", exe, os.path.join(here, "v3_str_host.c"),
                           os.path.join(d, "script_v3_str.c")])
    out = subprocess.check_output([exe]).decode().strip()
    assert out == "ok", out
print("ok")
sys.exit(0)
