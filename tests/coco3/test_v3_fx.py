#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Host check of src/script_v3_fx.c (v3 room effects): compiled with gcc against
stubs for the drawing calls; each effect has to reach the whole picture.
"""
import os, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(os.path.dirname(here))
with tempfile.TemporaryDirectory() as d:
    for name, body in (("platform.h", "#include <stdint.h>\nvoid video_fill_rect(uint8_t,uint16_t,uint16_t,uint16_t,uint16_t,uint8_t);\nvoid platform_wait_vsync(void);\n"),
                       ("actorgfx.h", "#include <stdint.h>\nvoid comp_restore(uint8_t,uint8_t,uint8_t,uint8_t,uint8_t);\n")):
        with open(os.path.join(d, name), "w") as f:
            f.write(body)
    exe = os.path.join(d, "t")
    subprocess.check_call(["gcc", "-I" + d, "-o", exe, os.path.join(here, "v3_fx_host.c"),
                           os.path.join(root, "src", "script_v3_fx.c")])
    out = subprocess.check_output([exe]).decode().strip()
    assert out == "ok", out
print("ok")
sys.exit(0)
