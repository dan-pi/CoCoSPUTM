# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Native traces of shared V2 object relocation and replacement states."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_shared_compat import function

class Objects(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires native C compiler')
    def test_relocation_and_replacement(self):
        prefix = r'''
#include <stdint.h>
#include <assert.h>
#include <string.h>
#define SAVE_DS_AUTO_RESTORE
#define SAVE_CS_AUTO_RESTORE
#define MAP_CS_MAIN_PRIV
#define NEAR_U8_PTR(x) (x)
#define U8(x) ((uint8_t)(x))
#define OBJ_STATE 8
#define OBJ_ID(p) ((p)->id)
struct object_code {uint16_t id;uint8_t pos_x,pos_y_and_parent_state,width,
 height_and_actor_dir,walk_to_x,walk_to_y_and_preposition;};
static struct object_code objects[3];
static uint8_t *mapped;
#define RES_MAPPED mapped
static uint8_t obj_page[3]={0,1,2},obj_offset[3],num_objects=3;
static uint16_t obj_id[3]={1,2,3};
static struct {uint8_t global_game_objects[4];} vm_state;
static int bg,actors;
static void map_ds_resource(uint8_t page){mapped=(uint8_t *)&objects[page];}
static void vm_update_bg(void){++bg;}
static void vm_update_actors(void){++actors;}
static uint8_t vm_same_place(uint8_t i, uint8_t count, const uint8_t *like, uint16_t id){
 for(; i < count; ++i){
  map_ds_resource(obj_page[i]);
  struct object_code *p = (struct object_code *)(RES_MAPPED + obj_offset[i]);
  if(p->pos_x==like[0] && (p->pos_y_and_parent_state&0x7f)==like[1] &&
     p->width==like[2] && (p->height_and_actor_dir>>3)==like[3] && OBJ_ID(p)!=id)
   return i;
 }
 return 0xff;
}
'''
        main = r'''
int main(void){
 for(int i=0;i<3;i++){
  objects[i].id=i+1;objects[i].width=2;objects[i].height_and_actor_dir=16;
 }
 objects[0].pos_x=4;objects[0].pos_y_and_parent_state=0x80|3;
 objects[0].walk_to_x=5;objects[0].walk_to_y_and_preposition=0xa0|4;
 objects[1].pos_x=8;objects[1].pos_y_and_parent_state=5;
 objects[2].pos_x=8;objects[2].pos_y_and_parent_state=5;objects[2].width=3;
 vm_state.global_game_objects[2]=OBJ_STATE|0x40;
 vm_state.global_game_objects[3]=OBJ_STATE;
 vm_draw_object(0,8,5);
 assert(objects[0].pos_x==8 && objects[0].pos_y_and_parent_state==(0x80|5));
 assert(objects[0].walk_to_x==9 && objects[0].walk_to_y_and_preposition==(0xa0|6));
 assert(vm_state.global_game_objects[1]&OBJ_STATE);
 assert(vm_state.global_game_objects[2]==0x40);
 assert(vm_state.global_game_objects[3]==OBJ_STATE);
 assert(bg==1 && actors);
 vm_draw_object(0,255,1); /* sentinel retains both coordinates */
 assert(objects[0].pos_x==8 && (objects[0].pos_y_and_parent_state&127)==5);
 vm_draw_object(0,90,40); /* off-screen still queues old-image removal */
 assert(bg==3 && objects[0].pos_x==90);
 assert((objects[0].walk_to_y_and_preposition&0xe0)==0xa0);
 return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            src=Path(tmp)/'objects.c';exe=Path(tmp)/'objects'
            src.write_text(prefix+function('src/vm.c','clear_all_other_object_states')+function('src/vm.c','vm_draw_object')+main)
            subprocess.run(['cc','-std=c99','-Wall','-Werror',str(src),'-o',str(exe)],check=True,capture_output=True)
            subprocess.run([str(exe)],check=True)

if __name__ == '__main__':
    unittest.main()
