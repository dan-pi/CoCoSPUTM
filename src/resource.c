/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 * Derived from MEGASPUTM and ScummVM; see COPYRIGHT for full attributions.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* MEGASPUTM - Graphic Adventure Engine for the MEGA65
 *
 * MEGASPUTM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "resource.h"
#include "diskio.h"
#include "dma.h"
#include "error.h"
#include "map.h"
#include "memory.h"
#include "sound_mod.h"
#include "util.h"
#include "vm.h"
#ifdef COSTUME_AREA
#include "costume_heap.h"
#include "actor.h"
#endif
#include <stdint.h>
#include <string.h>

//#define HEAP_DEBUG_OUT 1

//-----------------------------------------------------------------------------------------------


//-----------------------------------------------------------------------------------------------

#ifdef GAME_INDY3
/* Indy 3's rooms are up to three quarters of the heap: keep small scripts out
 * of the way below them (Indy 3's opening script is 6 pages) */
#define SMALL_RES_THRESHOLD 9
#else
#define SMALL_RES_THRESHOLD 6
#endif

enum heap_strategy_t {
  HEAP_STRATEGY_FREE_ONLY,
  HEAP_STRATEGY_ALLOW_UNLOCKED,
  HEAP_STRATEGY_ALLOW_LOCKED
};

//-----------------------------------------------------------------------------------------------

uint8_t page_res_type[256];
#if defined(GAME_INDY3) || defined(SCUMM_V4)
extern uint8_t page_res_index[256];    /* res_index.c */
#else
uint8_t page_res_index[256];
#endif
#ifdef GAME_MM
uint8_t music_res_loaded = 0;
#endif

//-----------------------------------------------------------------------------------------------

// Private resource functions
static void set_flags(uint8_t slot, uint8_t flags);
static void clear_flags(uint8_t slot, uint8_t flags);
static void reset_flags(uint8_t slot, uint8_t flags);
static uint16_t find_resource(uint8_t type, uint8_t id, uint8_t hint);
static uint16_t find_and_set_flags(uint8_t type, uint8_t id, uint8_t hint, uint8_t flags);
static uint16_t find_and_clear_flags(uint8_t type, uint8_t id, uint8_t hint, uint8_t flags);
static uint8_t allocate_optimized(uint8_t type, uint8_t id, uint8_t num_pages);
#ifdef COSTUME_AREA
static res_page_t allocate_costume(uint8_t id, uint8_t num_pages);
static res_page_t repack_costumes(uint8_t id, uint8_t num_pages);
static res_page_t find_costume(uint8_t id);
#endif
static uint16_t allocate(uint8_t type, uint8_t id, uint8_t num_pages, uint8_t start_page, uint8_t end_page);
static uint16_t find_free_block_range(uint8_t num_pages, uint8_t strategy, uint8_t start_page, uint8_t end_page);
static void free_resource(uint8_t slot);
static uint8_t defragment_memory(void);
static void clear_inactive_blocks(void);
static uint8_t get_free_heap_index(void);
static void print_heap(void);

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup res_init Resource Init Functions
  * @{
  */

/**
  * @brief Initializes the resource memory
  *
  * This function initializes the resource memory by setting all pages to
  * RES_TYPE_NONE.
  *
  * Code section: code_init
  */
void res_init(void)
{
  memset(page_res_type, RES_TYPE_NONE, 256);
  memset(page_res_index, 0, 256);
#ifdef COSTUME_AREA
  cost_init();
#endif
}

/** @} */ // res_init

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup res_public Resource Public Functions
  * @{
  */

/**
  * @brief Ensure a resource is available in memory
  *
  * This function ensures that a resource is available in memory. If the resource
  * is not already in memory, it will be loaded from disk. The function returns
  * the page of the resource in the resource memory. Use map_ds_resource() to
  * map the resource memory to the data segment.
  *
  * In Zak, larger MOD sound resources will not be loaded into
  * heap to avoid out of memory issues after heap fragmentation (the mod sounds are large).
  * Therefore, we only do a dummy load into NULL, which will make sure the file blocks are
  * at least in attic ram disk cache and can be quickly loaded via res_load_sound() later.
  *
  * The resource is identified by a type and an id. The type is a combination of
  * the resource type and flags. The resource type is the lower 3 bits of the type
  * (see res_type_flags_t) and the flags are the upper 5 bits (see res_type_flags_t). 
  * The id is a number that identifies the resource within its type.
  *
  * @param type_and_flags Resource type to provide
  * @param id Resource ID to provide
  * @param hint The position in the page list to start searching for the resource
  * @return Page of the resource in the resource memory
  *
  * Code section: code_main
  */
#ifdef COSTUME_AREA
uint8_t res_provide(uint8_t type, uint8_t id, uint8_t hint)
{
  return (uint8_t)res_provide_page(type, id, hint);
}

res_page_t res_provide_page(uint8_t type, uint8_t id, uint8_t hint)
#else
uint8_t res_provide(uint8_t type, uint8_t id, uint8_t hint)
#endif
{
  SAVE_CS_AUTO_RESTORE
  
  if (type == RES_TYPE_SOUND) {
    // Sound resource numbering and preload policy differ between the games.
#ifdef GAME_MM
    if (use_sid_sounds) {
      if (id < 6) {
        return 0;
      }
    }
    else {
      // we don't load sounds 6 and 63 as those are never used
      if (id == 6 || id == 63) {
        return 0;
      }
      MAP_CS_SOUND
      if (sound_is_music_id(id)) {
        res_provide_music(id);
        return 0;
      }
    }
#else
    if (use_sid_sounds) {
      if ((id < 6) && (id != 2)) {
        return 0;
      }
    }
    else {
      // large mod sounds never live in the resource heap, but will get loaded directly into an sfx buffer
      // by play() using res_load_sound()
      // we only do the dummy load here to make sure the actual load later won't produce a physical
      // disk access
      // (remember that res_provide for music/sounds is only used to pre-load them, avoiding slow disk access
      // at the moment they get triggered)
      if (id) {
        res_load_sound(id, NULL);
      }
      return 0;
    }

    //debug_out("res_prov sound %d", id);
#endif
  }

  uint8_t i = hint;
  do {
    if(page_res_index[i] == id && (page_res_type[i] & RES_TYPE_MASK) == type) {
      return i;
    }
    i++;
  }
  while(i != hint);
#ifdef COSTUME_AREA
  if (type == RES_TYPE_COSTUME) {
    res_page_t at = cost_find(id);
    if (at != COST_NONE) {
      return at;
    }
  }
#endif

  MAP_CS_DISKIO
  uint16_t chunk_size = diskio_start_resource_loading(type, id);
  //debug_out("Loading resource type %d id %d, size %d", type, id, chunk_size);

  if (chunk_size == 0) {
    return 0;
  }
 
  MAP_CS_MAIN_PRIV
  uint8_t num_pages = U8((chunk_size + 255) / 256);
#ifdef COSTUME_AREA
  res_page_t allocated_page = type == RES_TYPE_COSTUME
                                ? allocate_costume(id, num_pages)
                                : (res_page_t)allocate_optimized(type, id, num_pages);
  if (allocated_page == COST_NONE) {
    return repack_costumes(id, num_pages);
  }
#else
  uint8_t allocated_page = allocate_optimized(type, id, num_pages);
#endif
  MAP_CS_DISKIO
  diskio_continue_resource_loading_page(allocated_page);
#ifdef GAME_MM

  if (type == RES_TYPE_SCRIPT && id == 167) {
    uint8_t saved_ds[MAP_DS_SAVE_SIZE];
    uint8_t *dest;
    map_save_ds(saved_ds);
    dest = map_ds_resource(allocated_page);
    if (dest[0x129] == 0xa8 && dest[0x12a] == 67) {
      dest[0x129] = 0x6e;
      dest[0x12a] = 0x18;
    }
    map_restore_ds(saved_ds);
  }
#endif

#ifdef HEAP_DEBUG_OUT  
  MAP_CS_MAIN_PRIV
  print_heap();
#endif

  return allocated_page;
}

#ifdef GAME_MM
void res_provide_music(uint8_t id)
{
  if (music_res_loaded == id) {
    return;
  }
  SAVE_CS_AUTO_RESTORE
  MAP_CS_DISKIO
  uint16_t chunk_size = diskio_start_resource_loading(RES_TYPE_SOUND, id);
  diskio_continue_resource_loading(HUGE_U8_PTR(MUSIC_DATA));
  music_res_loaded = id;
}
#else
/**
 * @brief Pre-caches a resource by doing a dummy load on it
 *
 * The dummy load will make sure it is available in disk cache (attic ram).
 * Future accesses of that resource will not result in physical disk accesses
 * anymore which is typically the intention when pre-loading resources.
 */
void res_precache(uint8_t type, uint8_t id)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV

  if (find_resource(type, id, 0) != 0xffff) {
    // resource is already available in heap, no need to pre-cache anymore
    return;
  }

  MAP_CS_DISKIO
  if (diskio_start_resource_loading(type, id)) {
    diskio_continue_resource_loading(NULL);
  }
}

/**
 * @brief Special case implementation for mod sounds, loading it directly to a target address
 *
 * Bypassing resource memory in case of large sfx (> SMALL_RES_THRESHOLD pages)!
 * Pass NULL if file blocks shall be cached but no data actually get loaded to the target addesss
 * (just doing disk cache warmup).
 *
 * Small sounds will still get loaded into heap first to make access faster later, and then copied to dest.
 */
#endif

/**
  * @brief Deactivates all resources in memory
  *
  * This function deactivates all resources in memory, except for heap resources.
  *
  * Code section: code_main
  */
void res_deactivate_and_unlock_all(void)
{
  uint8_t i = 0;
  do {
    if ((page_res_type[i] & RES_TYPE_MASK) != RES_TYPE_HEAP) {
      page_res_type[i] &= U8(~(RES_ACTIVE_MASK | RES_LOCKED_MASK));
    }
  }
  while (++i != 0);
#ifdef COSTUME_AREA
  cost_release_all();
#endif
#ifdef HEAP_DEBUG_OUT
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  print_heap();
#endif
}

/**
  * @brief Provides a 32 bit pointer to a resource in memory
  * 
  * @param slot The page of the resource in the resource memory
  * @return The 32 bit pointer to the resource
  */
uint8_t __huge *res_get_huge_ptr(uint8_t slot)
{
  return (uint8_t __huge *)(RESOURCE_BASE + (uint16_t)slot * 256);
}

/**
  * @brief Locks a resource in memory
  *
  * This function locks a resource in memory. The resource will not be overwritten
  * by other resources if possible. This is useful for resources that are used frequently and
  * should not be reloaded from disk. However, it is not guaranteed that the resource will
  * remain in memory. If memory allocations can't be satisfied by just freeing unlocked
  * resources, locked resources will be freed as well.
  *
  * @param type Resource type and flags
  * @param id Resource ID
  * @param hint The position in the page list to start searching for the resource
  *
  * Code section: code_main
  */
void res_lock(uint8_t type, uint8_t id, uint8_t hint)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  find_and_set_flags(type, id, hint, RES_LOCKED_MASK);
#ifdef COSTUME_AREA
  if ((type & RES_TYPE_MASK) == RES_TYPE_COSTUME) {
    cost_lock(id, 1);
  }
#endif
#ifdef HEAP_DEBUG_OUT
  //debug_out("Locking resource type %d id %d", type, id);
  print_heap();
#endif
}

/**
  * @brief Unlocks a resource in memory
  *
  * This function unlocks a resource in memory. The resource will be overwritten
  * by other resources if necessary.
  *
  * @param type Resource type and flags
  * @param id Resource ID
  * @param hint The position in the page list to start searching for the resource
  *
  * Code section: code_main
  */
void res_unlock(uint8_t type, uint8_t id, uint8_t hint)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  uint16_t slot = find_and_clear_flags(type, id, hint, RES_LOCKED_MASK);
#ifdef COSTUME_AREA
  if ((type & RES_TYPE_MASK) == RES_TYPE_COSTUME) {
    cost_lock(id, 0);
  }
#endif
#ifdef HEAP_DEBUG_OUT
  //debug_out("Unlocking resource type %d id %d slot %d", type, id, slot);
  print_heap();
#endif
}

/**
  * @brief Marks a resource as active, preventing it from being freed
  *
  * Activating a resource prevents it from being freed by the resource manager. This is useful
  * for resources that are currently in use and should not be freed. It is important to deactivate
  * the resource once it is no longer needed to allow the resource manager to free it.
  * 
  * @param type Type of the resource to activate
  * @param id ID of the resource to activate
  * @param hint The position in the page list to start searching for the resource
  *
  * Code section: code_main
  */
void res_activate(uint8_t type, uint8_t id, uint8_t hint)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  find_and_set_flags(type, id, hint, RES_ACTIVE_MASK);
#ifdef HEAP_DEBUG_OUT
  //debug_out("Activating resource type %d id %d", type, id);
  //print_heap();
#endif
}

/**
  * @brief Deactivates a resource, allowing it to be freed
  * 
  * Deactivating a resource allows the resource manager to free it if necessary. This is useful
  * for resources that are no longer in use and can be freed to make room for other resources.
  * 
  * @param type Type of the resource to deactivate
  * @param id ID of the resource to deactivate
  * @param hint The position in the page list to start searching for the resource
  *
  * Code section: code_main
  */
void res_deactivate(uint8_t type, uint8_t id, uint8_t hint)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  uint16_t slot = find_and_clear_flags(type, id, hint, RES_ACTIVE_MASK);
#ifdef HEAP_DEBUG_OUT
  //debug_out("Deactivating resource type %d id %d slot %d", type, id, slot);
  //print_heap();
#endif
}

/**
  * @brief Activates a resource slot, preventing it from being freed
  * 
  * Activating a resource slot prevents it from being freed by the resource manager. This is useful
  * for resources that are currently in use and should not be freed. It is important to deactivate
  * the resource once it is no longer needed to allow the resource manager to free it.
  * 
  * It is the whole resource starting at the provided slot that is activated. Thus, all pages
  * of the resource are getting marked as active.
  * 
  * @param slot Starting page of the resource to activate
  *
  * Code section: code_main
  */
void res_activate_slot(uint8_t slot)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  set_flags(slot, RES_ACTIVE_MASK);
#ifdef HEAP_DEBUG_OUT
  //debug_out("Activating slot %d", slot);
  //print_heap();
#endif
}

/**
  * @brief Deactivates a resource slot, allowing it to be freed
  * 
  * Deactivating a resource slot allows the resource manager to free it if necessary. This is useful
  * for resources that are no longer in use and can be freed to make room for other resources.
  * 
  * It is the whole resource starting at the provided slot that is deactivated. Thus, all pages
  * of the resource are getting marked as inactive.
  * 
  * @param slot Starting page of the resource to deactivate
  *
  * Code section: code_main
  */
void res_deactivate_slot(uint8_t slot)
{
  
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  if ((page_res_type[slot] & RES_TYPE_MASK) != RES_TYPE_ROOM) {
    /* A script's code stays while another copy of the script runs it (Indy 3's
     * castle guards have a copy each; the next script loaded went over it). */
    uint8_t i = NUM_SCRIPT_SLOTS;
    do {
      --i;
      if (proc_res_slot[i] == slot && (vm_state.proc_state[i] & 7)) return;
    } while (i);
  }
  clear_flags(slot, RES_ACTIVE_MASK);
  if ((page_res_type[slot] & RES_TYPE_MASK) == RES_TYPE_ROOM) {
    //debug_out("free %d", page_res_index[slot]);
    free_resource(slot);
  }
#ifdef HEAP_DEBUG_OUT
  //debug_out("Deactivating slot %d", slot);
  //print_heap();
#endif
}

uint8_t res_get_locked_resources(uint16_t *locked_resources, uint8_t max_entries)
{
  uint8_t  slot            = 0;
  uint16_t last_type_index = 0xffff;
  uint8_t  num_entries     = 0;
  
  do {
    if (page_res_type[slot] & RES_LOCKED_MASK) {
      uint16_t type_index = make16(page_res_index[slot], page_res_type[slot] & RES_TYPE_MASK);
      if (type_index != last_type_index) {
        if (num_entries == max_entries) {
          fatal_error(ERR_TOO_MANY_LOCKED_RESOURCES);
        }
        *locked_resources++ = type_index;
        last_type_index     = type_index;
        ++num_entries;
      }
    }
  }
  while (++slot != 0);
#ifdef COSTUME_AREA
  num_entries += cost_locked(locked_resources, max_entries - num_entries);
#endif

  return num_entries;
}

uint8_t res_get_flags(uint8_t slot)
{
  return page_res_type[slot];
}

uint8_t res_reserve_heap(uint8_t size_blocks)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  uint8_t free_heap_index = get_free_heap_index();
  uint8_t slot = U8(allocate(RES_TYPE_HEAP, free_heap_index, size_blocks, 0, 0));
  set_flags(slot, RES_ACTIVE_MASK);
  return slot;
}

void res_free_heap(uint8_t slot)
{
  SAVE_CS_AUTO_RESTORE
  MAP_CS_MAIN_PRIV
  free_resource(slot);
}

/** @} */ // res_public

//-----------------------------------------------------------------------------------------------

/**
  * @defgroup res_private Resource Private Functions
  * @{
  */


/**
  * @brief Sets flags for a resource
  *
  * This function sets the specified flags for a resource.
  *
  * @param slot Index of the first page of the resource
  * @param flags Flags to set
  *
  * Code section: code_main_private
  */
void set_flags(uint8_t slot, uint8_t flags)
{
  uint8_t current_type_and_flags = page_res_type[slot];
  reset_flags(slot, current_type_and_flags | flags);
}

/**
  * @brief Clears flags for a resource
  *
  * This function clears the specified flags for a resource.
  *
  * @param slot Index of the first page of the resource
  * @param flags Flags to clear
  *
  * Code section: code_main_private
  */
void clear_flags(uint8_t slot, uint8_t flags)
{
  uint8_t current_type_and_flags = page_res_type[slot];
  reset_flags(slot, current_type_and_flags & ~flags);
}

/**
  * @brief Resets flags for a resource
  *
  * This function resets all flags of a resource to the specified flags.
  *
  * @param slot Index of the first page of the resource
  * @param flags New flags to set
  *
  * Code section: code_main_private
  */
void reset_flags(uint8_t slot, uint8_t flags)
{
  uint8_t current_type_and_flags = page_res_type[slot];
  uint8_t current_id = page_res_index[slot];
  uint8_t new_type_and_flags = (current_type_and_flags & RES_TYPE_MASK) | flags;

  while (page_res_type[slot] == current_type_and_flags &&
         page_res_index[slot] == current_id) {
    page_res_type[slot] = new_type_and_flags;
    ++slot;
  }
}

/**
  * @brief Finds a resource in memory
  *
  * This function finds a resource in memory. If hint is non-zero, the function
  * will start searching at the hint position. Be careful to make sure that the
  * hint is not pointing to the middle of a resource, as the function will not
  * check for that and might return a non-starting page of the resource.
  *
  * @param type Type of the resource
  * @param id ID of the resource
  * @param hint The position in the page list to start searching for the resource
  * @return Index of the first page of the resource, or 0xffff if not found
  *
  * Code section: code_main_private
  */
uint16_t find_resource(uint8_t type, uint8_t id, uint8_t hint)
{
  uint8_t i = hint;
  type &= RES_TYPE_MASK;
  do {
    if(page_res_index[i] == id && (page_res_type[i] & RES_TYPE_MASK) == type) {
      return i;
    }
  }
  while(++i != hint);
  return 0xffff;
}

/**
  * @brief Finds a resource and sets flags
  *
  * This function finds a resource in memory and sets the specified flags. If hint is non-zero,
  * the function will start searching at the hint position. Be careful to make sure that the
  * hint is not pointing to the middle of a resource, as the function will not check for that
  * and might return a non-starting page of the resource.
  *
  * @param type Type of the resource
  * @param id ID of the resource
  * @param hint The position in the page list to start searching for the resource
  * @param flags Flags to set
  * @return Index of the first page of the resource, or 0xffff if not found
  *
  * Code section: code_main_private
  */
uint16_t find_and_set_flags(uint8_t type, uint8_t id, uint8_t hint, uint8_t flags)
{
  uint16_t result = find_resource(type, id, hint);
  if (result == 0xffff) {
    return result;
  }
  uint8_t slot = (uint8_t) result;
  set_flags(slot, flags);
  return slot;
}

/**
  * @brief Finds a resource and clears flags
  *
  * This function finds a resource in memory and clears the specified flags. If hint is non-zero,
  * the function will start searching at the hint position. Be careful to make sure that the
  * hint is not pointing to the middle of a resource, as the function will not check for that
  * and might return a non-starting page of the resource.
  *
  * @param type Type of the resource
  * @param id ID of the resource
  * @param hint The position in the page list to start searching for the resource
  * @param flags Flags to clear
  * @return Index of the first page of the resource, or 0xffff if not found
  *
  * Code section: code_main_private
  */
uint16_t find_and_clear_flags(uint8_t type, uint8_t id, uint8_t hint, uint8_t flags)
{
  uint16_t result = find_resource(type, id, hint);
  if (result == 0xffff) {
    return result;
  }
  uint8_t slot = (uint8_t) result;
  clear_flags(slot, flags);
  return slot;
}

/**
  * @brief Allocates memory for the specified resource using an optimized strategy
  *
  * This function allocates memory for the specified resource trying to avoid fragmentation.
  * Small resources (less than 6 pages) are allocated in the first 32 pages while larger resources
  * are allocated past the first 32 pages. If no memory can be allocated in the respective range, the
  * function will try to allocate in the complete memory.
  *
  * If no memory can be allocated, the function will call fatal_error().
  *
  * @param type Type and flags of the resource
  * @param id ID of the resource
  * @param num_pages Contiguous pages to allocate
  * @return Index of the first page of the allocated memory or 0xffff if no memory could be allocated
  *
  * Code section: code_main_private
  */
#ifdef COSTUME_AREA
#ifdef GAME_INDY3
#include "platform/coco3/heap_run.inc"
#else
uint8_t end_run(uint8_t num_pages, uint8_t top);   /* costume_heap.c */
#endif
#endif

static uint8_t allocate_optimized(uint8_t type, uint8_t id, uint8_t num_pages)
{
  uint16_t allocated_page;
  uint8_t  start_page, end_page;

  if (num_pages < SMALL_RES_THRESHOLD) {
    // try to allocate small resources in the first 32 pages
    // to avoid fragmentation
    start_page = 0;
    end_page = 32;
  }
  else {
    // larger resources should first try to be allocated past the first
    // 32 pages to avoid fragmentation
    start_page = 32;
    end_page = 0; // =256
#ifdef COSTUME_AREA
    /* The room at the bottom and long scripts at the top, whatever unused is
     * there, so what is between them stays in one piece for costumes: the
     * scene with Loom's elders needs 273 pages of the 320 there are, one of
     * its costumes 56 together. */
    {
#if defined(GAME_MONKEY) && !defined(GAME_PASS)
      /* (the largest rooms at the top too, the scripts next to them: the rest
       * is in one piece, for a costume in the cannibals' farewell) */
      uint8_t at = end_run(num_pages, (type & RES_TYPE_MASK) != RES_TYPE_ROOM || num_pages >= 185);
#else
      uint8_t at = end_run(num_pages, (type & RES_TYPE_MASK) != RES_TYPE_ROOM);
#endif
      if (at) {
        start_page = at;
        end_page = (uint8_t)(at + num_pages);
      }
    }
#endif
#ifdef GAME_INDY3
    if ((type & RES_TYPE_MASK) == RES_TYPE_ROOM) {
      start_page = 0;    /* as low as it fits: the most left after it */
      if (num_pages >= 128) {
        /* a big room (Indy 3's opening): drop what nothing is using, or it
         * lands in the middle and later costumes don't fit */
        uint8_t i = 0;
        do {
          if (!(page_res_type[i] & (RES_ACTIVE_MASK | RES_LOCKED_MASK))) {
            page_res_type[i] = RES_TYPE_NONE;
          }
        } while (++i);
      }
    }
#endif
  }
  allocated_page = allocate(type, id, num_pages, start_page, end_page);
  if (allocated_page == 0xffff) {
    // if allocation failed, try again with complete memory
    allocated_page = allocate(type, id, num_pages, 0, 0);
    if (allocated_page == 0xffff) {
      fatal_error(ERR_OUT_OF_RESOURCE_MEMORY);
    }
  }

  return (uint8_t)allocated_page;
}

#ifdef COSTUME_AREA
/* A costume goes in its own area, where one that nothing uses makes way
 * before the heap is touched: small ones all over the heap would leave no gap
 * for a long one. Then in the heap; locked costumes in the area make way last
 * of all. So the heap only holds costumes the area can't, and the room no
 * longer has to share with all of them. */
static res_page_t allocate_costume(uint8_t id, uint8_t num_pages)
{
  uint8_t may;
  uint16_t slot;
  for (may = COST_FREE; may <= COST_LOCKED; ++may) {
    res_page_t at = cost_alloc(id, num_pages, may);
    if (at != COST_NONE) {
      return at;
    }
    if (may == COST_UNLOCKED) {
      slot = allocate(RES_TYPE_COSTUME, id, num_pages, 32, 0);
      if (slot == 0xffff) {
        slot = allocate(RES_TYPE_COSTUME, id, num_pages, 0, 0);
      }
      if (slot != 0xffff) {
        return slot;
      }
    }
  }
  return COST_NONE;
}

/* A place for costume `id`, whatever it takes that isn't in use. */
static res_page_t make_room(uint8_t id, uint8_t num_pages)
{
  res_page_t at = allocate_costume(id, num_pages);
#ifdef GAME_LOOM
  if (at == COST_NONE) {                  /* (a sound in the way gives up) */
    sound_stop_music();
    at = allocate_costume(id, num_pages);
  }
#endif
  if (at == COST_NONE) {
    fatal_error(ERR_OUT_OF_RESOURCE_MEMORY);
  }
  return at;
}

/* There is no gap for costume `id`, though there may be room: take the
 * costumes on show out of use, load this one, and give those that had to make
 * way new places, the longest first, off the disk again. (Loom's elders: one
 * of 69 pages among six others.) One that stays where it was may leave no gap
 * for another (healing Rusty: 64 pages between 43 and 48 free ones, for one
 * of 62): then all are loaded again from an empty area. An actor's res_slot
 * is all that points to its costume. */
#ifdef GAME_LOOM
#define PLACE(c, n) (again ? make_room(c, n) : allocate_costume(c, n))
#else                                   /* (no room for the second try's code) */
#define PLACE(c, n) make_room(c, n)
#define left length
#endif
#ifndef GAME_LOOM
#ifndef COSTUME_AREA_OWN
uint8_t cost_tight;
#endif
#endif
static res_page_t repack_costumes(uint8_t id, uint8_t num_pages)
{
  uint8_t length[MAX_LOCAL_ACTORS], i, best, c;
#ifdef GAME_LOOM
  uint8_t left[MAX_LOCAL_ACTORS], again;
#endif
  res_page_t at, page;
#ifndef GAME_LOOM
#ifndef COSTUME_AREA_OWN
  cost_tight = 1;
#endif
#endif
  for (i = 0; i < MAX_LOCAL_ACTORS; ++i) {
    length[i] = 0;
    if (local_actors.global_id[i] != 0xff) {
      c = actors.costume[local_actors.global_id[i]];
      if (c && c != id) {
        length[i] = (uint8_t)((diskio_start_resource_loading(RES_TYPE_COSTUME, c) + 255) >> 8);
        res_deactivate_costume(local_actors.res_slot[i]);
      }
    }
  }
#ifdef GAME_LOOM
  for (again = 0; ; again = 1)
#endif
  {
#ifdef GAME_LOOM
    if (again) {
      for (i = 0; i < MAX_LOCAL_ACTORS; ++i) {        /* (any the heap got) */
        if (length[i]) {
          page = find_costume(actors.costume[local_actors.global_id[i]]);
          if (page != COST_NONE) res_deactivate_costume(page);
        }
      }
      cost_init();
    }
#endif
    diskio_start_resource_loading(RES_TYPE_COSTUME, id);
    at = PLACE(id, num_pages);
#ifdef GAME_LOOM
    if (at == COST_NONE) continue;
#endif
    diskio_continue_resource_loading_page(at);
    res_activate_costume(at);
#ifdef GAME_LOOM
    memcpy(left, length, sizeof left);
#endif
    for (;;) {
      best = 0xff;
      for (i = 0; i < MAX_LOCAL_ACTORS; ++i) {
        if (left[i] && (best == 0xff || left[i] > left[best])) best = i;
      }
      if (best == 0xff) {
#ifndef GAME_LOOM
#ifndef COSTUME_AREA_OWN
        cost_tight = 0;
#endif
#endif
        return at;
      }
      c = actors.costume[local_actors.global_id[best]];
      page = find_costume(c);
      if (page == COST_NONE) {
        diskio_start_resource_loading(RES_TYPE_COSTUME, c);
        page = PLACE(c, left[best]);
#ifdef GAME_LOOM
        if (page == COST_NONE) break;
#endif
        diskio_continue_resource_loading_page(page);
      }
      left[best] = 0;
      res_activate_costume(page);
      local_actors.res_slot[best] = page;
    }
  }
}

#ifndef GAME_LOOM
#undef left
#endif

/* where a costume is, in its area or the heap */
static res_page_t find_costume(uint8_t id)
{
  res_page_t at = cost_find(id);
  if (at == COST_NONE) {
    at = find_resource(RES_TYPE_COSTUME, id, 0);
  }
  return at;
}
#endif

/**
  * @brief Allocates memory for the specified resource
  * 
  * This function allocates memory for the specified resource.
  * If a free block of memory is available, the function will allocate
  * there. If not, it will try to free locked memory to make room.
  * If no unlocked memory can be freed, it will free locked memory.
  * Active resources will not be freed.
  *
  * The range of blocks to search for free memory can be limited by providing
  * a start and end page. If start_page is 0 and end_page is 0, the function
  * will search the complete memory.
  *
  * If no memory can be freed, the function will call fatal_error().
  *
  * @param type Type and flags of the resource
  * @param id ID of the resource
  * @param num_pages Contiguous pages to allocate
  * @param start_page First page of the range to search for free memory
  * @param end_page Last page of the range to search for free memory (0 = end of memory)
  * @return Index of the first page of the allocated memory or 0xffff if no memory could be allocated
  *
  * Code section: code_main_private
  */
static uint16_t allocate(uint8_t type, uint8_t id, uint8_t num_pages, uint8_t start_page, uint8_t end_page)
{
  uint16_t result;

  result = find_free_block_range(num_pages, HEAP_STRATEGY_FREE_ONLY, start_page, end_page);
  if (result != 0xffff) {
    uint8_t slot = (uint8_t)result;
    for (uint8_t i = 0; i < num_pages; ++i) {
      page_res_type[slot + i] = type;
      page_res_index[slot + i] = id;
    }
    return slot;
  }

  // At this point, there is no contiguos free block available to allocate
  // Check whether there is enough free memory if freeing locked memory 
  for (uint8_t strategy = HEAP_STRATEGY_ALLOW_UNLOCKED; strategy <= HEAP_STRATEGY_ALLOW_LOCKED; ++strategy) {
    //debug_out("Trying heap allocation strategy %d", strategy);
    result = find_free_block_range(num_pages, strategy, start_page, end_page);
    if (result != 0xffff) {
      uint8_t slot = (uint8_t)result;
      for (uint8_t i = 0; i < num_pages; ++i) {
        if (page_res_type[slot + i] & RES_LOCKED_MASK) {
          debug_out("warning: freeing locked memory type %d id %d at slot %d", page_res_type[slot + i] & RES_TYPE_MASK, page_res_index[slot + i], slot + i);
        }
        // free the locked resource currently occupying the slot
        free_resource(slot + i);
        page_res_type[slot + i] = type;
        page_res_index[slot + i] = id;
      }
      return slot;
    }
  }

  return 0xffff;
}

/**
  * @brief Finds a free block range in memory
  *
  * This function finds a free block range in memory with a best-fit strategy. The function
  * will search for a block of memory that is at least num_pages long. The strategy parameter
  * determines how the function will search for free memory. If the strategy is HEAP_STRATEGY_FREE_ONLY,
  * the function will only consider free memory pages. If the strategy is HEAP_STRATEGY_ALLOW_UNLOCKED,
  * the function will consider free and unlocked memory pages. If the strategy is HEAP_STRATEGY_ALLOW_LOCKED,
  * the function will consider free, unlocked and locked memory pages. Pages marked as active will not be
  * considered in any case.
  *
  * The function will search for free memory in the range from start_page to end_page. If start_page is 0
  * and end_page is 0, the function will search the complete memory.
  *
  * @param num_pages Number of pages to find
  * @param strategy Strategy to use when searching for free memory
  * @param start_page First page of the range to search for free memory
  * @param end_page Last page of the range to search for free memory (0 = end of memory)
  * @return Index of the first page of the free block range, or 0xffff if not found
  *
  * Code section: code_main_private
  */
uint16_t find_free_block_range(uint8_t num_pages, uint8_t strategy, uint8_t start_page, uint8_t end_page)
{
  uint8_t current_start = 0;
  uint8_t best_fit_start = 0;
  uint16_t best_fit_size = 0x7fff;
  uint8_t cur_size = 0;
  uint8_t block_idx = start_page;
  uint8_t end_page_m1 = end_page - 1;

  //debug_out("Searching for %d pages of free memory start_page %d end_page %d", num_pages, start_page, end_page);
  
  do {
    uint8_t cur_type = page_res_type[block_idx];
    if(   (strategy == HEAP_STRATEGY_FREE_ONLY      && cur_type == RES_TYPE_NONE)
       || (strategy == HEAP_STRATEGY_ALLOW_UNLOCKED && (cur_type == RES_TYPE_NONE || (cur_type & (RES_LOCKED_MASK | RES_ACTIVE_MASK)) == 0))
       || (strategy == HEAP_STRATEGY_ALLOW_LOCKED   && (cur_type == RES_TYPE_NONE || (cur_type & RES_ACTIVE_MASK) == 0)))
    {
      if (cur_size == 0) {
        current_start = block_idx;
      }
      ++cur_size;
    }
    else {
      if (cur_size >= num_pages && cur_size < best_fit_size) {
        best_fit_start = current_start;
        best_fit_size = cur_size;
      }
      cur_size = 0;
    }

    if (cur_size == 255) {
      return current_start;
    }

    if (block_idx == end_page_m1 && cur_size >= num_pages && cur_size < best_fit_size) {
      best_fit_start = current_start;
      best_fit_size = cur_size;
    }

    //debug_out("  block %d, type %x, index %d, free %d", block_idx, page_res_type[block_idx], page_res_index[block_idx], cur_size);
  }
  while (++block_idx != end_page); // block_idx will wrap around to 0

  //debug_out("  result: %u, size %u", (uint16_t)best_fit_start, best_fit_size);

  if (best_fit_size == 0x7fff) {
    return 0xffff;
  }

  return best_fit_start;
}

/**
  * @brief Frees a resource in memory
  *
  * This function frees the resource in memory that covers the specified slot. The function
  * will free all pages of the resource, searching back for the start of the resource.
  *
  * If the page is marked as free already (RES_TYPE_NONE), the function will do nothing.
  *
  * @param slot Index of a page of the resource
  *
  * Code section: code_main_private
  */
static void free_resource(uint8_t slot)
{
  uint8_t type = page_res_type[slot] & RES_TYPE_MASK;
  if (type == RES_TYPE_NONE) {
    return;
  }

  uint8_t id = page_res_index[slot];

  // find first block of resource
  while (slot != 0) {
    --slot;
    if ((page_res_type[slot] & RES_TYPE_MASK) != type || page_res_index[slot] != id) {
      ++slot;
      break;
    }
  }

  //debug_out("Freeing resource type %d id %d at slot %d", type, id, slot);
  // free all blocks of resource
  while (1) {
    if ((page_res_type[slot] & RES_TYPE_MASK) == type && page_res_index[slot] == id) {
      page_res_type[slot] = RES_TYPE_NONE;
      page_res_index[slot] = 0;
      ++slot;
    }
    else {
      break;
    }
  }
#ifdef HEAP_DEBUG_OUT
  print_heap();
#endif
}

/**
  * @brief Returns the lowest free/unused heap index
  *
  * @return The free heap index not yet in use
  *
  * Code section: code_main_private
  */
static uint8_t get_free_heap_index(void)
{
  uint8_t free_heap_index = 0;
  for (int16_t slot = 0; slot < 256; ++slot) {
    if ((page_res_type[slot] & RES_TYPE_MASK) == RES_TYPE_HEAP) {
      if (page_res_index[slot] == free_heap_index) {
        ++free_heap_index;
        slot = -1;
      }
    }
  }
  return free_heap_index;
}

#ifdef HEAP_DEBUG_OUT
/**
  * @brief Prints out a summary of the current heap state
  *
  * This function prints out a summary of the current heap state. It will print out
  * the type, ID, number of pages, active flag and locked flag for each block range.
  *
  * This is a debug function and regular output of it can be activated by uncommenting
  * the HEAP_DEBUG_OUT define at the top of this file.
  *
  * Code section: code_main_private 
  */
static void print_heap(void)
{
  uint8_t num_pages = 0;
  uint8_t prev_type = RES_TYPE_NONE;
  uint8_t prev_id = 0xff;
  uint8_t idx = 0;
  debug_out("Heap:");
  do {
    if (page_res_type[idx] != prev_type || page_res_index[idx] != prev_id) {
      if (num_pages) {
        uint8_t type = prev_type & RES_TYPE_MASK;
        uint8_t active = prev_type & RES_ACTIVE_MASK;
        uint8_t locked = prev_type & RES_LOCKED_MASK;
        if (type == RES_TYPE_NONE) {
          debug_out(" [%u] Free: %d", idx - num_pages, num_pages);
        }
        else {
          debug_out(" [%u] Type: %d, ID: %d, Pages: %d, Active: %d, Locked: %d", idx - num_pages, type, prev_id, num_pages, active != 0, locked != 0);
        }
      }
      prev_type = page_res_type[idx];
      prev_id = page_res_index[idx];
      num_pages = 1;
    }
    else {
      ++num_pages;
    }
  }
  while (++idx != 0);
  debug_out(" [%u] Free: %d", 256 - num_pages, num_pages);
  debug_out("-------");
}
#endif

/** @} */ // res_private

//-----------------------------------------------------------------------------------------------

