#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdio.h>

#include "keyboard.h"
#include "config.deskintl.h"
#include "drag.h"

static uint32_t pixel(cairo_surface_t *image, unsigned x, unsigned y)
{
    cairo_surface_flush(image);
    const unsigned char *row = cairo_image_surface_get_data(image) +
        y * cairo_image_surface_get_stride(image);
    return ((const uint32_t *)row)[x];
}

static void check_render(struct kbd *kb, unsigned scale)
{
    unsigned w = kb->w * scale, h = kb->h * scale;
    cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    struct drwbuf buffer = {.cairo = cairo_create(image)};
    struct drwsurf surface = {.back_buffer = &buffer, .released = true,
        .damage = cairo_region_create(), .backport_damage = cairo_region_create()};
    cairo_scale(buffer.cairo, scale, scale);
    cairo_set_antialias(buffer.cairo, CAIRO_ANTIALIAS_NONE);
    buffer.layout = pango_cairo_create_layout(buffer.cairo);
    drw_clip_panel(buffer.cairo, kb->w, kb->h, kb->corner_radius);
    kb->surf = &surface;
    kbd_draw_layout(kb);
    kbd_draw_layout(kb);

    assert(pixel(image, 0, 0) == 0 && pixel(image, w - 1, 0) == 0);
    assert(pixel(image, 0, h - 1) == 0 && pixel(image, w - 1, h - 1) == 0);
    assert(pixel(image, w / 2, 3 * scale) >> 24 == DEFAULT_BG_ALPHA);
    assert(pixel(image, w / 2, 13 * scale) == UINT32_MAX); /* grip */
    assert(pixel(image, w - 65 * scale, 14 * scale) >> 24 == 255); /* Hide keycap */
    assert(pixel(image, 10 * scale, 50 * scale) >> 24 == 255); /* Esc keycap */

    g_object_unref(buffer.layout);
    cairo_region_destroy(surface.damage);
    cairo_region_destroy(surface.backport_damage);
    cairo_destroy(buffer.cairo);
    cairo_surface_destroy(image);
}

int main(void)
{
    const unsigned width = 1597; /* floor(2048 * .78) */
    const unsigned counts[] = {16, 17, 14, 13, 13, 13};
    struct kbd kb = {.layout = &layouts[Compact75], .schemes = schemes,
        .w = width, .h = KBD_PIXEL_HEIGHT + DRAG_HANDLE_HEIGHT,
        .handle_height = DRAG_HANDLE_HEIGHT, .corner_radius = DEFAULT_CORNER_RADIUS};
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
    assert(kbd_on_hide_button(&kb, width - 37, DRAG_HANDLE_HEIGHT / 2));
    assert(!kbd_on_hide_button(&kb, width / 2, DRAG_HANDLE_HEIGHT / 2));
    assert(!kbd_on_hide_button(&kb, width - 37, DRAG_HANDLE_HEIGHT));
    assert(!kbd_on_hide_button(&kb, width, DRAG_HANDLE_HEIGHT / 2));
    for (unsigned i = 0; i < sizeof(schemes) / sizeof(*schemes); ++i) {
        schemes[i].bg.bgra[3] = DEFAULT_BG_ALPHA;
        schemes[i].font_description = pango_font_description_from_string(schemes[i].font);
    }
    check_render(&kb, 1);
    check_render(&kb, 2);
    for (unsigned i = 0; i < sizeof(schemes) / sizeof(*schemes); ++i)
        pango_font_description_free(schemes[i].font_description);
    puts("75% layout: six non-overlapping rows, all 86 key centers hit, minimum 87 x 66");
    puts("Header Hide hit area and ARGB panel passed at 1x and 2x");
    return 0;
}
