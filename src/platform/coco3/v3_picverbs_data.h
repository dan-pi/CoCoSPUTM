/* The picture verbs' memory (v3_picverbs.c keeps it, v3_picdraw.c shows it;
 * two files because neither code bank has room for both). */
#ifndef SPUTM_V3_PICVERBS_DATA_H
#define SPUTM_V3_PICVERBS_DATA_H
#include "memmap.h"
#include "v3_fullheight_map.h"
#if V3_FH_MASK_OFFSET + 200 > 0x1400
#error the picture verbs overlap the renderer workspace
#endif

/* The unused ends of the two screens' last blocks (200 rows of 256 bytes
 * leave 6K of each; the Loom build keeps the resource cache out of them).
 * Screen A's holds the table, a decoding buffer and images; screen B's
 * more images. The table's block is mapped at $c000, an image's at $a000,
 * the screen's at $8000. */
#ifdef GAME_PASS
/* screen A's tail, and the workspace's end (screen B's is v3_objcache.c's) */
#define BLK_PV_A   (BLK_SCREEN_A + SCREEN_BLOCKS - 1)
#define BLK_PV_B   V3_FH_WORKSPACE
#define PV_B_FIRST 0x1400u
#elif SCREEN_YOFF
#define BLK_PV_A   (BLK_SOUND_AREA + 4)     /* (the screens use all their rows) */
/* ($34 is the sound effect or PCjr overlay.) B is the end of the renderer's
 * workspace block ($37), past its scratch, image and mask buffers. */
#define BLK_PV_B   V3_FH_WORKSPACE
#define PV_B_FIRST 0x1400u
#else
#define BLK_PV_A   (BLK_SCREEN_A + SCREEN_BLOCKS - 1)
#define BLK_PV_B   (BLK_SCREEN_B + SCREEN_BLOCKS - 1)
#define PV_B_FIRST 0x0800u
#endif
#define PV_IDS     64
#define PV_FIRST   0x0800u                  /* in each block */
#define PV_END     0x2000u
#define PV_SCRATCH 160                      /* one strip, 40 rows */
#define PV_BIG     768                      /* the largest object's picture is 760 */
#define PV_PRESENT 1
#define PV_DRAWN   2
#define PV_REDO    4                        /* drawn, but it has changed */
#define PV_IN_B    0x8000u

struct picverb {
  uint8_t  flags, state, x, y, w, h, saveid, sstate;
  uint16_t data, cap;                       /* offset in its block | PV_IN_B */
};
struct pv_store {
  uint16_t used[2];                         /* each block's next free offset */
  struct picverb v[PV_IDS];
  uint8_t scratch[PV_SCRATCH];
};
#define PV      ((struct pv_store *)(0xC000u + PV_FIRST))
#define PV_DATA ((uint16_t)(PV_FIRST + sizeof(struct pv_store)))
#define BYTE(p) (*(uint8_t *)(p))

#endif
