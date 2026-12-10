#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "drw.h"
#include "shm_open.h"
#include "math.h"

void drwbuf_handle_release(void *data, struct wl_buffer *wl_buffer) {
    struct drwsurf *ds = data;
    ds->released = true;
};

const struct wl_buffer_listener buffer_listener = {
    .release = drwbuf_handle_release
};

void drwsurf_handle_frame_cb(void* data, struct wl_callback* callback,
    uint32_t time)
{
    struct drwsurf *ds = data;
    wl_callback_destroy(ds->frame_cb);
    ds->frame_cb = NULL;

    drwsurf_attach(ds);
}

const struct wl_callback_listener frame_listener = {
    .done = drwsurf_handle_frame_cb
};

void drwsurf_register_frame_cb(struct drwsurf *ds)
{
    if (ds->frame_cb)
        return;
    if (!ds->attached)
        return;
    ds->frame_cb = wl_surface_frame(ds->surf);
    wl_callback_add_listener(ds->frame_cb, &frame_listener, ds);
    wl_surface_commit(ds->surf);
}

void drwsurf_damage(struct drwsurf *ds, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    cairo_rectangle_int_t rect = { x, y, w, h };
    cairo_region_union_rectangle(ds->damage, &rect);
    cairo_region_union_rectangle(ds->backport_damage, &rect);
    drwsurf_register_frame_cb(ds);
}

void
drwsurf_resize(struct drwsurf *ds, uint32_t w, uint32_t h, double s, int radius)
{
    if (ds->frame_cb) {
        wl_callback_destroy(ds->frame_cb);
        ds->frame_cb = NULL;
    }
    ds->attached = false;
    ds->scale = s;
    ds->width = ceil(w * s);
    ds->height = ceil(h * s);

    if (ds->damage)
        cairo_region_destroy(ds->damage);
    ds->damage = cairo_region_create();
    if (ds->backport_damage)
        cairo_region_destroy(ds->backport_damage);
    ds->backport_damage = cairo_region_create();

    ds->released = true;

    if (setup_buffer(ds, ds->back_buffer) || setup_buffer(ds, ds->display_buffer)) {
        fputs("Could not allocate keyboard drawing buffers\n", stderr);
        exit(1);
    }
    if (radius > 0) {
        drw_clip_panel(ds->back_buffer->cairo, w, h, radius);
        drw_clip_panel(ds->display_buffer->cairo, w, h, radius);
    }
}

void
drwsurf_backport(struct drwsurf *ds)
{
    cairo_save(ds->back_buffer->cairo);

    /* The displayed pixels already include the antialiased corner mask. */
    cairo_reset_clip(ds->back_buffer->cairo);
    cairo_scale(ds->back_buffer->cairo, 1/ds->scale, 1/ds->scale);
    cairo_set_operator(ds->back_buffer->cairo, CAIRO_OPERATOR_SOURCE);

    cairo_rectangle_int_t r = {0};
    for (int i = 0; i < cairo_region_num_rectangles(ds->backport_damage); i++) {
        cairo_region_get_rectangle(ds->backport_damage, i, &r);

        cairo_set_source_surface(ds->back_buffer->cairo, ds->display_buffer->cairo_surf, 0, 0);
        cairo_rectangle(
            ds->back_buffer->cairo,
            r.x * ds->scale,
            r.y * ds->scale,
            r.width * ds->scale,
            r.height * ds->scale
        );
        cairo_fill(ds->back_buffer->cairo);
    };

    cairo_restore(ds->back_buffer->cairo);
    cairo_region_subtract(ds->backport_damage, ds->backport_damage);
}

void
drwsurf_attach(struct drwsurf *ds)
{
    cairo_rectangle_int_t r;
    for (int i = 0; i < cairo_region_num_rectangles(ds->damage); i++) {
        cairo_region_get_rectangle(ds->damage, i, &r);
        wl_surface_damage(ds->surf, r.x, r.y, r.width, r.height);
    }
    cairo_region_subtract(ds->damage, ds->damage);
    wl_surface_attach(ds->surf, ds->back_buffer->buf, 0, 0);
    wl_surface_commit(ds->surf);
    ds->released = false;
    ds->attached = true;
}

void
drwsurf_flip(struct drwsurf *ds)
{
    if (ds->released)
        return;
    ds->released = true;
    struct drwbuf *tmp = ds->back_buffer;
    ds->back_buffer = ds->display_buffer;
    ds->display_buffer = tmp;

    drwsurf_backport(ds);
}

void
drw_draw_text(struct drwsurf *ds, Color color, uint32_t x, uint32_t y,
              uint32_t w, uint32_t h, uint32_t b, const char *label,
              PangoFontDescription *font_description, double scale)
{
    if (w <= 2 * b || h <= 2 * b)
        return;
    drwsurf_flip(ds);
    struct drwbuf *d = ds->back_buffer;
    drwsurf_damage(ds, x, y, w, h);

    cairo_save(d->cairo);

    pango_layout_set_font_description(d->layout, font_description);

    cairo_set_source_rgba(
        d->cairo, color.bgra[2] / (double)255, color.bgra[1] / (double)255,
        color.bgra[0] / (double)255, color.bgra[3] / (double)255);
    pango_layout_set_text(d->layout, label, -1);
    pango_layout_set_width(d->layout, -1);
    pango_layout_set_height(d->layout, -1);

    PangoRectangle ink, logical;
    pango_layout_get_pixel_extents(d->layout, &ink, &logical);
    int left = MIN(ink.x, logical.x), top = MIN(ink.y, logical.y);
    int width = MAX(ink.x + ink.width, logical.x + logical.width) - left;
    int height = MAX(ink.y + ink.height, logical.y + logical.height) - top;
    double fit = fmin(scale, fmin((w - 2 * b) / (double)MAX(width, 1),
                                (h - 2 * b) / (double)MAX(height, 1)));
    cairo_rectangle(d->cairo, x + b, y + b, w - 2 * b, h - 2 * b);
    cairo_clip(d->cairo);
    cairo_move_to(d->cairo, x + (w - width * fit) / 2 - left * fit,
                  y + (h - height * fit) / 2 - top * fit);
    cairo_scale(d->cairo, fit, fit);

    pango_cairo_show_layout(d->cairo, d->layout);
    cairo_restore(d->cairo);
}

void
drw_do_clear(struct drwsurf *ds, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    drwsurf_flip(ds);
    struct drwbuf *d = ds->back_buffer;
    drwsurf_damage(ds, x, y, w, h);

    cairo_save(d->cairo);

    cairo_reset_clip(d->cairo);
    cairo_set_operator(d->cairo, CAIRO_OPERATOR_CLEAR);
    cairo_rectangle(d->cairo, x, y, w, h);
    cairo_fill(d->cairo);

    cairo_restore(d->cairo);
}

static void
rectangle_path(cairo_t *cairo, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
               int rounding)
{
    double radius = fmin(rounding, fmin(w, h) / 2);
    if (radius <= 0) {
        cairo_rectangle(cairo, x, y, w, h);
        return;
    }
    cairo_new_sub_path(cairo);
    cairo_arc(cairo, x + w - radius, y + radius, radius, -M_PI / 2, 0);
    cairo_arc(cairo, x + w - radius, y + h - radius, radius, 0, M_PI / 2);
    cairo_arc(cairo, x + radius, y + h - radius, radius, M_PI / 2, M_PI);
    cairo_arc(cairo, x + radius, y + radius, radius, M_PI, 3 * M_PI / 2);
    cairo_close_path(cairo);
}

void
drw_clip_panel(cairo_t *cairo, uint32_t w, uint32_t h, int radius)
{
    cairo_antialias_t previous = cairo_get_antialias(cairo);
    cairo_set_antialias(cairo, CAIRO_ANTIALIAS_DEFAULT);
    rectangle_path(cairo, 0, 0, w, h, radius);
    cairo_clip(cairo);
    cairo_set_antialias(cairo, previous);
}

void
drw_do_rectangle(struct drwsurf *ds, Color color, uint32_t x, uint32_t y,
                 uint32_t w, uint32_t h, bool over, int rounding)
{
    drwsurf_flip(ds);
    struct drwbuf *d = ds->back_buffer;
    drwsurf_damage(ds, x, y, w, h);

    cairo_save(d->cairo);

    cairo_set_operator(d->cairo, over ? CAIRO_OPERATOR_OVER : CAIRO_OPERATOR_SOURCE);
    rectangle_path(d->cairo, x, y, w, h, rounding);
    cairo_set_source_rgba(
        d->cairo, color.bgra[2] / (double)255, color.bgra[1] / (double)255,
        color.bgra[0] / (double)255, color.bgra[3] / (double)255);
    cairo_fill(d->cairo);
    cairo_restore(d->cairo);
}

void
drw_fill_rectangle(struct drwsurf *d, Color color, uint32_t x, uint32_t y,
                   uint32_t w, uint32_t h, int rounding)
{
    drw_do_rectangle(d, color, x, y, w, h, false, rounding);
}

void
drw_over_rectangle(struct drwsurf *d, Color color, uint32_t x, uint32_t y,
                   uint32_t w, uint32_t h, int rounding)
{
    drw_do_rectangle(d, color, x, y, w, h, true, rounding);
}

uint32_t
setup_buffer(struct drwsurf *drwsurf, struct drwbuf *drwbuf)
{
    int prev_size = drwbuf->size;
    int stride = drwsurf->width * 4;
    drwbuf->size = stride * drwsurf->height;

    int fd = allocate_shm_file(drwbuf->size);
    if (fd == -1) {
        return 1;
    }

    if (drwbuf->pool_data)
        munmap(drwbuf->pool_data, prev_size);
    drwbuf->pool_data =
        mmap(NULL, drwbuf->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (drwbuf->pool_data == MAP_FAILED) {
        close(fd);
        return 1;
    }

    if (drwbuf->buf)
        wl_buffer_destroy(drwbuf->buf);
    struct wl_shm_pool *pool =
        wl_shm_create_pool(drwsurf->ctx->shm, fd, drwbuf->size);
    drwbuf->buf =
        wl_shm_pool_create_buffer(pool, 0, drwsurf->width, drwsurf->height,
                                  stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(drwbuf->buf, &buffer_listener, drwsurf);


    if (drwbuf->cairo_surf)
        cairo_surface_destroy(drwbuf->cairo_surf);
    drwbuf->cairo_surf = cairo_image_surface_create_for_data(
        drwbuf->pool_data, CAIRO_FORMAT_ARGB32, drwsurf->width,
        drwsurf->height, stride);

    if (drwbuf->cairo)
        cairo_destroy(drwbuf->cairo);
    drwbuf->cairo = cairo_create(drwbuf->cairo_surf);
    cairo_scale(drwbuf->cairo, drwsurf->scale, drwsurf->scale);
    cairo_set_antialias(drwbuf->cairo, CAIRO_ANTIALIAS_NONE);
    if (drwbuf->layout)
        g_object_unref(drwbuf->layout);
    drwbuf->layout = pango_cairo_create_layout(drwbuf->cairo);
    pango_layout_set_auto_dir(drwbuf->layout, false);
    cairo_save(drwbuf->cairo);

    return 0;
}
