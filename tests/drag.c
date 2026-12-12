#include <assert.h>
#include "../drag.h"

int main(void)
{
    struct ansi_size normal = ansi_size_for(2000, 1160, 0, 432, 1.0, DEFAULT_MIN_KEY_SIZE, 0);
    assert(normal.unit_w == 72 && normal.unit_h == 72);
    struct ansi_size small = ansi_size_for(2000, 1160, 0, 1, 1.0, DEFAULT_MIN_KEY_SIZE, 0);
    assert(small.unit_w == 32 && small.unit_h == 32);
    struct ansi_size large = ansi_size_for(2000, 1160, 0, 2147483647, 1.0, DEFAULT_MIN_KEY_SIZE, 0);
    assert(large.unit_w == 125 && large.unit_h == 125);
    struct ansi_size wide = ansi_size_for(2000, 1160, 0, 432, 1.5, DEFAULT_MIN_KEY_SIZE, 0);
    assert(wide.unit_w == 108 && wide.unit_h == 72);
    struct ansi_size limited = ansi_size_for(1181, 648, 0, 432, 1.0, DEFAULT_MIN_KEY_SIZE, 0);
    assert(limited.unit_w == 72 && limited.unit_h == 72);
    struct ansi_size explicit_width = ansi_size_for(2000, 1160, 960, 2147483647, 1.0, DEFAULT_MIN_KEY_SIZE, 0);
    assert(explicit_width.unit_w == 60 && explicit_width.unit_h == 60);
    struct ansi_size narrow = ansi_size_for(2000, 1160, 0, 1, 0.5, 28, 36);
    assert(narrow.unit_w == 28 && narrow.unit_h == 55);
    struct ansi_size scaled = ansi_size_for(2000, 1160, 0, 1, 1.25, 28, 36);
    assert(scaled.unit_w == 45 && scaled.unit_h == 36);
    struct ansi_size tiny_output = ansi_size_for(320, 180, 0, 1, 1.0, 32, 36);
    assert(tiny_output.unit_w == 20 && tiny_output.unit_h == 20);
    /* Elish landscape: 1137 x 711 logical pixels, keyboard 960 x 276. */
    assert(clamp_margin(88 + 40, 1137, 960) == 128);
    assert(clamp_margin(28 - (-100), 711, 276) == 128);
    assert(clamp_margin(88 - 100, 1137, 960) == 0);
    assert(clamp_margin(88 + 200, 1137, 960) == 177);
    assert(clamp_margin(28 + 900, 711, 276) == 435);
    assert(clamp_margin(177, 711, 711) == 0);
    assert(clamp_margin(177, 320, 960) == 0);
    assert(clamp_margin(INT64_MAX, UINT32_MAX, 0) == INT32_MAX);
    return 0;
}
