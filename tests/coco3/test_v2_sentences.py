# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Native sentence dispatch, physical-slot reuse and cutscene traces."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_shared_compat import function

class Sentences(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires native C compiler')
    def test_dispatch_reuse_and_cutscene(self):
        prefix = r'''
#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#define SAVE_DS_AUTO_RESTORE
#define NUM_SCRIPT_SLOTS 8
#define CMD_STACK_SIZE 6
#define SCRIPT_ID_SENTENCE 2
#define PROC_STATE_FREE 0
#define PROC_FLAGS_FROZEN 128
#define PROC_TYPE_GLOBAL 1
#define PROC_TYPE_BACKGROUND 2
#define PROC_TYPE_REGULAR_VERB 4
#define PROC_TYPE_INVENTORY 8
#define LSB(x) ((uint8_t)(x))
#define MSB(x) ((uint8_t)((x)>>8))
#define HEAP 0
#define VAR_DIRECT8(x) vars[x]
#define ERR_CMD_STACK_OVERFLOW 1
#define fatal_error(x) abort()
#define CURSOR_STATE_SAVE() (vm_state.cs_cursor_state = VAR_DIRECT8(VAR_CURSOR_STATE))
#define CURSOR_STATE_SET(v) vm_write_var(VAR_CURSOR_STATE, (v))
#define MSGLEN_SET(v) ((void)0)
#define MSGLEN_ADD(n) ((void)0)
enum {VAR_CURRENT_VERB,VAR_CURRENT_NOUN1,VAR_CURRENT_NOUN2,VAR_SENTENCE_VERB,
 VAR_SENTENCE_NOUN1,VAR_SENTENCE_NOUN2,VAR_VALID_VERB,VAR_OVERRIDE_HIT,
 VAR_CURSOR_STATE,VAR_SELECTED_ACTOR};
#define UI_FLAGS_APPLY_CURSOR 1
#define UI_FLAGS_APPLY_FREEZE 2
#define UI_FLAGS_APPLY_INTERFACE 4
typedef uint8_t verb_offset_t;
static uint16_t vars[16];
static struct {uint8_t num_entries,verb[6];uint16_t noun1[6],noun2[6];} sentence_stack;
static struct {uint8_t proc_state[8],proc_type[8],proc_script_or_object_id[8],
 proc_object_id_msb[8],cs_proc_slot,cs_cursor_state,cs_ui_state;
 uint16_t proc_pc[8],cs_override_pc;void *inv_objects[1];} vm_state;
static uint8_t obj_page[1]={7},obj_offset[1]={10};
static uint16_t operands[4];static int operand,starts,stops,runs,free_scans,last_slot,followed;
static uint8_t active_script_slot=255;
static uint8_t read_byte(void){return operands[operand++];}
static uint8_t resolve_next_param8(void){return read_byte();}
static uint16_t resolve_next_param16(void){return operands[operand++];}
static void vm_write_var(int n,uint16_t v){vars[n]=v;}
static void vm_revert_sentence(void){}
static void vm_print_sentence(void){}
static void script_stop_slot(uint8_t n){++stops;vm_state.proc_state[n]=0;}
static void script_stop(uint8_t id){for(int i=0;i<8;i++)if(vm_state.proc_script_or_object_id[i]==id && vm_state.proc_type[i]==1)script_stop_slot(i);}
static uint8_t vm_get_local_object_id(uint16_t id){return id==300?0:255;}
static uint8_t inv_get_position_by_id(uint16_t id){(void)id;return 255;}
static uint8_t vm_get_room_object_script_offset(uint8_t verb,uint8_t id,uint8_t inv){(void)verb;(void)id;(void)inv;return 4;}
static uint8_t find_free_script_slot(void){++free_scans;for(int i=0;i<8;i++)if(!vm_state.proc_state[i])return i;abort();}
static void reset_script_slot(uint8_t slot,uint8_t type,uint16_t id,uint8_t page,uint16_t pc){
 (void)page;vm_state.proc_state[slot]=1;vm_state.proc_type[slot]=type;
 vm_state.proc_script_or_object_id[slot]=LSB(id);vm_state.proc_object_id_msb[slot]=MSB(id);vm_state.proc_pc[slot]=pc;}
static void run_script_first_time(uint8_t slot){++runs;last_slot=slot;}
static uint8_t script_start(uint8_t id){(void)id;++starts;return 0;}
static uint8_t vm_is_script_running(uint8_t id){for(int i=0;i<8;i++)if(vm_state.proc_state[i]&&vm_state.proc_type[i]==1&&vm_state.proc_script_or_object_id[i]==id)return 1;return 0;}
static void vm_change_ui_flags(uint8_t flags){assert(flags==7);}
static void vm_set_camera_follow_actor(uint8_t actor){assert(!vm_state.cs_override_pc && vm_state.cs_proc_slot==255);followed=actor;}
static void command(uint8_t verb,uint16_t a,uint16_t b,uint8_t op){operands[0]=verb;operands[1]=a;operands[2]=b;operands[3]=op;operand=0;}
'''
        main = r'''
int main(void){
 /* FA is a freeze-resistant special invocation; FD is special but ordinary. */
 command(250,300,0,1);do_sentence();assert(last_slot==0 && vm_state.proc_type[0]==2);
 command(253,300,0,1);do_sentence();assert(last_slot==1 && vm_state.proc_type[1]==0);
 /* An earlier free slot must not change restart order. */
 script_stop_slot(0);active_script_slot=1;int scans=free_scans;
 command(253,300,0,1);do_sentence();assert(last_slot==1 && free_scans==scans && runs==3);
 command(7,300,9,1);do_sentence();assert(vars[VAR_CURRENT_VERB]==7 && vm_state.proc_type[0]==4);
 command(254,300,0,1);do_sentence();assert(!vm_state.proc_state[0]&&!vm_state.proc_state[1]);
 /* V2 frozen sentence scripts still hold the queue. */
 reset_script_slot(3,1,2,0,0);vm_state.proc_state[3]|=128;
 sentence_stack.num_entries=1;sentence_stack.verb[0]=4;sentence_stack.noun1[0]=300;
 execute_sentence_stack();assert(sentence_stack.num_entries==1 && !starts);
 script_stop_slot(3);execute_sentence_stack();assert(!sentence_stack.num_entries && starts==1);
 sentence_stack.num_entries=1;sentence_stack.noun1[0]=sentence_stack.noun2[0]=300;
 execute_sentence_stack();assert(!sentence_stack.num_entries && starts==1);
 vm_state.cs_override_pc=123;vm_state.cs_proc_slot=1;vm_state.cs_cursor_state=3;
 vars[VAR_SELECTED_ACTOR]=4;vm_cut_scene_end();assert(followed==4 && vars[VAR_CURSOR_STATE]==3);
 return 0;
}
'''
        names=[('src/script.c','find_matching_running_script'),('src/script.c','script_execute_object_script'),('src/script.c','do_sentence'),('src/vm.c','execute_sentence_stack'),('src/vm.c','vm_cut_scene_end')]
        with tempfile.TemporaryDirectory() as tmp:
            src=Path(tmp)/'sentence.c';exe=Path(tmp)/'sentence'
            src.write_text(prefix+''.join(function(p,n) for p,n in names)+main)
            result=subprocess.run(['cc','-std=c99','-Wall','-Werror','-Wno-unused','-Wno-pointer-to-int-cast',str(src),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
            subprocess.run([str(exe)],check=True)

if __name__ == '__main__':
    unittest.main()
