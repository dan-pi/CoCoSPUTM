/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
char *v3_str(uint8_t id);
char *v3_str_cat(char *dest, char *end, uint8_t id);
uint8_t v3_str_op(uint8_t sub, uint8_t id, uint8_t a, uint8_t b);
void v3_str_name(uint8_t id, const char *text);
uint8_t v3_str_size(uint8_t id);
int main(void){
  int i;
  v3_str_op(5, 32, 5, 0);
  for (i = 0; i < 5; i++) v3_str_op(3, 32, i, "HELLO"[i]);
  assert(!strcmp(v3_str(32), "HELLO") && v3_str_size(32) == 5);
  assert(strlen(v3_str(32)) * 8 == 40);
  assert(v3_str_op(4, 32, 1, 0) == 'E');
  { char buf[8]; char *e = v3_str_cat(buf, buf + 4, 32); *e = 0; assert(!strcmp(buf, "HELL")); }
  v3_str_op(2, 9, 32, 0);                          /* copy 32 -> 9 */
  assert(!strcmp(v3_str(9), "HELLO"));
  v3_str_op(3, 9, 0, 'J');
  assert(!strcmp(v3_str(9), "JELLO") && !strcmp(v3_str(32), "HELLO"));
  assert(strlen(v3_str(77)) == 0 && v3_str_op(4, 77, 3, 0) == 0);
  v3_str_op(5, 7, 73, 0);                          /* create 73 */
  v3_str_op(3, 7, 72, 5);
  assert(v3_str_op(4, 7, 72, 0) == 5 && v3_str_op(4, 7, 73, 0) == 0);
  v3_str_op(3, 7, 75, 9);                          /* past the safety area: ignored */
  assert(v3_str_op(4, 7, 75, 0) == 0);
  v3_str_op(5, 10, 12, 0);
  v3_str_name(10, "A name@with!long text");         /* cut at size-2, @ and ! to _ */
  assert(!strcmp(v3_str(10), "A name_wit"));
  v3_str_name(10, "");
  assert(!strcmp(v3_str(10), ""));
  v3_str_name(200, "x");                            /* not there: stays so */
  assert(v3_str_size(200) == 0);
  for (i = 20; i < 60; i++) v3_str_op(5, i, 4, 0); /* full table: no crash */
  puts("ok"); return 0; }
