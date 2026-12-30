# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Exercise shared C helpers natively on the host, without a CoCo emulator."""
import ctypes
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
CC = shutil.which("cc")


V3_SYMBOLS = ("SCUMM_V3", "GAME_LOOM", "GAME_INDY3", "SCUMM_V3_FULLHEIGHT")


def v2_only(source):
    """The v2 build's view of a source file: the SCUMM v3 conditionals are
    resolved (their branches hold their own braces); other conditionals
    stay for the compiler."""
    source = re.sub(r"\bHS(?:TATIC|_LOOM|_INDY)\b", "static", source)   # (v2: all static)
    out, stack = [], []          # stack: [keeping, resolved, parent_keeping]
    for line in source.split("\n"):
        d = line.strip()
        m = re.match(r"#\s*(ifdef|ifndef)\s+(\w+)", d)
        if m:
            parent = all(k[0] for k in stack)
            if m.group(2) in V3_SYMBOLS:
                keep = (m.group(1) == "ifndef")
                stack.append([keep, True, parent])
                continue
            stack.append([True, False, parent])
        elif re.match(r"#\s*if\b", d):
            stack.append([True, False, all(k[0] for k in stack)])
        elif re.match(r"#\s*else\b", d) and stack and stack[-1][1]:
            stack[-1][0] = not stack[-1][0]
            continue
        elif re.match(r"#\s*endif\b", d) and stack:
            if stack.pop()[1]:
                continue
        if all(k[0] for k in stack):
            out.append(line)
    return "\n".join(out)


def function(path, name):
    """Use the actual engine body, retaining its game-specific preprocessing."""
    source = v2_only((ROOT / path).read_text())
    match = re.search(r"^\w[^;\n]*\b" + name + r"\([^;\n]*\)\s*\n\{",
                      source, re.M)
    if not match:
        raise AssertionError("missing function " + name)
    # Engine function closers are unindented. Counting both sides of a
    # preprocessor conditional would count mutually exclusive braces twice.
    end = re.search(r"^}", source[match.end():], re.M)
    if not end:
        raise AssertionError("unclosed function " + name)
    return source[match.start():match.end() + end.end()]


PREFIX = r'''
#include <stdint.h>
#include <string.h>
#define NUM_SCRIPT_SLOTS 20
#define PROC_STATE_FREE 0
#define PROC_TYPE_GLOBAL 1
#define OBJ_CLASS_LOCKED 0x40
#define OBJ_CLASS_PICKUPABLE 0x10
struct {
    uint8_t global_game_objects[256], proc_state[20], proc_type[20];
    uint8_t proc_script_or_object_id[20], proc_slot_table[20];
    uint8_t num_active_proc_slots;
} vm_state;
struct { uint8_t local_id[25]; } actors;
static uint8_t opcode, bytes[65536], *pc;
static int16_t jump_offset;
static int read_order;
static uint16_t resolve_next_param16(void) { read_order = read_order * 10 + 1; return 7; }
static uint16_t read_word(void) { read_order = read_order * 10 + 2; return (uint16_t)jump_offset; }
struct object_code { int marker; } inventory_object, room_object;
static int inventory_available, room_available, object_order;
static struct object_code *inv_get_object_by_id(uint16_t id) {
    (void)id; object_order = object_order * 10 + 1;
    return inventory_available ? &inventory_object : 0;
}
static struct object_code *vm_get_room_object_hdr(uint16_t id) {
    (void)id; object_order = object_order * 10 + 2;
    return room_available ? &room_object : 0;
}
static uint8_t vm_find_global_slot(uint8_t id, uint8_t *state, uint8_t *type, uint8_t *ids) {
    for (uint8_t s = 0; s < 20; ++s) {
        if ((state[s] & 7) && (type[s] & 1) && ids[s] == id) return s;
    }
    return 0xff;
}
'''

SUFFIX = r'''
int host_branch(int pickup, int inverted_opcode, int value, int offset) {
    opcode = inverted_opcode ? 0x40 : 0;
    vm_state.global_game_objects[7] = (uint8_t)value;
    jump_offset = (int16_t)offset; read_order = 0; pc = bytes + 32768;
    if (pickup) jump_if_or_if_not_pickupable(); else jump_if_or_if_not_locked();
    return (int)(pc - (bytes + 32768));
}
int host_read_order(void) { return read_order; }
int host_presence(int value) {
    actors.local_id[0] = (uint8_t)value; return actor_is_in_current_room(0);
}
int host_object(int inventory, int room) {
    inventory_available = inventory; room_available = room; object_order = 0;
    struct object_code *object = vm_get_object_hdr(7);
    return object == &inventory_object ? 1 : object == &room_object ? 2 : 0;
}
int host_object_order(void) { return object_order; }
int host_script(int slot, int type, int state, int in_table, int matches) {
    memset(&vm_state, 0, sizeof(vm_state));
    memset(vm_state.proc_script_or_object_id, 0xff, 20);
    vm_state.proc_type[slot] = (uint8_t)type;
    vm_state.proc_state[slot] = (uint8_t)state;
    vm_state.proc_script_or_object_id[slot] = matches ? 7 : 8;
    vm_state.num_active_proc_slots = in_table ? 2 : 1;
    vm_state.proc_slot_table[0] = 0xff;
    vm_state.proc_slot_table[1] = (uint8_t)slot;
    return vm_is_script_running(7);
}
'''


@unittest.skipUnless(CC, "requires a native C compiler")
class SharedCompatibilityTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.directory.cleanup)
        bodies = "\n".join(function(path, name) for path, name in [
            ("src/script.c", "jump_if_or_if_not_class_set"),
            ("src/script.c", "jump_if_or_if_not_locked"),
            ("src/script.c", "jump_if_or_if_not_pickupable"),
            ("src/actor.h", "actor_is_in_current_room"),
            ("src/vm.c", "vm_get_object_hdr"),
            ("src/vm.c", "vm_get_first_script_slot_by_script_id"),
            ("src/vm.c", "vm_is_script_running"),
        ])
        source = Path(cls.directory.name) / "helpers.c"
        source.write_text(PREFIX + bodies + SUFFIX)
        cls.libraries = {}
        for game in ("zak", "mm"):
            library = source.with_name(game + ".so")
            result = subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror",
                            "-shared", "-fPIC", "-DGAME_" + game.upper(),
                            str(source), "-o", str(library)],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            if result.returncode:
                raise AssertionError(result.stderr)
            cls.libraries[game] = ctypes.CDLL(str(library))

    def test_class_branches_and_parameter_read_order(self):
        for game, lib in self.libraries.items():
            for pickup, mask in ((0, 0x40), (1, 0x10)):
                for inverse in (0, 1):
                    for value in range(256):
                        take = bool(value & mask) != bool(inverse)
                        for offset in (-32768, -9, 0, 9, 32767):
                            self.assertEqual(lib.host_branch(pickup, inverse, value, offset),
                                             offset if take else 0, (game, value, mask))
                            self.assertEqual(lib.host_read_order(), 12)

    def test_actor_presence_truth_value(self):
        for lib in self.libraries.values():
            for local_id in range(256):
                # The old Zak byte-return wrapped local_id + 1; callers use truth.
                expected = bool((local_id + 1) & 0xff)
                self.assertEqual(bool(lib.host_presence(local_id)), expected)

    def test_object_lookup_priority_and_mapping_order(self):
        for lib in self.libraries.values():
            for inventory in (0, 1):
                for room in (0, 1):
                    self.assertEqual(lib.host_object(inventory, room),
                                     1 if inventory else 2 if room else 0)
                    self.assertEqual(lib.host_object_order(), 1 if inventory else 12)

    def test_script_lookup_uses_shared_physical_slots(self):
        for game, lib in self.libraries.items():
            for slot in range(20):
                for kind in (0, 1, 2, 3):
                    for state in (0, 1, 2, 0x80, 0x81):
                        for in_table in (0, 1):
                            for matches in (0, 1):
                                expected = ((kind & 1) and matches and
                                            ((state & 7) != 0))
                                self.assertEqual(bool(lib.host_script(slot, kind, state,
                                                                     in_table, matches)),
                                                 bool(expected), (game, slot, kind, state))


if __name__ == "__main__":
    unittest.main()
