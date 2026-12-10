#ifndef WVKBD_DRAG_H
#define WVKBD_DRAG_H

#include <stdint.h>

#define DRAG_HANDLE_HEIGHT 28
#define DEFAULT_BG_ALPHA 217
#define DEFAULT_CORNER_RADIUS 20

/* Margins are logical pixels within the layer-shell usable area. */
static inline int32_t
clamp_margin(int64_t margin, uint32_t area, uint32_t size)
{
    int64_t limit = area > size ? area - size : 0;
    if (limit > INT32_MAX)
        limit = INT32_MAX;
    return margin < 0 ? 0 : margin > limit ? limit : margin;
}

#endif
