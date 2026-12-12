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
    unsigned header = kb->handle_height;
    assert(pixel(image, w / 2, (header / 2) * scale) == UINT32_MAX); /* grip */
    assert(pixel(image, w / 4, 20 * scale) >> 24 == DEFAULT_BG_ALPHA);
    assert(pixel(image, 10 * scale, (header + 22) * scale) >> 24 == 255);
    unsigned unit = kb->layout->keyheight;
    unsigned border = KBD_KEY_BORDER;
    assert(pixel(image, (unit - border - 1) * scale,
                 (header + unit / 2) * scale) >> 24 == 255);
    assert(pixel(image, (unit - border) * scale,
                 (header + unit / 2) * scale) >> 24 == DEFAULT_BG_ALPHA);
    assert(pixel(image, (unit / 2) * scale,
                 (header + unit - border - 1) * scale) >> 24 == 255);
    assert(pixel(image, (unit / 2) * scale,
                 (header + unit - border) * scale) >> 24 == DEFAULT_BG_ALPHA);

    pango_layout_set_text(buffer.layout, "↗", -1);
    assert(pango_layout_get_unknown_glyphs_count(buffer.layout) == 0);

    pango_layout_set_text(buffer.layout, "⌄", -1);
    assert(pango_layout_get_unknown_glyphs_count(buffer.layout) == 0);
    if (unit <= DEFAULT_MIN_KEY_SIZE) {
        pango_layout_set_text(buffer.layout, "⌫⇧↵⇥⇪◆↑↓", -1);
        assert(pango_layout_get_unknown_glyphs_count(buffer.layout) == 0);
        /* Enter has visible ink entirely inside its cap at the compact minimum. */
        const struct key *enter = kbd_get_key(kb, 13 * unit, header + 3 * unit + unit / 2);
        assert(enter && enter->code == KEY_ENTER);
        unsigned ink = 0;
        for (unsigned y = enter->y * scale; y < (enter->y + enter->h) * scale; ++y) {
            for (unsigned x = enter->x * scale; x < (enter->x + enter->w) * scale; ++x) {
                if ((pixel(image, x, y) & 0xff) <= 64)
                    continue;
                ++ink;
                assert(x >= (enter->x + border) * scale && x < (enter->x + enter->w - border) * scale);
                assert(y >= (enter->y + border) * scale && y < (enter->y + enter->h - border) * scale);
            }
        }
        assert(ink >= 8 * scale * scale);
    }
    unsigned left = w, right = 0, top = h, bottom = 0;
    for (unsigned y = 0; y < header * scale; ++y) {
        for (unsigned x = w - header * scale; x < w; ++x) {
            if ((pixel(image, x, y) & 0xff) <= 64)
                continue;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
        }
    }
    assert(left <= right && top <= bottom);
    unsigned glyph_w = right - left + 1, glyph_h = bottom - top + 1;
    assert(glyph_w >= 5 * scale && glyph_w <= 24 * scale);
    assert(glyph_h >= 3 * scale && glyph_h <= 16 * scale);
    printf("Arrow ink at %ux: %u x %u physical pixels (%u x %u logical hit area)\n",
           scale, glyph_w, glyph_h, header, header);

    g_object_unref(buffer.layout);
    cairo_region_destroy(surface.damage);
    cairo_region_destroy(surface.backport_damage);
    cairo_destroy(buffer.cairo);
    cairo_surface_destroy(image);
}

int main(void)
{
    const unsigned width = 1152;
    const unsigned counts[] = {15, 15, 15, 14, 13, 9};
    struct kbd kb = {.layout = &layouts[Compact75], .schemes = schemes,
        .w = width, .resizable = true,
        .h = KBD_PIXEL_HEIGHT + DRAG_HANDLE_HEIGHT,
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
        assert(k->x == end && k->y == DRAG_HANDLE_HEIGHT + row * 72 && k->h == 72);
        end = k->x + k->w;
        if (k->type != Pad) {
            assert(k->w == k->width * 72);
            assert(kbd_get_key(&kb, k->x + k->w / 2, k->y + k->h / 2) == k);
            ++count;
        }
    }
    assert(row == 6);
    assert(kbd_get_key(&kb, width * 14.5 / 16, DRAG_HANDLE_HEIGHT + 4 * 72 + 36)->code == KEY_UP);
    assert(kbd_get_key(&kb, width * 14.5 / 16, DRAG_HANDLE_HEIGHT + 5 * 72 + 36)->code == KEY_DOWN);
    assert(kbd_get_key(&kb, kb.w - 1, kb.h - 1)->code == KEY_RIGHT);
    assert(kbd_on_resize_handle(&kb, width - 96, 0));
    assert(kbd_on_resize_handle(&kb, width - 49, 47));
    assert(!kbd_on_resize_handle(&kb, width - 97, 0));
    assert(!kbd_on_resize_handle(&kb, width - 48, 0));
    assert(!kbd_on_resize_handle(&kb, width - 49, 48));
    assert(!kbd_on_dms_button(&kb, width - 97, 0));
    kb.dms_available = true;
    assert(kbd_on_dms_button(&kb, width - 144, 0));
    assert(kbd_on_dms_button(&kb, width - 97, 47));
    assert(!kbd_on_dms_button(&kb, width - 145, 0));
    assert(!kbd_on_dms_button(&kb, width - 96, 0));
    assert(!kbd_on_dms_button(&kb, width - 97, 48));
    assert(!kbd_get_key(&kb, width - 97, 47));
    assert(DRAG_HANDLE_HEIGHT == 48 && DRAG_HANDLE_HEIGHT >= MIN_DRAG_HANDLE_HEIGHT);
    assert(kbd_on_hide_button(&kb, kb.w - DRAG_HANDLE_HEIGHT, 0));
    assert(kbd_on_hide_button(&kb, kb.w - 1, DRAG_HANDLE_HEIGHT - 1));
    assert(!kbd_on_hide_button(&kb, kb.w - DRAG_HANDLE_HEIGHT - 1, DRAG_HANDLE_HEIGHT / 2));
    assert(kbd_on_hide_button(&kb, kb.w - 37, DRAG_HANDLE_HEIGHT / 2));
    assert(!kbd_on_hide_button(&kb, width / 2, DRAG_HANDLE_HEIGHT / 2));
    assert(!kbd_on_hide_button(&kb, kb.w - 37, DRAG_HANDLE_HEIGHT));
    assert(!kbd_on_hide_button(&kb, kb.w, DRAG_HANDLE_HEIGHT / 2));
    for (unsigned i = 0; i < sizeof(schemes) / sizeof(*schemes); ++i) {
        schemes[i].bg.bgra[3] = DEFAULT_BG_ALPHA;
        schemes[i].font_description = pango_font_description_from_string(schemes[i].font);
    }
    check_render(&kb, 1);
    check_render(&kb, 2);
    const unsigned limits[] = {SMALLEST_MIN_KEY_SIZE, DEFAULT_MIN_KEY_SIZE, 125};
    for (unsigned i = 0; i < sizeof(limits) / sizeof(*limits); ++i) {
        unsigned unit = limits[i];
        kb.w = ANSI_UNITS * unit;
        kb.h = ANSI_ROWS * unit + DRAG_HANDLE_HEIGHT;
        kbd_init_layout(kb.layout, kb.w, kb.h - kb.handle_height,
                        kb.handle_height);
        for (const struct key *k = keys_75; k->type != Last; ++k) {
            if (k->width == 1 && k->type != Pad)
                assert(k->w == unit && k->h == unit);
            if (k->type != Pad && k->type != EndRow) {
                assert(k->w >= unit && k->h == unit);
                assert(kbd_get_key(&kb, k->x, k->y) == k);
                assert(kbd_get_key(&kb, k->x + k->w - 1, k->y + k->h - 1) == k);
            }
        }
        check_render(&kb, 1);
        if (unit <= DEFAULT_MIN_KEY_SIZE)
            check_render(&kb, 2);
    }
    kb.handle_height = 92;
    kb.h = KBD_PIXEL_HEIGHT + kb.handle_height;
    kb.w = width;
    kbd_init_layout(kb.layout, width, KBD_PIXEL_HEIGHT, kb.handle_height);
    assert(kbd_on_hide_button(&kb, kb.w - 92, 91));
    assert(!kbd_on_hide_button(&kb, kb.w - 93, 91));
    assert(kbd_on_resize_handle(&kb, kb.w - 93, 91));
    assert(kbd_on_dms_button(&kb, kb.w - 185, 91));
    assert(!kbd_on_dms_button(&kb, kb.w - 184, 91));
    assert(!kbd_on_dms_button(&kb, kb.w - 233, 91));
    check_render(&kb, 1);
    kb.handle_height = MIN_DRAG_HANDLE_HEIGHT;
    assert(kbd_on_dms_button(&kb, kb.w - 132, 0));
    assert(kbd_on_dms_button(&kb, kb.w - 89, 43));
    assert(!kbd_on_dms_button(&kb, kb.w - 89, 44));
    kb.w = 176;
    assert(kbd_on_dms_button(&kb, 44, 0));
    kb.w = 175;
    assert(!kbd_on_dms_button(&kb, 44, 0));
    for (unsigned i = 0; i < sizeof(schemes) / sizeof(*schemes); ++i)
        pango_font_description_free(schemes[i].font_description);
    puts("75% ANSI: all 81 keys hit at 72, 32 and 28 logical pixels per 1u edge");
    puts("Header arrow hit area and ARGB panel passed at 1x and 2x");
    return 0;
}
