/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* The v3 opcode table (Loom, Indiana Jones and the Last Crusade): the
 * handlers as ScummVM's ScummEngine_v3 / v3old, in the order of the opcode
 * byte (the VM runs opcode & 0x7F: 0x80-0xFF share the entry of 0x00-0x7F
 * and a handler reads bit 7 itself). It is a table of addresses in the bank
 * (256 bytes): the same as a C switch returning each handler took 1,030, and
 * a table filled at start-up 256 more of RAM. The handlers are not static
 * so that this assembly can name them (HSTATIC in script.c). */
asm {
_v3_op_table
    FDB _stop_or_break
    FDB _put_actor_v3
    FDB _start_music
    FDB _actor_room
    FDB _compare_v3
    FDB _draw_object
    FDB _get_actor_elevation
    FDB _set_state_v3
    FDB _jump_if_equal
    FDB _face_towards
    FDB _start_script
    FDB _get_verb_entrypoint_v3
    FDB _resource_routines_v3
    FDB _walk_to_actor
    FDB _put_actor_at_object
    FDB _if_state_v3
    FDB _owner_of
    FDB _animate_actor_v3
    FDB _camera_pan_to_v3
    FDB _actor_ops_v3
    FDB _print_op_v3
    FDB _find_actor_v3
    FDB _random_number
    FDB _arith_v3
    FDB _jump_or_system_ops_v3
    FDB _do_sentence
    FDB _assign_variable
    FDB _arith_v3
    FDB _start_sound
    FDB _if_class_of_is_v3
    FDB _walk_to_v3
    FDB _is_actor_in_box_v3
    FDB _stop_or_break
    FDB _put_actor_v3
    FDB _savegame_operation
    FDB _actor_y
    FDB _load_room_with_ego_v3
    FDB _draw_object
    FDB _assign_array
    FDB _string_or_save_vars_v3
    FDB _jump_if_or_if_not_equal_zero
    FDB _set_owner_of
    FDB _start_script
    FDB _delay_var_or_save_verbs_v3
    FDB _cursor_or_expression_v3
    FDB _put_actor_in_room_v3
    FDB _delay_or_wait_v3
    FDB _if_state_v3
    FDB _set_box
    FDB _get_inventory_count_v3
    FDB _camera_at_v3
    FDB _room_ops_v3
    FDB _proximity
    FDB _find_object_v3
    FDB _walk_to_object
    FDB _start_object_v3
    FDB _compare_v3
    FDB _do_sentence
    FDB _subtract
#ifdef GAME_LOOM
    FDB _wait_for_actor_v3
#else
    FDB _wait_for_actor
#endif
    FDB _stop_sound
    FDB _find_inventory_v3
    FDB _walk_to_v3
    FDB _draw_box_v3
    FDB _cut_scene_v3
    FDB _put_actor_v3
    FDB _chain_script_v3
    FDB _actor_x
    FDB _compare_v3
    FDB _draw_object
    FDB _increment_or_decrement
    FDB _set_state_v3
    FDB _jump_if_not_equal
    FDB _face_towards
    FDB _start_script
    FDB _get_verb_entrypoint_v3
    FDB _wait_for_sentence_else_psuedo_room
    FDB _walk_to_actor
    FDB _put_actor_at_object
    FDB _if_state_v3
    FDB _pick_up_object
    FDB _animate_actor_v3
    FDB _camera_follows_actor
    FDB _actor_ops_v3
    FDB _new_name_of
    FDB _find_actor_v3
    FDB _actor_moving
    FDB _arith_v3
    FDB _override_v3
    FDB _do_sentence
    FDB _add
    FDB _arith_v3
    FDB _old_room_effect_v3
    FDB _set_class_v3
    FDB _walk_to_v3
    FDB _is_actor_in_box_v3
    FDB _freeze_scripts_v3
    FDB _put_actor_v3
    FDB _stop_script
    FDB _get_actor_facing
    FDB _load_room_with_ego_v3
    FDB _draw_object
    FDB _closest_actor
    FDB _get_string_width_v3
    FDB _script_running
    FDB _set_owner_of
    FDB _start_script
    FDB _debug_v3
    FDB _actor_width_v3
    FDB _put_actor_in_room_v3
    FDB _stop_object_script_v3
    FDB _if_state_v3
    FDB _lights
    FDB _actor_costume
#ifdef GAME_LOOM
    FDB _current_room_v3
#else
    FDB _current_room
#endif
    FDB _room_ops_v3
    FDB _proximity
    FDB _find_object_v3
    FDB _walk_to_object
    FDB _start_object_v3
    FDB _compare_v3
    FDB _do_sentence
    FDB _verb_ops_v3
    FDB _actor_box
    FDB _sound_running
    FDB _find_inventory_v3
    FDB _walk_to_v3
    FDB _draw_box_v3
}

/* Call the handler for an opcode (0-127). */
static void call_v3_op(uint8_t op)
{
  asm {
    LDB :op
    LDX #_v3_op_table
    ABX
    ABX
    LDX ,X
    JSR ,X
  }
}
