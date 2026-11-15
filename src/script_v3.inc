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
static void put_actor_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t x = resolve_next_param16();
  uint16_t y = resolve_next_param16();
  actor_place_at(actor_id, (uint8_t)(x >> 3), (uint8_t)(y >> 1));
}

static void walk_to_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint16_t x = resolve_next_param16();
  uint16_t y = resolve_next_param16();
  actor_walk_to(actor_id, (uint8_t)(x >> 3), (uint8_t)(y >> 1), 0xff);
}

/* Old-bundle drawObject uses word operands, but its coordinates are
 * eight-pixel units (unlike putActor's pixels). $00FF keeps both axes.
 * Consume all three operands even when the object is not in this room. */
extern uint8_t num_objects;       /* (vm.c) */

static void draw_object_v3(void)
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

static void put_actor_in_room_v3(void)
{
  uint8_t actor_id = resolve_next_param8();
  uint8_t room_id = resolve_next_param8();
  actor_put_in_room(actor_id, room_id);
  if (!room_id) {
    actor_place_at(actor_id, 0, 0);
  }
}

/* ScummVM o5_isLess and its siblings compare signed words and jump on
 * a false condition. Express the resulting branch directly, as v2 does.
 * The opcode names compare the second operand against the variable. */
static void compare_v3(void)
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

static void override_v3(void)
{
  if (opcode & 0x80) {
    say_line_with_actor((uint8_t)v3_read_var(1)); /* printEgo */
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
static void cut_scene_v3(void)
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

static void camera_at_v3(void)
{
  vm_camera_at((uint8_t)(resolve_next_param16() >> 3));
}

static void camera_pan_to_v3(void)
{
  vm_camera_pan_to((uint8_t)(resolve_next_param16() >> 3));
}

static void actor_x_v3(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, (uint16_t)actors.x[actor_id] << 3);
}

static void actor_y_v3(void)
{
  varref_t var_idx = read_varref();
  uint8_t actor_id = resolve_next_param8();
  WRITE_VAR(var_idx, (uint16_t)actors.y[actor_id] << 1);
}

/* startScript: the script, then its arguments (its locals). (Opcode bits
 * 5-6, freeze and recursive, not yet.) */
static void start_script_v3(void)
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
  script_start(script_id);
}

#ifdef GAME_LOOM
/* waitForActor (0x3B) is a no-op in Loom (ScummVM o3_waitForActor: it
 * isn't even given its operand); Indy 3 waits as before */
static void wait_for_actor_v3(void)
{
}

/* loadRoom (0x72): the cell in Loom's room 29 is shown as Rusty's close-up
 * (room 68) when Bobbin wears a disguise (costume other than 1); some
 * releases always show the plain one. ScummVM, script 112 */
static void current_room_v3(void)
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
static void room_ops_v3(void)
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
  case 8:                                     /* intensity: 3 bytes */
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    (void)resolve_next_param8();
    break;
  case 3:                                     /* screen(top, bottom) */
    gfx_set_screen(U8(a), U8(b));
    break;
  default:        /* 4 shadow, 5/6 shake, 10 fade: no
                     effect yet (the screen's top is fixed at row 16) */
    break;
  }
  opcode = save_op;
  param_mask = save_mask;
}

/* verbOps (0x7A): the verb by its id, then sub-ops until $FF (ScummVM
 * o5_verbOps; the sub-op's own parameter bits). Text verbs are drawn;
 * image verbs (1, 22: a distaff note, a scroll arrow) and the colours, keys
 * and centring are read and set aside for now. */
static void verb_ops_v3(void)
{
  uint8_t verb = resolve_next_param8();
  uint8_t slot = vm_verb_find(verb);
  uint8_t sub, save_op = opcode, save_mask = param_mask;
  char name[80];
  while ((sub = read_byte()) != 0xFF) {
    opcode = sub;
    param_mask = 0x80;
    switch (sub & 0x1F) {
    case 2:                                   /* name (inline) */
      read_null_terminated_string(name);
      if (slot != 0xff) vm_verb_set_name(slot, name);
      break;
    case 5: {                                 /* at x, y (pixels) */
      uint16_t x = resolve_next_param16();
      uint16_t y = resolve_next_param16();
      if (slot != 0xff) vm_verb_set_xy(slot, (uint8_t)(x >> 3), (uint8_t)(y >> 3));
      break;
    }
    case 6:  if (slot != 0xff) vm_verb_set_state(slot, 1); vm_update_verbs(); break;
    case 7:  if (slot != 0xff) vm_verb_set_state(slot, 0); vm_update_verbs(); break;
    case 8:  if (slot != 0xff) { vm_verb_delete(slot); slot = 0xff; } break;
    case 9:  slot = vm_verb_create(verb); break;
    case 17: if (slot != 0xff) vm_verb_set_state(slot, 2); vm_update_verbs(); break;
    case 1: case 20:                          /* image / name string: a word */
      resolve_next_param16();
      break;
    case 22:                                  /* image in a room: word, byte */
      resolve_next_param16();
      resolve_next_param8();
      break;
    case 19:                                  /* centre */
      break;
    default:                                  /* colours, key: a byte */
      resolve_next_param8();
      break;
    }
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
static void delay_or_wait_v3(void)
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
static void set_class_v3(void)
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
static void if_class_of_is_v3(void)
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
static void set_state_v3(void)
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
static void debug_v3(void)
{
  resolve_next_param16();
}

static void chain_script_v3(void)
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

