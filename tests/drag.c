#include <assert.h>
#include "../drag.h"

int main(void)
{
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
