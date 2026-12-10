#include <assert.h>
#include "../drag.h"

int main(void)
{
    struct ansi_size normal = ansi_size_for(2000, 1160, 0, 432, 1.0);
    assert(normal.unit_w == 72 && normal.unit_h == 72 && normal.gutter == 92);
    struct ansi_size small = ansi_size_for(2000, 1160, 0, 1, 1.0);
    assert(small.unit_w == 60 && small.unit_h == 60);
    struct ansi_size large = ansi_size_for(2000, 1160, 0, 2147483647, 1.0);
    assert(large.unit_w == 119 && large.unit_h == 119);
    struct ansi_size wide = ansi_size_for(2000, 1160, 0, 432, 1.5);
    assert(wide.unit_w == 108 && wide.unit_h == 72);
    struct ansi_size limited = ansi_size_for(1181, 648, 0, 432, 1.0);
    assert(limited.unit_w == 68 && limited.unit_h == 68);
    struct ansi_size explicit_width = ansi_size_for(2000, 1160, 1052, 2147483647, 1.0);
    assert(explicit_width.unit_w == 60 && explicit_width.unit_h == 60);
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
