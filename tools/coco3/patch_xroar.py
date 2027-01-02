#!/usr/bin/env python3
"""Add CoCo 3 walkthrough debugger hooks to an XRoar 1.13.1 source tree."""

import argparse
from pathlib import Path


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Unexpected XRoar source around {old!r}")
    return text.replace(old, new, 1)


def patch(source):
    files = {name: (source / name).read_text() for name in
             ("machine.h", "gdb.c", "coco3.c", "rsdos.c")}
    rsdos = files["rsdos.c"]
    anchor = "static uint8_t rsdos_write(struct cart *c, uint16_t A, bool P2, bool R2, uint8_t D) {"
    files["rsdos.c"] = replace_once(rsdos, anchor, anchor + """
	/* The walkthrough has no AdLib cartridge. Do not turn its probe into a
	 * floppy HALT through the RS-DOS latch's mirrored addresses. */
	if (P2 && !R2 && (A == 0xff50 || A == 0xff51) &&
	    getenv("SPUTM_XROAR_NO_OPL_MIRROR")) return D;
""")
    files["machine.h"] = replace_once(
        files["machine.h"], "\tvoid (*dump_ram)(struct machine *m, FILE *fd);",
        "\tvoid (*dump_ram)(struct machine *m, FILE *fd);\n\tunsigned debug_address_limit;\n"
        "\tint (*debug_capture)(struct machine *m, const char *path);\n"
        "\tint (*debug_key)(struct machine *m, int key);")
    gdb = files["gdb.c"]
    gdb = replace_once(gdb, '#include "xroar.h"',
                       '#include "xroar.h"\n#include "vdrive.h"\n#include "snapshot.h"')
    anchor = 'static void general_query(struct gdb_interface_private *gip, char *args) {'
    gdb = replace_once(gdb, anchor, anchor + """
	if (strncmp(args, "CoCoKey:", 8) == 0 && gip->machine->debug_key) {
		char *end = NULL;
		long key = strtol(args + 8, &end, 16);
		int ok = end && *end == '\\0' && key >= 0 && key <= 255 &&
		         gip->machine->debug_key(gip->machine, (int)key);
		send_packet_string(gip, ok ? "OK" : "E00");
		return;
	}
	if (strncmp(args, "CoCoDisk:", 9) == 0 && gip->machine->debug_address_limit) {
		xroar_insert_disk_file(0, args + 9);
		send_packet_string(gip, vdrive_disk_in_drive(xroar.vdrive_interface, 0) ? "OK" : "E00");
		return;
	}
	if (strncmp(args, "CoCoShot:", 9) == 0 && gip->machine->debug_capture) {
		send_packet_string(gip, gip->machine->debug_capture(gip->machine, args + 9) ? "OK" : "E00");
		return;
	}
	if (strncmp(args, "CoCoSave:", 9) == 0 && gip->machine->debug_address_limit) {
		send_packet_string(gip, write_snapshot(args + 9) == 0 ? "OK" : "E00");
		return;
	}""")
    for function in ("send_memory", "set_memory"):
        start = gdb.index(f"static void {function}(", gdb.index("// Response handler for 'm'"))
        at = gdb.index("uint16_t A = strtoul(addr, NULL, 16);", start)
        old = "uint16_t A = strtoul(addr, NULL, 16);"
        gdb = gdb[:at] + """unsigned long address = strtoul(addr, NULL, 16);
	unsigned limit = gip->machine->debug_address_limit;
	if (!limit) limit = 0xffff;
	if (address > limit) {
		send_packet_string(gip, "E00");
		return;
	}
	unsigned A = address;""" + gdb[at + len(old):]
    files["gdb.c"] = gdb
    coco = files["coco3.c"]
    coco = replace_once(coco, "\tstruct ram *RAM;",
                        """\tstruct ram *RAM;
	unsigned debug_frames, debug_row, debug_rows;
	int debug_x, debug_y, debug_w, debug_h;
	uint8_t debug_raster[2][320][1024];
	unsigned debug_buffer;
	int debug_key_row, debug_key_col;
	uint8_t debug_key_strobe;""")
    coco = replace_once(coco, "\tm->dump_ram = coco3_dump_ram;",
                        "\tm->dump_ram = coco3_dump_ram;\n\tm->debug_address_limit = 0x300000;\n"
                        "\tm->debug_capture = debug_capture;\n\tm->debug_key = debug_set_key;\n"
                        "\tmcc3->debug_key_row = mcc3->debug_key_col = -1;")
    anchor = "static void coco3_dump_ram(struct machine *m, FILE *fd);"
    coco = replace_once(coco, anchor, anchor + """
static int debug_capture(struct machine *m, const char *path);
static int debug_set_key(struct machine *m, int key);
static void debug_active(void *sptr, int x, int y, int w, int h);""")
    coco = replace_once(coco, "mcc3->GIME->set_active_area = mcc3->vo->set_active_area;",
                        "mcc3->GIME->set_active_area = DELEGATE_AS4(void, int, int, int, int, debug_active, mcc3);")
    anchor = "/* Read a byte without advancing clock.  Used for debugging & breakpoints. */"
    coco = replace_once(coco, anchor, """static void debug_active(void *sptr, int x, int y, int w, int h) {
	struct coco3 *c = sptr;
	c->debug_x = x; c->debug_y = y; c->debug_w = w; c->debug_h = h;
	DELEGATE_SAFE_CALL(c->vo->set_active_area, x, y, w, h);
}

static int debug_capture(struct machine *m, const char *path) {
	struct coco3 *c = (struct coco3 *)m;
	int x = c->debug_x, y = c->debug_y, w = c->debug_w, h = c->debug_h;
	if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 1024 ||
	    y + h > 320 || (unsigned)(y + h) > c->debug_rows) return 0;
	FILE *out = fopen(path, "wb");
	if (!out) return 0;
	fprintf(out, "P6\\n%d %d\\n255\\n", w, h);
	for (int row = y; row < y + h; ++row) {
		for (int col = x; col < x + w; ++col) {
			unsigned v = c->debug_raster[c->debug_buffer ^ 1][row][col];
			fputc(85 * (((v >> 4) & 2) | ((v >> 2) & 1)), out);
			fputc(85 * (((v >> 3) & 2) | ((v >> 1) & 1)), out);
			fputc(85 * (((v >> 2) & 2) | (v & 1)), out);
		}
	}
	int ok = !ferror(out);
	return fclose(out) == 0 && ok;
}

""" + anchor)
    anchor = "/* Read a byte without advancing clock.  Used for debugging & breakpoints. */"
    coco = replace_once(coco, anchor, """/* Debugger physical RAM window: 0x10000 + linear physical address. */
static int debug_set_key(struct machine *m, int key) {
	struct coco3 *c = (struct coco3 *)m;
	if (!key) { c->debug_key_row = c->debug_key_col = -1; return 1; }
	if (key == 13) { c->debug_key_row = 6; c->debug_key_col = 0; return 1; }
	return 0;
}

static uint8_t *debug_ram(struct coco3 *mcc3, unsigned A) {
	if (A < 0x10000) return NULL;
	A -= 0x10000;
	if (A >= (unsigned)mcc3->public.config->ram * 1024) return NULL;
	return ram_a8(mcc3->RAM, A >> 19, A & 0x7ffff, (A & 0x7ffff) >> 9);
}

""" + anchor)
    for name, body in (
        ("coco3_read_byte", "\tif (A == 0xff00 && mcc3->debug_key_row >= 0 &&\n\t    mcc3->debug_key_col >= 0 && !(mcc3->debug_key_strobe & (1u << mcc3->debug_key_col)))\n\t\treturn (uint8_t)~(1u << mcc3->debug_key_row);\n\tif (A >= 0x10000) {\n\t\tuint8_t *p = debug_ram(mcc3, A);\n\t\treturn p ? *p : 0;\n\t}\n"),
        ("coco3_write_byte", "\tif (A == 0xff02) mcc3->debug_key_strobe = D;\n\tif (A == 0x300000) {\n\t\tmcc3->debug_frames = D;\n\t\treturn;\n\t}\n\tif (A >= 0x10000) {\n\t\tuint8_t *p = debug_ram(mcc3, A);\n\t\tif (p) *p = D;\n\t\treturn;\n\t}\n"),
    ):
        start = coco.index(f"{name}(struct machine *m, unsigned A, uint8_t D) {{")
        at = coco.index("\n", coco.index("struct coco3 *mcc3 = (struct coco3 *)m;", start)) + 1
        coco = coco[:at] + body + coco[at:]
    anchor = "\t\tvo_vsync(mcc3->vo, mcc3->frame == 0);"
    coco = replace_once(coco, anchor, anchor + """
#ifdef WANT_GDB_TARGET
		mcc3->debug_rows = mcc3->debug_row;
		mcc3->debug_row = 0;
		mcc3->debug_buffer ^= 1;
		if (mcc3->gdb_interface && mcc3->debug_frames && --mcc3->debug_frames == 0)
			coco3_signal(&mcc3->public, 5);  /* GDB trap */
#endif""")
    anchor = "\tDELEGATE_CALL(mcc3->vo->render_line, burst, npixels, data);"
    coco = replace_once(coco, anchor, """#ifdef WANT_GDB_TARGET
	if (mcc3->debug_row < 320 && npixels <= 1024)
		memcpy(mcc3->debug_raster[mcc3->debug_buffer][mcc3->debug_row++], data, npixels);
#endif
""" + anchor)
    files["coco3.c"] = coco
    for name, text in files.items():
        (source / name).write_text(text)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", type=Path, help="XRoar 1.13.1 source directory")
    patch(parser.parse_args().tree / "src")

