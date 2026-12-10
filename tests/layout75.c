#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdio.h>

#include "keyboard.h"
#include "config.deskintl.h"
#include "drag.h"

int main(void)
{
    const unsigned width = 1597; /* floor(2048 * .78) */
    const unsigned counts[] = {16, 17, 14, 13, 13, 13};
    struct kbd kb = {.layout = &layouts[Compact75]};
    unsigned row = 0, count = 0, end = 0;
    assert(layers[0] == Compact75 && landscape_layers[0] == Compact75);
    kbd_init_layout(kb.layout, width, KBD_PIXEL_HEIGHT, DRAG_HANDLE_HEIGHT);
    assert(kbd_get_key(&kb, width / 2, 0) == NULL);
    for (const struct key *k = keys_75; ; ++k) {
        if (k->type == EndRow || k->type == Last) {
            assert(row < sizeof(counts) / sizeof(*counts));
            assert(count == counts[row] && end == width);
            ++row;
            count = end = 0;
            if (k->type == Last)
                break;
            continue;
        }
        assert(k->x == end && k->y == DRAG_HANDLE_HEIGHT + row * 66 && k->h == 66);
        end = k->x + k->w;
        if (k->type != Pad) {
            assert(k->w >= 87);
            assert(kbd_get_key(&kb, k->x + k->w / 2, k->y + k->h / 2) == k);
            ++count;
        }
    }
    assert(row == 6);
    puts("75% layout: six non-overlapping rows, all 86 key centers hit, minimum 87 x 66");
    return 0;
}
