/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
uint8_t host_mmu[8];
static uint8_t pool[64][8192];
#define W4 (pool[host_mmu[4]])
#define W5 (pool[host_mmu[5]])
#define V3_COMP_READ(at) (W4[at])
#define V3_COMP_WRITE(at,v) (W5[at]=(v))
#define V3_WINDOW_WRITE(at,v) (W4[at]=(v))
#define V3_MASK_READ(at) (W4[at])
#define V3_CANVAS_CLEAR(at) (W5[at]=0)
void fastcopy(void*d,const void*s,uint16_t n){memmove(d,s,n);}
void fastzero(void*d,uint16_t n){memset(d,0,n);}
void mask_clear(const uint8_t*m,uint8_t*c,uint16_t n,uint8_t bit){for(uint16_t i=0;i<n;i++) if(m[i]&bit) c[i]=0;}
void comp_rows(uint16_t s,uint16_t d,uint8_t n){for(int r=0;r<n;r++)memcpy(W5+d+r*256,W4+s+r*4,4);}
#define upper o_upper
#define lower o_lower
#define v3_composite_copy_strip o_copy
#define v3_view_mask_copy_strip o_vm
#define v3_composite_restore o_rest
#include "old_v3_strip_composite.c"
#undef upper
#undef lower
#undef v3_composite_copy_strip
#undef v3_view_mask_copy_strip
#undef v3_composite_restore
#define upper n_upper
#define lower n_lower
#define v3_composite_copy_strip n_copy
#define v3_view_mask_copy_strip n_vm
#define v3_composite_restore n_rest
#include "new_v3_strip_composite.c"
#undef upper
#undef lower
#undef v3_composite_copy_strip
#undef v3_view_mask_copy_strip
#undef v3_composite_restore
#define v3_strip_window_store o_store
#include "old_v3_strip_window.c"
#undef v3_strip_window_store
#define v3_strip_window_store n_store
#include "new_v3_strip_window.c"
#undef v3_strip_window_store
#define v3_actor_mask o_amask
#include "old_v3_actor_mask.c"
#undef v3_actor_mask
#define v3_actor_mask n_amask
#include "new_v3_actor_mask.c"
static uint8_t a[64][8192],snap[64][8192];
static int cmp(const char*w,int it){ if(memcmp(a,pool,sizeof pool)){printf("DIFF %s it %d\n",w,it);return 1;} return 0;}
int main(){
  srand(7); int bad=0; static uint8_t img[1000],msk[300];
  for(int it=0;it<400;it++){
    for(int b=0;b<64;b++)for(int i=0;i<8192;i++)pool[b][i]=rand();
    for(int i=0;i<1000;i++)img[i]=rand(); for(int i=0;i<300;i++)msk[i]=rand();
    memcpy(snap,pool,sizeof pool);
    uint8_t slot=rand()%48,col=rand()%40,h=1+rand()%200;
    #define RUN2(call_o,call_n,name) host_mmu[4]=host_mmu[5]=host_mmu[6]=1; {int r1=call_o; uint8_t m4=host_mmu[4],m5=host_mmu[5]; memcpy(a,pool,sizeof pool); memcpy(pool,snap,sizeof pool); host_mmu[4]=host_mmu[5]=host_mmu[6]=1; int r2=call_n; if(r1!=r2||host_mmu[4]!=m4||host_mmu[5]!=m5||cmp(name,it)) bad++;} memcpy(pool,snap,sizeof pool);
    RUN2(o_copy(slot,col),n_copy(slot,col,0,200),"copy")
    RUN2(o_vm(slot,col),n_vm(slot,col),"vm")
    RUN2(o_store(slot,h,img,msk),n_store(slot,h,img,msk),"store")
    { uint8_t w=1+rand()%40,hh=1+rand()%80; int16_t sx=rand()%400-40,sy=rand()%260-60; uint16_t off=rand()%0x2000;
      host_mmu[4]=host_mmu[5]=host_mmu[6]=1;
      /* canvas block base for the actor mask: V3_FH_ACTOR_FIRST */
      RUN2(o_amask(off,w,hh,sx,sy),n_amask(off,w,hh,sx,sy),"amask") }
  }
  printf("%d bad\n",bad); return bad!=0; }
