#ifndef WVKBD_DRAG_H
#define WVKBD_DRAG_H

#include <math.h>
#include <stdint.h>

#define DRAG_HANDLE_HEIGHT 48
#define MIN_DRAG_HANDLE_HEIGHT 44
#define DEFAULT_BG_ALPHA 217
#define DEFAULT_CORNER_RADIUS 20
#define ANSI_UNITS 16
#define ANSI_ROWS 6
#define DEFAULT_MIN_KEY_SIZE 32
#define SMALLEST_MIN_KEY_SIZE 28
#define LARGEST_MIN_KEY_SIZE 256

struct ansi_size {
    uint32_t unit_w, unit_h;
};

/* Height and width requests bound a single scale, preserving the aspect. */
static inline struct ansi_size
ansi_size_for(uint32_t width, uint32_t height, uint32_t wanted_width,
              uint32_t wanted_height, double aspect, uint32_t min_key,
              uint32_t min_unit_height)
{
    uint32_t width_limit = wanted_width && wanted_width < width ? wanted_width : width;
    uint32_t max_w = width / ANSI_UNITS;
    uint32_t target_w = width_limit / ANSI_UNITS;
    uint32_t max_h = height / ANSI_ROWS;
    uint32_t limit = (uint32_t)(ceil((max_w + 0.5) / aspect) - 1);
    if (max_h > limit) max_h = limit;
    uint32_t minimum = aspect < 1 ? (uint32_t)ceil((min_key - 0.5) / aspect) : min_key;
    if (minimum < min_unit_height) minimum = min_unit_height;
    uint32_t unit = wanted_height / ANSI_ROWS;
    if (wanted_width) {
        uint32_t by_width = (uint32_t)(ceil((target_w + 0.5) / aspect) - 1);
        if (unit > by_width) unit = by_width;
    }
    if (unit < minimum) unit = minimum;
    if (unit > max_h) unit = max_h;
    uint32_t unit_w = (uint32_t)(unit * aspect + 0.5);
    return (struct ansi_size){unit_w, unit};
}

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
