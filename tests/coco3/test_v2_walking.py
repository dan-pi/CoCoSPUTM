# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Focused native V2 movement and walkbox cases."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_shared_compat import function

class Walking(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires native C compiler')
    def test_movement_and_direction(self):
        prefix = r'''
#include <stdint.h>
#include <assert.h>
#define U8(x) ((uint8_t)(x))
#define WALKING_STATE_RESTART 128
#define WALKING_STATE_TURNING 1
#define WALKING_STATE_CONTINUE 2
#define FACING_LEFT 0
#define FACING_RIGHT 1
#define FACING_FRONT 2
#define FACING_BACK 3
static struct {uint8_t x[1],y[1];} actors;
static struct {
 uint8_t global_id[1],next_x[1],next_y[1],x_accum[1],y_accum[1],
 x_inc[1],y_inc[1],walk_dir[1],walk_diff[1],cur_box[1],walking[1];
 int8_t walk_step_x[1],walk_step_y[1];
} local_actors;
static uint8_t box_flags;
static uint8_t walkbox_get_box_classes(uint8_t box){(void)box;return box_flags;}
static uint8_t abs8(int8_t n){return n<0?-n:n;}
'''
        main = r'''
int main(void){
 local_actors.next_x[0]=5;local_actors.next_y[0]=2;
 calculate_step(0);
 assert(local_actors.x_accum[0]==5 && local_actors.y_accum[0]==2);
 assert(local_actors.walk_diff[0]==5 && local_actors.walk_dir[0]==FACING_RIGHT);
 local_actors.walking[0]=WALKING_STATE_CONTINUE;
 box_flags=1;assert(correct_direction(0,FACING_FRONT)==FACING_RIGHT);
 local_actors.walk_step_x[0]=-1;assert(correct_direction(0,FACING_FRONT)==FACING_LEFT);
 box_flags=7;assert(correct_direction(0,FACING_BACK)==FACING_LEFT);
 local_actors.walking[0]=0;
 box_flags=1;assert(correct_direction(0,FACING_BACK)==FACING_LEFT);
 box_flags=2;assert(correct_direction(0,FACING_BACK)==FACING_BACK);
 box_flags=5;assert(correct_direction(0,FACING_RIGHT)==FACING_BACK);
 assert(correct_direction(0,255)==255);
 return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            src=Path(tmp)/'walk.c';exe=Path(tmp)/'walk'
            src.write_text(prefix+function('src/actor.c','calculate_step')+function('src/actor.c','correct_direction')+main)
            subprocess.run(['cc','-std=c99','-Wall','-Werror',str(src),'-o',str(exe)],check=True,capture_output=True)
            subprocess.run([str(exe)],check=True)

if __name__ == '__main__':
    unittest.main()
