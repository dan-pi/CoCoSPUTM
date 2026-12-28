# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Native traces of the shared costume cursor; no emulator."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_shared_compat import function

ROOT = Path(__file__).resolve().parents[2]

class CostumeCursor(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires native C compiler')
    def test_cursor_and_cues(self):
        prefix = r'''
#include <stdint.h>
#include <assert.h>
#include <string.h>
#define CEL_LEVELS 16
#define NEAR_U8_PTR(x) (x)
static struct {uint8_t costume[1];} actors;
static struct {uint8_t global_id[1],res_slot[1],sound_count[1];} local_actors;
static uint8_t memory[1024];
#define RES_MAPPED memory
static struct {uint16_t animation_commands_offset;} costume;
#define MAPPED_COSTUME (&costume)
static uint16_t cursor[16],*cel_level_cmd_offs=cursor;
static uint8_t first[16],flags[16];
static uint8_t *cel_level_first_cmd_offs=first,*cel_level_num_cmd_offs=flags;
static uint16_t cel_anim_counter[1];
static int redraw;
static void map_ds_resource(uint8_t x){(void)x;}
static void set_cel_arrays(uint8_t x){(void)x;}
static void vm_update_actors(void){++redraw;}
'''
        main = r'''
int main(void){
 actors.costume[0]=1;
 memset(cursor,255,sizeof(cursor));
 first[0]=250;flags[0]=0x80|10;cursor[0]=250;
 for(int i=250;i<=260;++i)memory[i]=i-249;
 for(int i=0;i<10;++i)actor_update_animation(0);
 assert(cursor[0]==260);
 actor_update_animation(0);assert(cursor[0]==260);
 first[0]=0;flags[0]=3;cursor[0]=0;
 memory[0]=0x81;memory[1]=0x78;memory[2]=0x7c;memory[3]=2;
 actor_update_animation(0);
 assert(cursor[0]==3);assert(local_actors.sound_count[0]==2);
 assert(cel_anim_counter[0]==1);
 actor_update_animation(0);assert(cursor[0]==0);
 return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            src=Path(tmp)/'costume.c';exe=Path(tmp)/'costume'
            src.write_text(prefix+function('src/actor.c','actor_update_animation')+main)
            subprocess.run(['cc','-std=c99','-Wall','-Werror',str(src),'-o',str(exe)],check=True,capture_output=True)
            subprocess.run([str(exe)],check=True)

if __name__ == '__main__':
    unittest.main()
