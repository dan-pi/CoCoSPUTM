/* SPUTM-CoCo - the SCUMM v3 parts of the script interpreter (Loom, Indiana
 * Jones and the Last Crusade; ScummVM's ScummEngine_v3 / v3old as the
 * reference): 16-bit variable references (bit, local, indexed, global),
 * script arguments, positions in pixels, and the v3 handlers that
 * script_ops_v3.h puts in the opcode table. Included by script.c, in its
 * scope, when SCUMM_V3 is set (GAME=loom, indy3, monkey).
 *
 * (objects_v3.c holds the object table: classes, owner, state.)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
static varref_t read_varref(void)
{
  varref_t ref = read_word();
  if (ref & 0x2000) {                             /* indexed */
    uint16_t a = read_word();
    if (a & 0x2000) {
      ref += v3_read_var(a & ~0x2000);
    }
    else {
      ref += a & 0x0FFF;
    }
    ref &= ~0x2000;
  }
  return ref;
}

static uint16_t v3_read_var(varref_t ref)
{
  if (ref & 0x8000) {
    ref &= 0x7FFF;
    return (v3_bitvars[ref >> 3] >> (ref & 7)) & 1;
  }
  if (ref & 0x4000) {
    return v3_locals[active_script_slot][ref & 0x0F];
  }
  return vm_read_var((uint8_t)ref);
}

static void v3_write_var(varref_t ref, uint16_t value)
{
  if (ref & 0x8000) {
    uint8_t bit = (uint8_t)(1 << (ref & 7));
    ref = (ref & 0x7FFF) >> 3;
    if (value) {
      v3_bitvars[ref] |= bit;
    }
    else {
      v3_bitvars[ref] &= (uint8_t)~bit;
    }
    return;
  }
  if (ref & 0x4000) {
    v3_locals[active_script_slot][ref & 0x0F] = value;
    return;
  }
  vm_write_var((uint8_t)ref, value);
}

/* A slot's locals: the arguments read last (getWordVararg), the rest 0;
 * the arguments are used once. */
static void v3_take_args(uint8_t slot)
{
  uint8_t i;
  for (i = 0; i < 16; ++i) {
    v3_locals[slot][i] = i < v3_args_n ? v3_args[i] : (uint16_t)0;
  }
  v3_args_n = 0;
}

/* ScummVM's getWordVararg: until $FF, a flag byte (bit 7: a variable)
 * and a word. */
static void read_word_vararg(void)
{
  uint8_t op, save_op = opcode, save_mask = param_mask;
  v3_args_n = 0;
  while ((op = read_byte()) != 0xFF) {
    uint16_t v;
    opcode = op;
    param_mask = 0x80;
    v = resolve_next_param16();
    if (v3_args_n < 16) {
      v3_args[v3_args_n++] = v;
    }
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* v3 positions are pixels (16 bits); the engine's are v2's units: x / 8,
 * y / 2 (as ScummVM scales v2's). */
HSTATIC void put_actor_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t x = resolve_next_param16();
  uint16_t y = resolve_next_param16();
  actor_place_pixels_v3(actor_id, (int16_t)x, (int16_t)y);
}

HSTATIC void walk_to_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t x = resolve_next_param16();
  uint16_t y = resolve_next_param16();
  actor_walk_pixels_v3(actor_id, (int16_t)x, (int16_t)y, 0xff);
}

/* Old-bundle drawObject uses word operands, but its coordinates are
 * eight-pixel units (unlike putActor's pixels). $00FF keeps both axes.
 * Consume all three operands even when the object is not in this room. */
extern uint8_t num_objects;       /* (vm.c) */

HSTATIC void draw_object_v3(void)
{
  uint16_t obj = resolve_next_param16();
  uint16_t x = resolve_next_param16();
  uint16_t y = resolve_next_param16();
  uint8_t local_id;
#ifdef GAME_LOOM
  /* ScummVM: in the early EGA releases the staircase at the right of
   * room 32 glitches when Bobbin leaves by it, having come in by the other
   * stairs: drawing 540 (position kept) with 541 set is 541 at state 0 */
  if (obj == 540 && x == 0xFF && y == 0xFF && VAR_DIRECT8(VAR_SELECTED_ROOM) == 32 &&
      script_is_room_object_script(active_script_slot) &&
      (v3_obj_byte(541, V3_OBJ_OWNER_STATE) >> 4) == 1) {
    obj = 541;
  }
#endif
#ifdef GAME_INDY3
  /* ScummVM: the first close-up frame of Indy's reaction to the Grail
   * (room 87, script 200, object 899) is lost behind the second: reset the
   * frames drawn before it starts */
  if (obj == 899 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 87 && current_script_is(200) &&
      v3_read_var(VAR_TIMER_NEXT) != 12) {
    uint8_t i;
    for (i = 0; i < num_objects; ++i) {
      uint16_t o = obj_id[i];
      if (o) {
        v3_obj_set_byte(o, V3_OBJ_OWNER_STATE,
                        (uint8_t)(v3_obj_byte(o, V3_OBJ_OWNER_STATE) & 0x0F));
      }
    }
  }
#endif
  local_id = vm_get_local_object_id(obj);
  if (local_id != 0xff) {
    vm_draw_object(local_id, (uint8_t)x, (uint8_t)y);
  }
}

HSTATIC void put_actor_in_room_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t room_id = resolve_next_param8();
  actor_put_in_room(actor_id, room_id);
  if (!room_id) {
    actor_place_at(actor_id, 0, 0);
  }
}

/* GF_SMALL_HEADER remaps the original v3 actor subcommands to the
 * later names. Each subcommand carries fresh operand masks, and the
 * whole list ends at FF (not after one operation, as in v2). */
HSTATIC void actor_ops_v3(void)
{
  static const uint8_t convert[20] = {
    1, 0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20
  };
  uint8_t actor_id = resolve_next_param8();
  uint8_t sub, kind, a, b;
  actor_v3_t *actor;
  if (actor_id >= NUM_ACTORS) {
    fatal_error(ERR_UNKNOWN_OPCODE);
    return;
  }
  actor = &actors.v3[actor_id];
  while ((sub = read_byte()) != 0xff) {
    kind = sub & 0x1f;
    if (!kind || kind > 20) {
      fatal_error(ERR_UNKNOWN_OPCODE);
      return;
    }
    opcode = (sub & 0xe0) | convert[kind - 1];
    param_mask = 0x80;
    switch (opcode & 0x1f) {
    case 0: resolve_next_param8(); break;       /* original dummy fields */
    case 1: actor_change_costume(actor_id, resolve_next_param8()); break;
    case 2:
      a = resolve_next_param8();
      b = resolve_next_param8();
      actor_speed_v3(actor_id, a, b);
      break;
    case 3: actors.sound[actor_id] = resolve_next_param8(); break;
    case 4: actor->walk_frame = resolve_next_param8(); break;
    case 5:
      actor->talk_start = resolve_next_param8();
      actor->talk_stop = resolve_next_param8();
      break;
    case 6: actor->stand_frame = resolve_next_param8(); break;
    case 7:                                  /* original unused animation */
      resolve_next_param8();
      resolve_next_param8();
      resolve_next_param8();
      break;
    case 8:
      actor_defaults_v3(actor_id);
      v3_obj_clear_classes(actor_id);
      break;
    case 9:
      actor->elevation = (int16_t)resolve_next_param16();
      break;
    case 10:
      actor->init_frame = 1;
      actor->walk_frame = 2;
      actor->stand_frame = 3;
      actor->talk_start = 4;
      actor->talk_stop = 5;
      break;
    case 11:
      a = resolve_next_param8();
      b = resolve_next_param8();
      actor_map_palette(actor_id, a, b);
      break;
    case 12: actors.talk_color[actor_id] = resolve_next_param8(); break;
    case 13: {
      uint8_t n = 0, ch;
      while ((ch = read_byte()) != 0) {
        if (n < ACTOR_NAME_LEN - 1) actors.name[actor_id][n++] = ch;
      }
      actors.name[actor_id][n] = 0;
      break;
    }
    case 14: actor->init_frame = resolve_next_param8(); break;
    case 16: actor->width = resolve_next_param8(); break;
    case 17:
      actor->scale_x = resolve_next_param8();
      actor->scale_y = resolve_next_param8();
      break;
    case 20:
      actor_ignore_boxes_v3(actor_id);
      break;
    default:
      fatal_error(ERR_UNKNOWN_OPCODE);
      return;
    }
  }
  vm_update_actors();
}

HSTATIC void actor_width_v3(void)
{
  varref_t ref = read_varref();
  uint8_t actor_id = resolve_next_param8();
  if (actor_id >= NUM_ACTORS) {
    fatal_error(ERR_UNKNOWN_OPCODE);
    return;
  }
  WRITE_VAR(ref, actors.v3[actor_id].width);
}

/* o5_animateActor uses an unshifted frame for ordinary v3 animations;
 * only F4..FF encode turn/direction/stop commands in their low bits. */
HSTATIC void animate_actor_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t animation = resolve_next_param8();
  uint8_t local_id;
  if (actor_id >= NUM_ACTORS) {
    fatal_error(ERR_UNKNOWN_OPCODE);
    return;
  }
  local_id = actors.local_id[actor_id];
  if (animation < 0xf4) {
    if (local_id != 0xff) actor_start_frame_v3(local_id, animation);
  }
  else if (local_id != 0xff) {
    actor_start_animation(local_id, animation);
  }
  else if ((animation & 0xfc) == 0xf8) {
    actors.dir[actor_id] = animation & 3;
  }
}

/* Text verb operations. Image verbs and string-resource names need the
 * corresponding resource/rendering support; reject them explicitly
 * rather than executing a v2 opcode on their remaining operands. */
HSTATIC void verb_ops_v3(void)
{
  uint8_t verb_id = resolve_next_param8();
  uint8_t slot = 0xff, i, sub;
  uint16_t x, y;
  char name[80];
  for (i = 1; i < MAX_VERBS; ++i) {
    if (vm_state.verbs.id[i] == verb_id && !vm_state.verbs.saveid[i]) {
      slot = i;
      break;
    }
  }
  while ((sub = read_byte()) != 0xff) {
    opcode = sub;
    param_mask = 0x80;
    switch (sub & 0x1f) {
    case 2: {                               /* inline name */
      uint8_t n = 0, ch;
      while ((ch = read_byte()) != 0) {
        if (n < sizeof(name) - 1) name[n++] = ch;
      }
      name[n] = 0;
      if (slot != 0xff) {
        vm_verb_new(slot, verb_id, vm_state.verbs.x[slot], vm_state.verbs.y[slot], name);
      }
      break;
    }
    case 3:
      i = resolve_next_param8();
      if (slot != 0xff) vm_state.verbs.color[slot] = i;
      break;
    case 4:
      i = resolve_next_param8();
      if (slot != 0xff) vm_state.verbs.hicolor[slot] = i;
      break;
    case 5:
      x = resolve_next_param16();
      y = resolve_next_param16();
      if (slot != 0xff) {
        vm_state.verbs.x[slot] = (uint8_t)(x >> 3);
        vm_state.verbs.y[slot] = (uint8_t)(y >> 3);
      }
      break;
    case 6:
      if (slot != 0xff) vm_verb_set_state(slot, 1);
      break;
    case 7:
      if (slot != 0xff) vm_verb_set_state(slot, 0);
      break;
    case 8:
      if (slot != 0xff) vm_verb_delete(slot);
      slot = 0xff;
      break;
    case 9: {
      uint8_t fresh = slot == 0xff;
      if (slot == 0xff) {
        for (i = 1; i < MAX_VERBS; ++i) {
          if (vm_state.verbs.id[i] == 0xff) {
            slot = i;
            break;
          }
        }
      }
      if (slot == 0xff) {
        fatal_error(ERR_UNKNOWN_VERB);
        return;
      }
      if (fresh) vm_verb_new(slot, verb_id, 0, 0, "");
      vm_state.verbs.color[slot] = 2;
      vm_state.verbs.hicolor[slot] = 14;
      vm_state.verbs.dimcolor[slot] = 8;
      vm_state.verbs.key[slot] = 0;
      vm_state.verbs.center[slot] = 0;
      vm_state.verbs.bkcolor[slot] = 0;
      vm_verb_set_state(slot, 0);
      break;
    }
    case 16:
      i = resolve_next_param8();
      if (slot != 0xff) vm_state.verbs.dimcolor[slot] = i;
      break;
    case 17:
      if (slot != 0xff) vm_verb_set_state(slot, 2);
      break;
    case 18:
      i = resolve_next_param8();
      if (slot != 0xff) vm_state.verbs.key[slot] = i;
      break;
    case 19:
      if (slot != 0xff) vm_state.verbs.center[slot] = 1;
      break;
    case 23:
      i = resolve_next_param8();
      if (slot != 0xff) vm_state.verbs.bkcolor[slot] = i;
      break;
    default:
      fatal_error(ERR_UNKNOWN_VERB);
      return;
    }
  }
  vm_update_verbs();
}

/* ScummVM o5_isLess and its siblings compare signed words and jump on
 * a false condition. Express the resulting branch directly, as v2 does.
 * The opcode names compare the second operand against the variable. */
HSTATIC void compare_v3(void)
{
  varref_t ref = read_varref();
  int16_t a = (int16_t)READ_VAR(ref);
  int16_t b = (int16_t)resolve_next_param16();
  int16_t offset = (int16_t)read_word();
  uint8_t branch = 0;
  switch (opcode & 0x7f) {
  case 0x04: branch = b < a;  break;  /* isGreaterEqual */
  case 0x38: branch = b > a;  break;  /* isLessEqual */
  case 0x44: branch = b >= a; break;  /* isLess */
  case 0x78: branch = b <= a; break;  /* isGreater */
  }
  if (branch) {
    pc += offset;
  }
}

extern uint16_t v3_cutscene_arg[5];
extern uint16_t v3_cutscene_pc[5];
extern uint8_t v3_cutscene_slot[5];
extern uint8_t v3_cutscene_depth;

/* print (0x14) and printEgo (0xD8): the actor, then sub-ops until $FF (at,
 * colour, clipped, erase, centre, height, overhead, mumble), a text string
 * (15) ending them. As ScummVM's decodeParseString, a string slot keeps
 * its position, colour, right edge and centring from print to print (the
 * game's defaults: 0,0, colour 15, right 319); overhead is per print. The
 * speech is in the actor's talk colour (the print colour is for actor 255);
 * actor 254 prints text that stays (slot 1); 252 and 253 are the message
 * box and the debug line, not shown. In the string a $FF escape is a
 * newline (1), keep text (2), wait (3), a variable's number (4), a verb
 * name (5), an actor's name (6), a string (7) or nothing (8); the words
 * after 4 to 7 are variable numbers. The text is placed by script_v3_text.c. */

static void print_v3(uint8_t actor_id)
{
  uint8_t save_op = opcode, save_mask = param_mask, sub, c;
  uint8_t slot = actor_id == 254 ? 1 : 0;
  v3_slot_t *sl = &v3_slot[slot];
  char *dest, *end;
  char last = 0;

  while ((sub = read_byte()) != 0xFF) {
    opcode = sub;
    param_mask = 0x80;
    sub &= 0x0F;
    if (sub == 1) {
      sl->color = resolve_next_param8();
    }
    else if (sub == 0) {
      sl->x = (int16_t)resolve_next_param16();
      sl->y = (int16_t)resolve_next_param16();
    }
    else if (sub == 2) {
      sl->right = (int16_t)resolve_next_param16();
    }
    else if (sub == 3 || sub == 8 || sub == 6) {   /* (6: v3's height, one word) */
      (void)resolve_next_param16();
      if (sub != 6) {
        (void)resolve_next_param16();
      }
    }
    else if (sub == 4) {
      sl->center = 1;
    }
    else if (sub == 15) {
      dest = message_dest();
      end = message_buffer + sizeof(message_buffer) - 8;
      if (slot) {
        dest = v3_text_slot();
        end = dest + V3_KEEP_LEN - 8;
      }
      while ((c = read_byte()) != 0) {
        if (c == 0xFF) {
          c = read_byte();
          if (c >= 4) {
            if (c != 8) {
              uint16_t ref = read_word();
              if (c == 4 && dest < end) {
                dest += sprintf(dest, "%d", (int16_t)v3_read_var(ref));
              }
            }
            continue;
          }
        }
        if (dest < end) *dest++ = (char)c;
        last = (char)c;
      }
      *dest = 0;
      break;
    }
  }
  opcode = save_op;
  param_mask = save_mask;
  if (slot) {                           /* text that stays */
    v3_text_keep();
  }
  else if (actor_id < 252) {            /* (252 and 253: the message box and the debug line) */
    say_line_finish(actor_id, last);
    if (actor_id == 0xff) message_color = sl->color;
  }
}

HSTATIC void print_op_v3(void)
{
  print_v3(resolve_next_param8());
}

HSTATIC void override_v3(void)
{
  if (opcode & 0x80) {
    print_v3((uint8_t)v3_read_var(1)); /* printEgo */
  }
  else if (read_byte()) {
    vm_begin_override();
    pc += 3;                                  /* the following jump */
  }
  else {
    vm_state.cs_override_pc = 0;
    vm_state.cs_proc_slot = 0xff;
    v3_write_var(5, 0);
  }
}

/* v3 globals 35/36 select the game's cutscene start/end scripts.
 * Keep the enclosing override so nested cutscenes cannot overwrite it. */
HSTATIC void cut_scene_v3(void)
{
  uint8_t depth, script_id;
  if (!(opcode & 0x80)) {
    read_word_vararg();
    depth = v3_cutscene_depth;
    if (depth == 5) {
      fatal_error(ERR_SCRIPT_RECURSION);
      return;
    }
    v3_cutscene_arg[depth] = v3_args_n ? v3_args[0] : (uint16_t)0;
    v3_cutscene_pc[depth] = vm_state.cs_override_pc;
    v3_cutscene_slot[depth] = vm_state.cs_proc_slot;
    ++v3_cutscene_depth;
    vm_state.cs_override_pc = 0;
    vm_state.cs_proc_slot = 0xff;
    script_id = (uint8_t)v3_read_var(35);
  }
  else {
    if (!v3_cutscene_depth) {
      fatal_error(ERR_UNKNOWN_OPCODE);
      return;
    }
    depth = --v3_cutscene_depth;
    v3_args[0] = v3_cutscene_arg[depth];
    v3_args_n = 1;
    vm_state.cs_override_pc = v3_cutscene_pc[depth];
    vm_state.cs_proc_slot = v3_cutscene_slot[depth];
    v3_write_var(5, 0);                      /* VAR_OVERRIDE */
    script_id = (uint8_t)v3_read_var(36);
  }
  if (script_id) {
    script_start(script_id);
  }
  /* A missing/already-running hook must not leak arguments to the next
   * script started by an unrelated opcode. */
  v3_args_n = 0;
}

HSTATIC void camera_at_v3(void)
{
  vm_camera_at((uint8_t)(resolve_next_param16() >> 3));
}

HSTATIC void camera_pan_to_v3(void)
{
  vm_camera_pan_to((uint8_t)(resolve_next_param16() >> 3));
}

HSTATIC void actor_x_v3(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, (uint16_t)actors.v3[actor_id].x);
}

HSTATIC void actor_y_v3(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, (uint16_t)actors.v3[actor_id].y);
}

/* startScript: the script, then its arguments (its locals). (Opcode bits
 * 5-6, freeze and recursive, not yet.) */
HSTATIC void start_script_v3(void)
{
  uint8_t script_id = resolve_next_param8();
  read_word_vararg();
#ifdef GAME_LOOM
  /* ScummVM: the way the original skipped the code wheel (the "Classic
   * Adventures" release): room 69's script 201 runs 205 instead */
  if (script_id == 201 && VAR_DIRECT8(VAR_SELECTED_ROOM) == 69) {
    script_id = 205;
  }
#endif
#ifdef GAME_INDY3
  /* ScummVM, Trac#5709 (also in the original): script 106 can give the
   * 15 IQ points of puzzle 30 where puzzle 29's 10 are due (script 125's
   * arguments); var 115 != 2 is that case */
  if (script_id == 125 && current_script_is(106) && v3_read_var(115) != 2 &&
      v3_args_n >= 2) {
    v3_args[0] = 29;
    v3_args[1] = 10;
  }
#endif
  script_start_flags(script_id, opcode);
  v3_args_n = 0;                          /* script zero may not start */
}

#ifdef GAME_LOOM
/* waitForActor (0x3B) is a no-op in Loom (ScummVM o3_waitForActor: it
 * isn't even given its operand); Indy 3 waits as before */
HS_LOOM void wait_for_actor_v3(void)
{
}

/* loadRoom (0x72): the cell in Loom's room 29 is shown as Rusty's close-up
 * (room 68) when Bobbin wears a disguise (costume other than 1); some
 * releases always show the plain one. ScummVM, script 112 */
HS_LOOM void current_room_v3(void)
{
  uint8_t room_no = resolve_next_param8();
  if (room_no == 29 && current_script_is(112)) {
    uint8_t ego = vm_read_var8(1);
    if (actors.costume[ego] != 1) {
      room_no = 68;
    }
  }
  vm_set_current_room(room_no);
}
#endif

/* v3 roomOps (0x33): two WORD parameters come BEFORE the sub-op byte
 * (ScummVM paramsBeforeOpcode); sub-ops 8 and 10 read further parameters
 * whose variable bits are the sub-op's own. Camera values are pixels. */
HSTATIC void room_ops_v3(void)
{
  uint16_t a = resolve_next_param16();
  uint16_t b = resolve_next_param16();
  uint8_t save_op = opcode, save_mask = param_mask;
  uint8_t sub = read_byte();
  opcode = sub;
  param_mask = 0x80;
  switch (sub & 0x1F) {
  case 1: {                                   /* scroll min, max */
    uint16_t lo = a >> 3, hi = b >> 3;
    uint16_t max_cam = room_width_chars - 20;
    if (lo < 20) lo = 20;
    if (hi < 20) hi = 20;
    if (lo > max_cam) lo = max_cam;
    if (hi > max_cam) hi = max_cam;
    vm_write_var(VAR_CAMERA_MIN, lo);
    vm_write_var(VAR_CAMERA_MAX, hi);
    break;
  }
  case 2:                                     /* colour a into slot b */
    fwd_gfx_copy_palette(14, U8(a), U8(b));
    vm_update_bg();
    break;
  case 7:                                     /* scale: two operand pairs */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    opcode = read_byte();
    param_mask = 0x80;
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    opcode = read_byte();
    param_mask = 0x40;
    (void)resolve_next_param8();
    break;
  case 8:                                     /* intensity: 3 bytes */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 9:                                     /* save/load: flag and slot */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 10:                                    /* fade effect */
    (void)resolve_next_param16();
    break;
  case 3:                                     /* screen(top, bottom) */
    v3_screen_top = U8(a);
    v3_screen_bottom = U8(b);
    gfx_set_screen(U8(a), U8(b));
    break;
  default:        /* shadow and shake effects are not implemented yet */
    break;
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* wait (0xAE): sub-op 1 actor, 2 message, 3 camera, 4 sentence. Until the
 * condition clears the opcode reruns next cycle. (Camera and sentence waits
 * pass for now.) */
static void wait_v3(void)
{
  uint8_t *at = pc - 1;
  uint8_t sub = read_byte();
  opcode = sub;
  switch (sub & 0x1f) {
  case 1: {
    uint8_t local_id = actors.local_id[resolve_next_param8()];
    uint8_t ws;
    if (local_id == 0xff) return;
    ws = local_actors.walking[local_id];
    if (ws == WALKING_STATE_FINISHED || ws == WALKING_STATE_STOPPED) return;
    break;
  }
  case 2:
    if (!vm_read_var8(VAR_MESSAGE_GOING)) return;
    break;
  default:
    return;
  }
  pc = at;
  break_script = 1;
}

/* 0x2E delay (v3: the ticks as they are, ScummVM o5_delay), 0xAE wait */
HSTATIC void delay_or_wait_v3(void)
{
  if (opcode & 0x80) {
    wait_v3();
    return;
  }
  {
    uint32_t d = (uint32_t)pc[0] | ((uint32_t)pc[1] << 8) | ((uint32_t)pc[2] << 16);
    pc += 3;
    vm_set_script_wait_timer(-1 - (int32_t)d);   /* (as v2's 0xFFFFFF - ticks) */
  }
}

/* v3 class lists (ScummVM o5_setClass / o5_ifClassOfIs): an object, then
 * classes (variable or word each, by its own opcode's bit 7) to $FF */
static uint8_t class_list_next(uint16_t *cls)
{
  uint8_t op = read_byte();
  if (op == 0xFF) {
    return 0;
  }
  opcode = op;
  param_mask = 0x80;
  *cls = resolve_next_param16();
  return 1;
}

/* setClass (0x5D/0xDD): each class set (bit 7) or cleared; 0 clears all */
HSTATIC void set_class_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask;
  uint16_t obj = resolve_next_param16(), cls;
  while (class_list_next(&cls)) {
    if (cls == 0) {
      v3_obj_clear_classes(obj);
    }
    else {
      v3_obj_put_class(obj, (uint8_t)cls, (uint8_t)(cls & 0x80));
    }
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* ifClassOfIs (0x1D/0x9D): on unless each class is as asked (bit 7: set) */
HSTATIC void if_class_of_is_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask, cond = 1, b;
  uint16_t obj = resolve_next_param16(), cls;
  int16_t offset;
  while (class_list_next(&cls)) {
    b = v3_obj_class(obj, (uint8_t)cls);
    if (((cls & 0x80) && !b) || (!(cls & 0x80) && b)) {
      cond = 0;
    }
  }
  opcode = save_op;
  param_mask = save_mask;
  offset = read_word();
  if (!cond) {
    pc += offset;
  }
}

/* setState (0x07/0x87): a state value, kept in the v3 object table. */
HSTATIC void set_state_v3(void)
{
  uint16_t obj_id = resolve_next_param16();
  uint8_t state = resolve_next_param8();
  uint8_t b = v3_obj_byte(obj_id, V3_OBJ_OWNER_STATE);   /* the v3 state: high 4 bits */
  v3_obj_set_byte(obj_id, V3_OBJ_OWNER_STATE, (uint8_t)((b & 0x0F) | (state << 4)));
  if (obj_id < sizeof(vm_state.global_game_objects)) {   /* (the engine's drawing: */
    if (state)                                           /*  its state bit, for now) */
      vm_state.global_game_objects[obj_id] |= OBJ_STATE;
    else
      vm_state.global_game_objects[obj_id] &= (uint8_t)~OBJ_STATE;
  }
  if (vm_get_local_object_id(obj_id) != 0xff) {
    vm_update_bg();
    vm_update_actors();
  }
}

/* debug (0x6B): a value, ignored. */
HSTATIC void debug_v3(void)
{
  resolve_next_param16();
}

HSTATIC void chain_script_v3(void)
{
  uint8_t script_id = resolve_next_param8();
  uint8_t new_page;
  read_word_vararg();
  if (script_is_room_object_script(active_script_slot)) {
    fatal_error(ERR_CHAINING_ROOM_SCRIPT);
  }
  res_deactivate_slot(proc_res_slot[active_script_slot]);
  new_page = res_provide(RES_TYPE_SCRIPT, script_id, 0);
  res_activate_slot(new_page);
  map_ds_resource(new_page);
  proc_res_slot[active_script_slot]                     = new_page;
  vm_state.proc_pc[active_script_slot]                  = 4;
  vm_state.proc_script_or_object_id[active_script_slot] = script_id;
  vm_state.proc_object_id_msb[active_script_slot]       = 0;
  v3_take_args(active_script_slot);
  pc = NEAR_U8_PTR(RES_MAPPED) + vm_state.proc_pc[active_script_slot];
}



/* ---- v3 opcodes whose byte means something else than in v2 ------------
 * (ScummVM's script_v5.cpp / script_v4.cpp; V3_OPCODES.md lists them.) */

/* and (0x17), multiply (0x1B), or (0x57), divide (0x5B): the result
 * variable, then a value; the variable becomes variable OP value. */
HSTATIC void arith_v3(void)
{
  varref_t ref = read_varref();
  int16_t v = (int16_t)resolve_next_param16();
  int16_t a = (int16_t)READ_VAR(ref);
  switch (opcode & 0x7f) {
  case 0x17: a &= v; break;
  case 0x57: a |= v; break;
  case 0x1b: a = (int16_t)(a * v); break;
  default:   a = v ? (int16_t)(a / v) : 0; break;   /* (ScummVM: an error) */
  }
  WRITE_VAR(ref, (uint16_t)a);
}

/* ifState (0x0F) and ifNotState (0x2F): an object, a state, a jump taken
 * when the test fails (ScummVM's jumpRelative). */
HSTATIC void if_state_v3(void)
{
  uint16_t obj = resolve_next_param16();
  uint8_t b = resolve_next_param8();
  int16_t offset = (int16_t)read_word();
  uint8_t st = (uint8_t)(v3_obj_byte(obj, V3_OBJ_OWNER_STATE) >> 4);
  uint8_t eq;
  eq = (uint8_t)(st == b);
  if ((opcode & 0x7f) == 0x2f || (opcode & 0x7f) == 0x6f) {
    eq = (uint8_t)!eq;
  }
  if (!eq) {
    pc += offset;
  }
}

/* startObject (0x37): an object, a verb, arguments (its locals) - the
 * object's verb script runs as if clicked, without a sentence. */
HSTATIC void start_object_v3(void)
{
  uint16_t obj = resolve_next_param16();
  uint8_t verb = resolve_next_param8();
  read_word_vararg();
  script_execute_object_script(verb, obj, 0); /* slot setup takes the arguments */
  v3_args_n = 0;                          /* object or verb may not exist */
}

/* stopObjectScript (0x6E): every script of that object stops. */
HSTATIC void stop_object_script_v3(void)
{
  uint16_t obj = resolve_next_param16();
  uint8_t slot;
  if (!obj) return;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if ((vm_state.proc_state[slot] & 7) != PROC_STATE_FREE &&
        !(vm_state.proc_type[slot] & PROC_TYPE_GLOBAL) &&
        (uint16_t)(vm_state.proc_script_or_object_id[slot] |
                   ((uint16_t)vm_state.proc_object_id_msb[slot] << 8)) == obj) {
      script_stop_slot(slot);
    }
  }
}

/* Freeze counts occupy unused V3 status bits and survive the existing save
 * format. Maximum depth is 15; never silently wrap to an unfrozen slot. */
HSTATIC void freeze_scripts_v3(void)
{
  uint8_t scr = resolve_next_param8();
  uint8_t slot;
  for (slot = 0; slot < NUM_SCRIPT_SLOTS; ++slot) {
    uint8_t state = vm_state.proc_state[slot];
    uint8_t depth = state & PROC_FLAGS_V3_FREEZE_COUNT;
    if ((state & 7) == PROC_STATE_FREE) continue;
    if (scr) {
      if (slot == active_script_slot) continue;
      if (scr < 0x80 &&
          (vm_state.proc_type[slot] & PROC_TYPE_FREEZE_RESISTANT)) continue;
      /* Treat a legacy frozen slot with no stored depth as one freeze. */
      if ((state & PROC_FLAGS_FROZEN) && !depth) {
        depth = PROC_FLAGS_V3_FREEZE_STEP;
      }
      if (depth == PROC_FLAGS_V3_FREEZE_COUNT) {
        fatal_error(ERR_CMD_STACK_OVERFLOW);
        return;
      }
      depth += PROC_FLAGS_V3_FREEZE_STEP;
      vm_state.proc_state[slot] =
          (state & (uint8_t)~PROC_FLAGS_V3_FREEZE_COUNT) | depth | PROC_FLAGS_FROZEN;
    }
    else if (state & PROC_FLAGS_FROZEN) {
      if (!depth) depth = PROC_FLAGS_V3_FREEZE_STEP;
      depth -= PROC_FLAGS_V3_FREEZE_STEP;
      state &= (uint8_t)~(PROC_FLAGS_V3_FREEZE_COUNT | PROC_FLAGS_FROZEN);
      vm_state.proc_state[slot] = state | depth | (depth ? PROC_FLAGS_FROZEN : 0);
    }
  }
}

/* isActorInBox (0x1F): an actor, a box; the jump is taken when it is not in it. */
HSTATIC void is_actor_in_box_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t box = resolve_next_param8();
  int16_t offset = (int16_t)read_word();
  if (!walkbox_contains_pixels(box, actors.v3[actor_id].x, actors.v3[actor_id].y)) {
    pc += offset;
  }
}

/* getInventoryCount (0x31) and findInventory (0x3D): over the inventory
 * list, the objects an owner has. */
HSTATIC void get_inventory_count_v3(void)
{
  varref_t ref = read_varref();
  uint8_t owner = resolve_next_param8();
  uint8_t i, n = 0;
  for (i = 0; i < MAX_INVENTORY; ++i) {
    if (vm_state.inv_objects[i] &&
        (v3_obj_byte(inv_get_global_object_id(i), V3_OBJ_OWNER_STATE) & 0x0F) == owner) {
      ++n;
    }
  }
  WRITE_VAR(ref, n);
}

HSTATIC void find_inventory_v3(void)
{
  varref_t ref = read_varref();
  uint8_t owner = resolve_next_param8();
  uint8_t idx = resolve_next_param8();
  uint8_t i, n = 1;
  uint16_t found = 0;
  for (i = 0; i < MAX_INVENTORY && !found; ++i) {
    if (vm_state.inv_objects[i]) {
      uint16_t o = inv_get_global_object_id(i);
      if ((v3_obj_byte(o, V3_OBJ_OWNER_STATE) & 0x0F) == owner && n++ == idx) {
        found = o;
      }
    }
  }
  WRITE_VAR(ref, found);
}

/* getVerbEntrypoint (0x0B): where an object's verb script starts (0: it
 * has none); the scripts only test for that. */
HSTATIC void get_verb_entrypoint_v3(void)
{
  varref_t ref = read_varref();
  uint16_t obj = resolve_next_param16();
  uint16_t verb = resolve_next_param16();
  uint8_t id = vm_get_local_object_id(obj), inv = 0, off = 0;
  if (id == 0xff) {
    id = inv_get_position_by_id(obj);
    inv = 1;
  }
  if (id != 0xff && verb < 0x100) {
    off = vm_get_room_object_script_offset((uint8_t)verb, id, inv);
  }
  WRITE_VAR(ref, off);
}

/* An inline string, as print has them: to its 0, a $FF escape taking a code
 * byte and, for codes 1, 2, 3 and 8, two more. */
static void skip_inline_string(void)
{
  uint8_t c;
  while ((c = read_byte()) != 0) {
    if (c == 0xFF) {
      c = read_byte();
      if (c != 1 && c != 2 && c != 3 && c != 8) {
        read_byte();
        read_byte();
      }
    }
  }
}

/* stringOps (0x27): the operands are read so that the script goes on; the
 * strings themselves are not kept yet (verb names come from verbOps). */
static void string_ops_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask;
  uint8_t sub = read_byte();
  opcode = sub;
  param_mask = 0x80;
  switch (sub & 0x1F) {
  case 1:                                 /* load: id, the string inline */
    (void)resolve_next_param8();
    skip_inline_string();
    break;
  case 2:                                 /* copy: to, from */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 3:                                 /* set char: id, index, value */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 4: {                               /* get char: result, id, index */
    varref_t ref = read_varref();
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    WRITE_VAR(ref, 0);
    break;
  }
  case 5:                                 /* create: id, length */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  default:
    break;
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* getStringWidth (0x67): result, string ID; no strings are kept yet. */
HSTATIC void get_string_width_v3(void)
{
  varref_t ref = read_varref();
  (void)resolve_next_param8();     /* string ID; no string storage yet */
  WRITE_VAR(ref, 0);
}

/* drawBox (0x3F): x, y, then a second opcode byte whose bits say how x2,
 * y2 and the colour are given. Parsed; nothing drawn yet. */
HSTATIC void draw_box_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask;
  (void)resolve_next_param16();
  (void)resolve_next_param16();
  opcode = read_byte();
  param_mask = 0x80;
  (void)resolve_next_param16();
  (void)resolve_next_param16();
  (void)resolve_next_param8();
  opcode = save_op;
  param_mask = save_mask;
}

/* oldRoomEffect (0x5C): a sub-op byte, with an effect number when it is 3
 * (a fade, which the screen does not do yet). */
HSTATIC void old_room_effect_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask;
  uint8_t sub = read_byte();
  if ((sub & 0x1F) == 3) {
    opcode = sub;
    param_mask = 0x80;
    (void)resolve_next_param16();
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* 0x2C: cursorCommand, and, with bit 7 (0xAC), expression. */
static int8_t v3_cursor_state;
static void expression_v3(void)
{
  int16_t stack[8];
  uint8_t sp = 0, sub;
  int16_t i;
  uint8_t save_op = opcode, save_mask = param_mask;
  varref_t dst = read_varref();
  while ((sub = read_byte()) != 0xFF) {
    opcode = sub;
    param_mask = 0x80;
    switch (sub & 0x1F) {
    case 1:
      if (sp < 8) stack[sp++] = (int16_t)resolve_next_param16();
      break;
    case 2:
      if (sp >= 2) { i = stack[--sp]; stack[sp - 1] = (int16_t)(stack[sp - 1] + i); }
      break;
    case 3:
      if (sp >= 2) { i = stack[--sp]; stack[sp - 1] = (int16_t)(stack[sp - 1] - i); }
      break;
    case 4:
      if (sp >= 2) { i = stack[--sp]; stack[sp - 1] = (int16_t)(stack[sp - 1] * i); }
      break;
    case 5:
      if (sp >= 2) { i = stack[--sp]; stack[sp - 1] = i ? (int16_t)(stack[sp - 1] / i) : 0; }
      break;
    case 6: {                             /* a whole opcode, its result in variable 0 */
      uint8_t op = read_byte();
      opcode = op;
      param_mask = 0x80;
      exec_opcode(op);
      if (sp < 8) stack[sp++] = (int16_t)v3_read_var(0);
      break;
    }
    default:
      break;
    }
  }
  opcode = save_op;
  param_mask = save_mask;
  WRITE_VAR(dst, sp ? (uint16_t)stack[sp - 1] : (uint16_t)0);
}

HSTATIC void cursor_or_expression_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask, sub;
  if (opcode & 0x80) {
    expression_v3();
    return;
  }
  sub = read_byte();
  opcode = sub;
  param_mask = 0x80;
  switch (sub & 0x1F) {
  case 1: case 5:                         /* cursor on, soft on */
    v3_cursor_state = (sub & 0x1F) == 1 ? 1 : (int8_t)(v3_cursor_state + 1);
    break;
  case 2: case 6:                         /* cursor off, soft off */
    v3_cursor_state = (sub & 0x1F) == 2 ? 0 : (int8_t)(v3_cursor_state - 1);
    break;
  case 10:                                /* cursor image: number, charset letter */
  case 14:                                /* (v3) charset init: two values */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 11:                                /* hotspot: cursor, x, y */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 12: case 13:                       /* set cursor, set charset */
    (void)resolve_next_param8();
    break;
  default:                                /* 3, 4, 7, 8: userPut (input on/off) */
    break;
  }
  if ((sub & 0x1F) == 1 || (sub & 0x1F) == 2 || (sub & 0x1F) == 5 || (sub & 0x1F) == 6) {
    vm_change_ui_flags(v3_cursor_state > 0 ? (uint8_t)(UI_FLAGS_APPLY_CURSOR | UI_FLAGS_ENABLE_CURSOR)
                                           : (uint8_t)UI_FLAGS_APPLY_CURSOR);
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* pickupObject (0x50): the v2 handler, and the object's v3 owner, state
 * and untouchable class. */
HSTATIC void pick_up_object_v3(void)
{
  uint8_t *start = pc;
  uint8_t save_op = opcode, save_mask = param_mask;
  uint16_t obj = resolve_next_param16();     /* (read once here, again below) */
  pc = start;
  opcode = save_op;
  param_mask = save_mask;
  pick_up_object();
  if (obj && obj != 0xffff && inv_object_available(obj)) {
    v3_obj_set_byte(obj, V3_OBJ_OWNER_STATE,
                    (uint8_t)((1 << 4) | (VAR_DIRECT8(VAR_SELECTED_ACTOR) & 0x0F)));
    v3_obj_put_class(obj, 24, 1);
  }
}

/* setOwnerOf (0x29): object (word), owner. The owner is kept in the VM's
 * mirror (set_owner_of: it also removes the object from the inventory when
 * the owner is 0) and in the object table, as ScummVM's putOwner. */
HSTATIC void set_owner_of_v3(void)
{
  uint8_t *start = pc;
  uint8_t save_op = opcode, save_mask = param_mask, owner;
  uint16_t obj = resolve_next_param16();
  owner = resolve_next_param8();
  pc = start;
  opcode = save_op;
  param_mask = save_mask;
  set_owner_of();
  if (obj && obj < V3_NUM_OBJECTS) {
    v3_obj_set_byte(obj, V3_OBJ_OWNER_STATE,
        (uint8_t)((v3_obj_byte(obj, V3_OBJ_OWNER_STATE) & 0xf0) | (owner & 0x0f)));
  }
}

/* 0x18: jumpRelative, and with bit 7 (0x98) systemOps: restart, pause, quit. */
HSTATIC void jump_or_system_ops_v3(void)
{
  uint8_t sub;
  if (!(opcode & 0x80)) {
    pc += (int16_t)read_word();
    return;
  }
  sub = read_byte();
  if (sub == 1) {
    vm_flags |= VM_FLAGS_RESET_RESTART;
  }
}

/* 0x27: stringOps, and with bit 7 (0xA7) saveLoadVars: a byte, no more. */
HSTATIC void string_or_save_vars_v3(void)
{
  uint8_t saved_opcode, saved_mask, sub;
  if (!(opcode & 0x80)) {
    string_ops_v3();
    return;
  }

  saved_opcode = opcode;
  saved_mask = param_mask;
  (void)read_byte();               /* 1 = save, otherwise load */
  while ((sub = read_byte()) != 0) {
    opcode = sub;
    param_mask = 0x80;
    switch (sub & 0x1f) {
    case 1:                        /* first and last variable references */
      (void)read_varref();
      (void)read_varref();
      break;
    case 2:                        /* first and last string IDs */
      (void)resolve_next_param8();
      (void)resolve_next_param8();
      break;
    case 3:                        /* filename */
      skip_inline_string();
      break;
    case 4:                        /* stop */
    case 0x1f:                     /* close */
      opcode = saved_opcode;
      param_mask = saved_mask;
      return;
    default:
      break;
    }
  }
  opcode = saved_opcode;
  param_mask = saved_mask;
}

/* 0x2B: delayVariable, and with bit 7 (0xAB) saveRestoreVerbs: a sub-op,
 * then the first and last verb and a save id. As ScummVM's: save (1) hides
 * the live verbs under the id, restore (2) kills the live ones and brings
 * the saved back, delete (3) kills the saved. */
HSTATIC void delay_var_or_save_verbs_v3(void)
{
  uint8_t sub, a, b, c, save_op = opcode, save_mask = param_mask;
  if (!(opcode & 0x80)) {
    sleep_for_variable();
    return;
  }
  sub = read_byte();
  opcode = sub;
  param_mask = 0x80;
  a = resolve_next_param8();
  b = resolve_next_param8();
  c = resolve_next_param8();
  vm_verb_save_restore(sub, a, b, c);
  opcode = save_op;
  param_mask = save_mask;
}

/* waitForSentence (0x4C): waits while a sentence is queued or the sentence
 * script (script variable 33) is running (ScummVM o3_waitForSentence). */
HSTATIC void wait_for_sentence_v3(void)
{
  if (opcode & 0x80) {
    wait_for_sentence_else_psuedo_room();     /* 0xCC: pseudo room */
    return;
  }
  if (sentence_stack.num_entries == 0 && !vm_is_script_running((uint8_t)v3_read_var(33))) {
    return;
  }
  --pc;
  break_script = 1;
}

/* actorFromPos (0x15): result, x, y in pixels (words). */
HSTATIC void find_actor_v3(void)
{
  varref_t ref = read_varref();
  int16_t x = (int16_t)resolve_next_param16();
  int16_t y = (int16_t)resolve_next_param16();
  WRITE_VAR(ref, actor_find_v3(x, y));
}

/* putActorAtObject (0x0E): actor, object. As ScummVM: the object's walk-to
 * point in pixels, or (240,120) when it is not in this room. */
HSTATIC void put_actor_at_object_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t object_id = resolve_next_param16();
  int16_t x, y;
  uint8_t dir;
  if (!vm_get_object_walk_v3(object_id, &x, &y, &dir)) {
    x = 240;
    y = 120;
  }
  actor_place_pixels_v3(actor_id, x, y);
}

/* getActorElevation (0x06): result, actor. */
HSTATIC void get_actor_elevation_v3(void)
{
  varref_t ref = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(ref, (uint16_t)actors.v3[actor_id].elevation);
}

/* resourceRoutines (0x0C): the sub-op comes FIRST, then the resource number
 * (not for 17, clear heap), and a second operand for 20 (load object).
 * Resources are loaded when used, so this only keeps the script in step. */
HSTATIC void resource_routines_v3(void)
{
  uint8_t save_op = opcode, save_mask = param_mask;
  uint8_t sub = read_byte();
  opcode = sub;
  param_mask = 0x80;
  if (sub != 17) {
    (void)resolve_next_param8();
    if ((sub & 0x3F) == 20) {
      (void)resolve_next_param16();
    }
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* getActorFacing (0x63): result, actor; in degrees (v2's 0..3 are left,
 * right, up, down). */
HSTATIC void get_actor_facing_v3(void)
{
  varref_t ref = read_varref();
  uint8_t actor_id = resolve_next_param8();
  /* o5_getActorFacing returns the old-style direction, not degrees. */
  WRITE_VAR(ref, actors.dir[actor_id] & 3);
}

/* loadRoomWithEgo (0x24): the object, the room, and the pixel position to
 * walk to (two signed words, -1 for none) - v2 has bytes. */
HSTATIC void load_room_with_ego_v3(void)
{
  SAVE_DS_AUTO_RESTORE

  uint16_t arrive_at_object_id = resolve_next_param16();
  uint8_t  new_room_id         = resolve_next_param8();
  int16_t  walk_x              = (int16_t)read_word();
  int16_t  walk_y              = (int16_t)read_word();
  uint8_t  actor_id            = VAR_DIRECT8(VAR_SELECTED_ACTOR);

  actor_put_in_room(actor_id, new_room_id);
  /* (the room changes: no script bytes are read from here on) */
  vm_set_current_room(new_room_id);
  {
    int16_t x, y;
    uint8_t dir;
    if (vm_get_object_walk_v3(arrive_at_object_id, &x, &y, &dir)) {
      dir = actor_invert_direction(dir);
      actor_place_pixels_v3(actor_id, x, y);
      actor_change_direction(actors.local_id[actor_id], dir);
      actor_stop_and_turn(actor_id, dir);
    }
  }
  vm_set_camera_to(actors.x[actor_id]);
  vm_set_camera_follow_actor(actor_id);
  vm_revert_sentence();
  if (walk_x != -1) {
    actor_walk_pixels_v3(actor_id, walk_x, walk_y, 0xff);
  }
}

/* findObject (0x35): the mouse position is in pixels, in variables that
 * hold more than a byte: read the operands wide, to the engine's units. */
static uint16_t param_byte_wide(void)
{
  uint16_t v;
  if (opcode & param_mask) {
    v = v3_read_var(read_varref());
  }
  else {
    v = read_byte();
  }
  param_mask >>= 1;
  return v;
}

HSTATIC void find_object_v3(void)
{
  varref_t ref = read_varref();
  uint16_t x = param_byte_wide();
  uint16_t y = param_byte_wide();
  WRITE_VAR(ref, vm_get_object_at((uint8_t)(x >> 3), (uint8_t)(y >> 1)));
}
