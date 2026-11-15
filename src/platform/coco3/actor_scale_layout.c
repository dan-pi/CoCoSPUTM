/* ScummVM-style scale geometry; v3 bank 6, no MMU borrowing. */
#include "actor_scale.h"

void actor_scale_layout(int16_t x, int16_t y, uint16_t width, uint16_t height,
    uint8_t mirror, uint8_t sx, uint8_t sy, actor_scale_layout_t *out)
{
  uint16_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
  int16_t dx, dy;
  int8_t step = mirror ? -1 : 1;
  out->phase_x = (uint8_t)(mirror ? 128 + ax : 128 - ax);
  out->phase_y = (uint8_t)(128 - ay);
  dx = (int16_t)actor_scale_count(out->phase_x, step, ax, sx);
  dy = (int16_t)actor_scale_count(out->phase_y, 1, ay, sy);
  out->width = actor_scale_count(out->phase_x, step, width, sx);
  out->height = actor_scale_count(out->phase_y, 1, height, sy);
  out->x = mirror ? (x < 0 ? dx : -dx) - (int16_t)out->width : (x < 0 ? -dx : dx);
  out->y = y < 0 ? -dy : dy;
}
