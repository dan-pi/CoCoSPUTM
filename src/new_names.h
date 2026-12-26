/* Names that scripts have given objects (ScummVM's _newNames). The table is
 * in vm.c's bank (new_names.c): only vm.c may touch it. */
#ifdef SCUMM_V3           /* Loom and Indy 3 rename at most 11 objects, 13 long, */
#define NEW_NAMES     12  /* and their VM bank is nearly full                   */
#ifdef GAME_LOOM
#undef  NEW_NAMES
#define NEW_NAMES      8  /* (Loom renames 4) */
#endif
#define NEW_NAME_LEN  14
#else
#define NEW_NAMES     32
#define NEW_NAME_LEN  20
#endif
typedef struct { uint16_t id; char name[NEW_NAME_LEN]; } new_name_t;
extern new_name_t new_names[NEW_NAMES];
