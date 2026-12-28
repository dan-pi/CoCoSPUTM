# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Small native execution traces of the real V2 scheduler; no emulator."""
import ctypes
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_shared_compat import function
ROOT = Path(__file__).resolve().parents[2]
CC = shutil.which('cc')
PREFIX = r'''
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define NUM_SCRIPT_SLOTS 20
#define SCRIPT_MAX_NESTING 15
#define PROC_STATE_FREE 0
#define PROC_STATE_RUNNING 1
#define PROC_TYPE_GLOBAL 1
#define PROC_TYPE_INVENTORY 8
#define PROC_FLAGS_FROZEN 0x80
#define VM_FLAGS_RESET_LOADED_GAME 4
#define RES_TYPE_SCRIPT 3
#define ERR_SCRIPT_RECURSION 1
#define ERR_OUT_OF_SCRIPT_SLOTS 2
#define ERR_CHAINING_ROOM_SCRIPT 3
#define fatal_error(x) abort()
#define U8(x) ((uint8_t)(x))
#define LSB(x) ((uint8_t)(x))
#define MSB(x) ((uint8_t)((x)>>8))
struct { uint8_t proc_state[20], proc_type[20], proc_script_or_object_id[20],
 proc_object_id_msb[20], proc_slot_table[20], proc_parent[20], num_active_proc_slots;
 uint16_t proc_pc[20]; } vm_state;
uint8_t active_script_slot=255, proc_res_slot[20], vm_flags, parallel_script_count;
static uint8_t programs[16][16], *mapped, *pc, mapped_id;
static uint8_t opcode,param_mask,break_script;
static int trace[64], count;
static void restore_mapping(uint8_t *old){mapped_id=*old;mapped=programs[*old];}
#define SAVE_DS_AUTO_RESTORE uint8_t saved_mapping __attribute__((cleanup(restore_mapping)))=mapped_id;
#define UNMAP_DS
#define RES_MAPPED mapped
#define NEAR_U8_PTR(x) ((uint8_t *)(x))
#define SCRIPT_IS_LOCAL(slot) 0
#define V3_GLOBAL_CODE 4
#define script_run_ops(v, s) while (*(v) && (*(s) & ~PROC_FLAGS_FROZEN) == PROC_STATE_RUNNING && !break_script) { opcode = *pc++; param_mask = 0x80; exec_opcode(opcode); }
static void map_ds_resource(uint8_t page){mapped_id=page;mapped=programs[page];}
static uint8_t read_byte(void){return *pc++;}
static uint8_t resolve_next_param8(void){return read_byte();}
static uint8_t res_provide(uint8_t type,uint8_t id,uint8_t hint){(void)type;(void)hint;return id;}
static void res_activate_slot(uint8_t page){(void)page;}
static void res_deactivate_slot(uint8_t page){(void)page;}
static uint8_t run_active_slot(void);
static uint8_t run_slot_stacked(uint8_t slot);
static void run_script_first_time(uint8_t slot);
static uint8_t find_free_script_slot(void);
static void reset_script_slot(uint8_t,uint8_t,uint16_t,uint8_t,uint16_t);
uint8_t script_execute_slot(uint8_t);
uint8_t script_start(uint8_t);
void script_stop(uint8_t);
void script_stop_slot(uint8_t);
static void exec_opcode(uint8_t);
static void (*opcode_jump_table[128])(void);
'''
WRAPPER = r'''
static void exec_opcode(uint8_t op){
 switch(op){
 case 0:break_script=1;break;
 case 2:script_stop_slot(active_script_slot);break;
 case 3:script_stop(read_byte());break;
 case 4:chain_script();break;
 case 5:script_start(read_byte());break;
 case 6:
  for(uint8_t i=0;i<20;i++)if(i!=active_script_slot&&vm_state.proc_state[i])vm_state.proc_state[i]|=128;
  break;
 default:trace[count++]=op;
 }
}
static void jt(void){exec_opcode(opcode);}
void clear(void){for(int i=0;i<128;i++)opcode_jump_table[i]=jt;
 memset(&vm_state,0,sizeof(vm_state));memset(programs,0,sizeof(programs));
 script_frames=0;count=0;parallel_script_count=0;active_script_slot=255;vm_flags=0;map_ds_resource(0);}
void program(int id,int index,int value){programs[id][index+4]=value;}
void slot(int slot,int id){reset_script_slot(slot,1,id,id,4);}
void cycle(void){script_run_cycle();}
int trace_at(int i){return trace[i];}
int trace_count(void){return count;}
int state(int i){return vm_state.proc_state[i];}
int saved_pc(int i){return vm_state.proc_pc[i];}
int script_id(int i){return vm_state.proc_script_or_object_id[i];}
'''
@unittest.skipUnless(CC,'requires a native C compiler')
class V2SchedulerTest(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.tmp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.tmp.cleanup)
  src=(ROOT/'src/script.c').read_text();a=src.index('struct script_frame {');b=src.index(';',src.index('static struct script_frame *script_frames;',a))+1
  names=['invalidate_script_frames','script_restore_context','script_prepare_save',
   'script_is_room_object_script','reset_script_slot','script_stop_slot','script_stop',
   'find_free_script_slot','script_execute_slot','run_active_slot','run_slot_stacked',
   'run_script_first_time','script_start','chain_script','script_run_cycle']
  source=Path(cls.tmp.name)/'scheduler.c';source.write_text(PREFIX+src[a:b]+'\n'.join(function('src/script.c',n) for n in names)+WRAPPER)
  cls.libs={}
  for game in ('zak','mm'):
   out=source.with_name(game+'.so');r=subprocess.run([CC,'-std=c99','-Wall','-Wextra','-Werror','-Wno-pointer-to-int-cast','-shared','-fPIC','-DGAME_'+game.upper(),str(source),'-o',str(out)],capture_output=True,text=True)
   if r.returncode:raise AssertionError(r.stderr)
   cls.libs[game]=ctypes.CDLL(str(out))
 def setup_program(self,lib,id,values):
  for i,v in enumerate(values):lib.program(id,i,v)
 def trace(self,lib):return [lib.trace_at(i) for i in range(lib.trace_count())]
 def test_child_yields_then_runs_again_at_higher_slot_in_same_v2_cycle(self):
  for lib in self.libs.values():
   lib.clear();self.setup_program(lib,1,[11,5,2,12,0]);self.setup_program(lib,2,[21,0,22,2]);lib.slot(0,1);lib.cycle()
   self.assertEqual(self.trace(lib),[11,21,12,22])
 def test_stopped_parent_slot_reuse_does_not_restore_old_pc(self):
  for lib in self.libs.values():
   lib.clear();self.setup_program(lib,1,[11,5,2,12,0]);self.setup_program(lib,2,[21,3,1,5,3,23,0]);self.setup_program(lib,3,[31,0,32,2]);lib.slot(0,1);lib.cycle()
   self.assertEqual(self.trace(lib),[11,21,31,23]);self.assertEqual(lib.script_id(0),3);self.assertEqual(lib.saved_pc(0),6)
   lib.cycle();self.assertEqual(self.trace(lib),[11,21,31,23,32])
 def test_chain_stops_old_target_and_uses_first_free_slot(self):
  for lib in self.libs.values():
   lib.clear();self.setup_program(lib,1,[11,4,2,12]);self.setup_program(lib,2,[21,0,22,2]);lib.slot(3,1);lib.slot(5,2);lib.cycle()
   self.assertEqual(self.trace(lib),[11,21]);self.assertEqual(lib.script_id(0),2);self.assertEqual(lib.state(5),0)
 def test_frozen_ancestor_finishes_nested_call_but_is_not_rescheduled(self):
  for lib in self.libs.values():
   lib.clear();self.setup_program(lib,1,[11,5,2,12,0,13]);self.setup_program(lib,2,[21,6,0,2]);lib.slot(0,1);lib.cycle()
   self.assertEqual(self.trace(lib),[11,21,12]);lib.cycle();self.assertEqual(self.trace(lib),[11,21,12])
if __name__=='__main__':unittest.main()
