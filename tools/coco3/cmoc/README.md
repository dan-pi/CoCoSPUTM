# CMOC 0.1.103 patch

Unpatched CMOC 0.1.103 miscompiles some byte-indexed array accesses at -O2
(the default). The peephole rule `removeUselessLdaOrLdb` deletes the load of
the index, so the access uses whatever B held. In this engine that was about
90 places per game, including the script loop (MM and Indy 3 never ran a
single opcode). `dropped-index-load.patch` is ported to the 0.1.103 source.

Reproduce (the `LDB` before `LDB D,X` is missing in `g` and `h`):

```c
struct { unsigned char a[20]; unsigned int w[20]; } s;
struct f { unsigned int prev; unsigned char slot; unsigned char valid; };
void use(unsigned char x);
unsigned char g(unsigned char i) {
  struct f frame; frame.slot = i; frame.valid = 1;
  if (frame.valid && (s.a[frame.slot] & 127) == 1) return 1;
  use(i);
  if (s.a[frame.slot] & 8) return 2;
  return 0;
}
void h(unsigned char i) { use(i); if (s.a[i] == 1) use(2); }
```

Two more rules (found on 28 December 2026 by playing Monkey Island through:
PLAYTESTING.md) move a load past the point where its index is still in B:
`removePushBFromLdbPushLdbCmp` in `d != dir[i]`, and `negbToSubb` in `x - box[i]`.
The patch stops both; `check_lostb.py` looks for what they leave (`CMPB D,X`,
`SUBB D,X`).

Build the patched compiler (needs g++, bison, flex and LWTOOLS):

    tar xzf cmoc-0.1.103.tar.gz && cd cmoc-0.1.103
    patch -p1 < .../tools/coco3/cmoc/dropped-index-load.patch
    ./configure && make && sudo make install

The patch is GPL-3.0-or-later, like CMOC. `check_lostb.py`, run by the build,
fails a build made with an unpatched compiler.

A second rule, `removeUselessOps`, drops the index load in
`array[byte_index++] = function();` and is not patched. Write it as two
statements (`array[i] = v; ++i;`); `check_lostb.py` fails the build otherwise.
