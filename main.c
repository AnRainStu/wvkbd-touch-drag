#define _GNU_SOURCE
#include "proto/virtual-keyboard-unstable-v1-client-protocol.h"
#include "proto/wlr-layer-shell-unstable-v1-client-protocol.h"
#include "proto/xdg-shell-client-protocol.h"
#include "proto/fractional-scale-v1-client-protocol.h"
#include "proto/viewporter-client-protocol.h"
#include "proto/input-method-unstable-v2-protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <linux/input-event-codes.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/signalfd.h>
#include <sys/wait.h>
#include <time.h>
#include <poll.h>
#include <unistd.h>
#include <wayland-client-protocol.h>
#include <wayland-client.h>
#include <wchar.h>

#include "keyboard.h"
#include "config.h"
#include "drag.h"

/* lazy die macro */
#define die(...) do { fprintf(stderr, __VA_ARGS__); exit(1); } while (0)

/* array size */
#define countof(x) (sizeof(x) / sizeof(*x))

/* client state */
static const char *namespace = "wvkbd";
static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_touch *touch;
static struct wl_region *empty_region;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct zwlr_layer_surface_v1 *layer_surface;
static struct xdg_wm_base *wm_base;
static struct xdg_surface *popup_xdg_surface;
static struct xdg_popup *popup_xdg_popup;
static struct xdg_positioner *popup_xdg_positioner;
static struct zwp_virtual_keyboard_manager_v1 *vkbd_mgr;
static struct wp_fractional_scale_v1 *wfs_draw_surf;
static struct wp_fractional_scale_manager_v1 *wfs_mgr;
static struct wp_viewport *draw_surf_viewport, *popup_draw_surf_viewport;
static struct wp_viewporter *viewporter;
static struct zwp_input_method_manager_v2 *im_mgr;
static bool popup_xdg_surface_configured;
static bool layer_surface_configured;

static uint32_t available_width, available_height = 0;
static void refresh_available_dimension();

/* drawing */
static struct drw draw_ctx;
static struct drwbuf draw_surf_back_buffer, draw_surf_display_buffer, popup_draw_surf_back_buffer, popup_draw_surf_display_buffer;
static struct drwsurf draw_surf, popup_draw_surf;

/* layer surface parameters */
static uint32_t layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
static uint32_t anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                         ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                         ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;

/* application state */
static bool run_display = true;
static int cur_x = -1, cur_y = -1;
static bool cur_press = false;
static struct kbd keyboard;
static bool touch_active, dragging, position_saved;
static int32_t touch_id, left_margin, bottom_margin = 28;
static int32_t drag_left, drag_bottom, drag_x, drag_y;
static char *position_path;
static uint32_t normal_height, landscape_height;
static uint32_t dragbar_height = DRAG_HANDLE_HEIGHT;
static double key_aspect = 1.0;
static bool resizing, gesture_dirty, gesture_done;
static bool dms_disabled, dms_touch, dms_armed, dms_click, dms_pending;
static pid_t dms_pid, dms_child, dms_target;
static int dms_output = -1;
static int64_t dms_deadline, dms_next_probe;
static struct wl_callback *gesture_frame;
static uint32_t drag_height;
static double resize_offset;
static uint32_t min_key = DEFAULT_MIN_KEY_SIZE, min_unit_height;
#ifdef RESIZABLE_ANSI
static bool aspect_defined, min_key_defined;
static uint32_t saved_height;
#endif
static uint32_t resized_height;
static int32_t drag_dx, drag_dy;
static char *size_path;
static int rounding = DEFAULT_ROUNDING;
static bool hidden = false;
static bool im_auto = false;
static uint32_t custom_width = 0;
static double width_ratio = 1.0;
static enum { DOCK_FULL = 0, DOCK_LEFT = 1, DOCK_RIGHT = 2 } dock_mode = DOCK_FULL;
static uint8_t bg_alpha = 0;
static bool bg_alpha_defined = false;
static int corner_radius = -1;



/* event handler prototypes */
static void wl_pointer_enter(void *data, struct wl_pointer *wl_pointer,
                             uint32_t serial, struct wl_surface *surface,
                             wl_fixed_t surface_x, wl_fixed_t surface_y);
static void wl_pointer_leave(void *data, struct wl_pointer *wl_pointer,
                             uint32_t serial, struct wl_surface *surface);
static void wl_pointer_motion(void *data, struct wl_pointer *wl_pointer,
                              uint32_t time, wl_fixed_t surface_x,
                              wl_fixed_t surface_y);
static void wl_pointer_button(void *data, struct wl_pointer *wl_pointer,
                              uint32_t serial, uint32_t time, uint32_t button,
                              uint32_t state);
static void wl_pointer_axis(void *data, struct wl_pointer *wl_pointer,
                            uint32_t time, uint32_t axis, wl_fixed_t value);

static void wl_touch_down(void *data, struct wl_touch *wl_touch,
                          uint32_t serial, uint32_t time,
                          struct wl_surface *surface, int32_t id, wl_fixed_t x,
                          wl_fixed_t y);
static void wl_touch_up(void *data, struct wl_touch *wl_touch, uint32_t serial,
                        uint32_t time, int32_t id);
static void wl_touch_motion(void *data, struct wl_touch *wl_touch,
                            uint32_t time, int32_t id, wl_fixed_t x,
                            wl_fixed_t y);
static void wl_touch_frame(void *data, struct wl_touch *wl_touch);
static void wl_touch_cancel(void *data, struct wl_touch *wl_touch);
static void wl_touch_shape(void *data, struct wl_touch *wl_touch, int32_t id,
                           wl_fixed_t major, wl_fixed_t minor);
static void wl_touch_orientation(void *data, struct wl_touch *wl_touch,
                                 int32_t id, wl_fixed_t orientation);

static void seat_handle_capabilities(void *data, struct wl_seat *wl_seat,
                                     enum wl_seat_capability caps);
static void seat_handle_name(void *data, struct wl_seat *wl_seat,
                             const char *name);

static void handle_global(void *data, struct wl_registry *registry,
                          uint32_t name, const char *interface,
                          uint32_t version);
static void handle_global_remove(void *data, struct wl_registry *registry,
                                 uint32_t name);

static void layer_surface_configure(void *data,
                                    struct zwlr_layer_surface_v1 *surface,
                                    uint32_t serial, uint32_t w, uint32_t h);
static void layer_surface_closed(void *data,
                                 struct zwlr_layer_surface_v1 *surface);
static void im_activate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2);
static void im_deactivate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2);
static void im_surrounding_text(void *data, struct zwp_input_method_v2 *zwp_input_method_v2,
                                const char *text, uint32_t cursor, uint32_t anchor);
static void im_text_change_cause(void *data, struct zwp_input_method_v2 *zwp_input_method_v2,
                                 uint32_t cause);
static void im_content_type(void *data, struct zwp_input_method_v2 *zwp_input_method_v2,
                            uint32_t hint, uint32_t purpose);
static void im_done(void *data, struct zwp_input_method_v2 *zwp_input_method_v2);
static void im_unavailable(void *data, struct zwp_input_method_v2 *zwp_input_method_v2);
static void redimension_keyboard();
static void show();
static void hide();
static void update_gesture(void);

/* event handlers */
static const struct zwp_input_method_v2_listener input_method_listener = {
    .activate = im_activate,
    .deactivate = im_deactivate,
    .surrounding_text = im_surrounding_text,
    .text_change_cause = im_text_change_cause,
    .content_type = im_content_type,
    .done = im_done,
    .unavailable = im_unavailable,
};

static const struct wl_pointer_listener pointer_listener = {
    .enter = wl_pointer_enter,
    .leave = wl_pointer_leave,
    .motion = wl_pointer_motion,
    .button = wl_pointer_button,
    .axis = wl_pointer_axis,
};

static const struct wl_touch_listener touch_listener = {
    .down = wl_touch_down,
    .up = wl_touch_up,
    .motion = wl_touch_motion,
    .frame = wl_touch_frame,
    .cancel = wl_touch_cancel,
    .shape = wl_touch_shape,
    .orientation = wl_touch_orientation,
};

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_handle_capabilities,
    .name = seat_handle_name,
};

void
wl_surface_enter(void *data, struct wl_surface *wl_surface,
                 struct wl_output *wl_output)
{
}

void
wl_surface_leave(void *data, struct wl_surface *wl_surface,
                 struct wl_output *wl_output) {
}

void
wl_preferred_buffer_scale(void *data, struct wl_surface *wl_surface,
                          int scale) {
    keyboard.preferred_scale = scale;
}

void
wl_preferred_buffer_transform(void *data, struct wl_surface *wl_surface,
                              uint32_t transform) {
}

static const struct wl_surface_listener surface_listener = {
    .enter = wl_surface_enter,
    .leave = wl_surface_leave,
    .preferred_buffer_scale = wl_preferred_buffer_scale,
    .preferred_buffer_transform = wl_preferred_buffer_transform,
};

static const struct wl_registry_listener registry_listener = {
    .global = handle_global,
    .global_remove = handle_global_remove,
};

void
initiate_configure(void *data, struct zwlr_layer_surface_v1 *surface,
                   uint32_t serial, uint32_t w, uint32_t h)
{
    available_width = w;
    available_height = h;
    zwlr_layer_surface_v1_ack_configure(surface, serial);
}

void
initiate_closed(void *data, struct zwlr_layer_surface_v1 *surface)
{
}

static const struct zwlr_layer_surface_v1_listener initiate_listener = {
    .configure = initiate_configure,
    .closed = initiate_closed,
};

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = layer_surface_configure,
    .closed = layer_surface_closed,
};

/* configuration, allows nested code to access above variables */

char *
estrdup(const char *s)
{
    char *p;

    if (!(p = strdup(s))) {
        fprintf(stderr, "strdup:");
        exit(6);
    }

    return p;
}

static void
load_position(void)
{
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    const char *socket = getenv("WAYLAND_DISPLAY");
    if (!socket)
        socket = "wayland-0";
    if (!runtime || runtime[0] != '/' || strchr(socket, '/'))
        return;
    size_t length = strlen(runtime) + strlen(socket) + sizeof("/wvkbd-position.");
    position_path = malloc(length);
    if (!position_path)
        return;
    snprintf(position_path, length, "%s/wvkbd-position.%s", runtime, socket);
    FILE *file = fopen(position_path, "r");
    if (file) {
        long long left, bottom;
        char extra;
        if (fscanf(file, "%10lld,%10lld %c", &left, &bottom, &extra) == 2 &&
            left >= 0 && left <= INT32_MAX && bottom >= 0 && bottom <= INT32_MAX) {
            left_margin = left;
            bottom_margin = bottom;
            position_saved = true;
        }
        fclose(file);
    }
}

static void
lock_instance(void)
{
    const char *socket = getenv("WAYLAND_DISPLAY");
    if (!socket || !*socket)
        socket = "wayland-0";
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (socket[0] != '/' && (!runtime || runtime[0] != '/'))
        return;
    char *path = socket[0] == '/' ? g_strdup_printf("%s.wvkbd-lock", socket) :
                 g_strdup_printf("%s/%s.wvkbd-lock", runtime, socket);
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        die("Cannot open keyboard lock %s: %s\n", path, strerror(errno));
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        if (errno == EWOULDBLOCK)
            die("wvkbd is already running on %s\n", socket);
        die("Cannot lock keyboard on %s: %s\n", socket, strerror(errno));
    }
    /* Keep the lock and its file until process exit so remapping is exclusive. */
    g_free(path);
}

static void
save_position(void)
{
    if (left_margin == drag_left && bottom_margin == drag_bottom)
        return;
    position_saved = true;
    if (!position_path)
        return;
    size_t length = strlen(position_path) + sizeof(".XXXXXX");
    char *temporary = malloc(length);
    if (!temporary)
        return;
    snprintf(temporary, length, "%s.XXXXXX", position_path);
    int fd = mkstemp(temporary);
    if (fd >= 0) {
        FILE *file = fdopen(fd, "w");
        if (file) {
            bool written = fprintf(file, "%d,%d\n", left_margin, bottom_margin) > 0;
            if (fclose(file) == 0 && written)
                rename(temporary, position_path);
        } else {
            close(fd);
        }
        unlink(temporary);
    }
    free(temporary);
}

static void
set_position(void)
{
    zwlr_layer_surface_v1_set_margin(layer_surface, 0, 0, bottom_margin, left_margin);
}

static void
load_size(void)
{
#ifdef RESIZABLE_ANSI
    size_path = g_build_filename(g_get_user_config_dir(), "wvkbd-touch-drag", "state", NULL);
    FILE *file = fopen(size_path, "r");
    if (file) {
        long long rows_height;
        double aspect;
        char extra;
        if (fscanf(file, "%10lld %lf %c", &rows_height, &aspect, &extra) == 2 &&
            rows_height > 0 && rows_height <= INT32_MAX && aspect >= 0.5 && aspect <= 2.0) {
            saved_height = rows_height;
            if (!aspect_defined)
                key_aspect = aspect;
            /* Keep a previously saved compact size usable without repeating CLI flags. */
            if (!min_key_defined) {
                uint32_t unit = saved_height / ANSI_ROWS;
                uint32_t shorter_edge = MIN(unit, (uint32_t)(unit * aspect + 0.5));
                min_key = MIN(min_key, MAX(SMALLEST_MIN_KEY_SIZE, shorter_edge));
            }
        }
        fclose(file);
    }
#endif
}

static void
save_size(void)
{
    if (!size_path)
        return;
    char *dir = g_path_get_dirname(size_path);
    char *contents = g_strdup_printf("%u %.17g\n", resized_height, key_aspect);
    if (g_mkdir_with_parents(dir, 0700) != 0 ||
        !g_file_set_contents(size_path, contents, -1, NULL))
        fprintf(stderr, "Could not save keyboard size to %s\n", size_path);
    g_free(contents);
    g_free(dir);
}

/* dms ipc can fall back to another display. Pin qs IPC to this session instead. */
static pid_t
dms_session_pid(void)
{
    const char *display_name = getenv("WAYLAND_DISPLAY");
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (!runtime || !*runtime || getenv("WAYLAND_SOCKET"))
        return 0;
    if (!display_name)
        display_name = "wayland-0";
    GDir *dir = g_dir_open(runtime, 0, NULL);
    if (!dir)
        return 0;
    const char *name;
    pid_t pid = 0;
    /* shortcut: uses DMS 2.1.2 runtime records until it offers strict session IPC. */
    while (!pid && (name = g_dir_read_name(dir))) {
        if ((!g_str_has_prefix(name, "dms-") && !g_str_has_prefix(name, "danklinux-")) ||
            !g_str_has_suffix(name, ".session"))
            continue;
        char *path = g_build_filename(runtime, name, NULL);
        char *value = NULL;
        if (g_file_get_contents(path, &value, NULL, NULL) &&
            !strcmp(g_strstrip(value), display_name)) {
            path[strlen(path) - strlen(".session")] = '\0';
            char *pid_path = g_strconcat(path, ".pid", NULL);
            g_free(value);
            value = NULL;
            if (g_file_get_contents(pid_path, &value, NULL, NULL)) {
                char *end;
                const char *number = g_strstrip(value);
                long candidate = strtol(number, &end, 10);
                if (end != number && !*end && candidate > 0 && candidate <= INT32_MAX &&
                    kill(candidate, 0) == 0)
                    pid = candidate;
            }
            g_free(pid_path);
        }
        g_free(value);
        g_free(path);
    }
    g_dir_close(dir);
    return pid;
}

static void
dms_set_available(pid_t pid)
{
    dms_pid = pid;
    bool available = pid != 0;
    if (keyboard.dms_available == available)
        return;
    keyboard.dms_available = available;
    if (!available)
        dms_armed = dms_click = dms_pending = false;
    if (run_display && layer_surface_configured)
        kbd_draw_header(&keyboard);
}

static bool
dms_start(pid_t target, bool activate)
{
    int output[2];
    if (pipe2(output, O_CLOEXEC | O_NONBLOCK) == -1)
        return false;
    char pid[16];
    snprintf(pid, sizeof(pid), "%d", target);
    char *args[] = {"qs", "ipc", "--pid", pid, "call", "dock",
                    activate ? "toggle" : "status", NULL};
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (!error) {
        error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        if (!error)
            error = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        if (!error)
            error = posix_spawn_file_actions_adddup2(&actions, output[1], STDOUT_FILENO);
        if (!error)
            error = posix_spawnp(&dms_child, args[0], &actions, NULL, args, environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(output[1]);
    if (error) {
        close(output[0]);
        return false;
    }
    dms_output = output[0];
    dms_target = target;
    dms_deadline = monotime() + 1500;
    return true;
}

static void
dms_activate(void)
{
    if (dms_child)
        dms_pending = true;
    else if (!dms_pid || dms_session_pid() != dms_pid || !dms_start(dms_pid, true))
        dms_set_available(0);
}

static int
dms_update(void)
{
    if (dms_disabled)
        return -1;
    int64_t now = monotime();
    if (dms_child) {
        int status;
        pid_t result = waitpid(dms_child, &status, WNOHANG);
        if (!result || (result == -1 && errno == EINTR)) {
            if (now >= dms_deadline)
                kill(dms_child, SIGKILL);
            return 50;
        }
        char response[64];
        ssize_t length = read(dms_output, response, sizeof(response) - 1);
        close(dms_output);
        dms_child = 0;
        bool available = false;
        if (result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0 && length > 0) {
            response[length] = '\0';
            g_strstrip(response);
            available = !strcmp(response, "hidden") || !strcmp(response, "visible") ||
                        !strcmp(response, "DOCK_SHOW_SUCCESS") ||
                        !strcmp(response, "DOCK_HIDE_SUCCESS");
        }
        dms_set_available(available ? dms_target : 0);
        if (dms_pending) {
            dms_pending = false;
            if (available && layer_surface_configured)
                dms_activate();
        }
        dms_next_probe = now + 3000;
    }
    if (!dms_child && layer_surface_configured && now >= dms_next_probe) {
        pid_t target = dms_session_pid();
        if (target != dms_pid)
            dms_set_available(0);
        if (!target || !dms_start(target, false)) {
            dms_set_available(0);
            dms_next_probe = now + 3000;
        }
    }
    return dms_child ? 50 : layer_surface_configured ? (int)(dms_next_probe - now) : -1;
}

void
wl_touch_down(void *data, struct wl_touch *wl_touch, uint32_t serial,
              uint32_t time, struct wl_surface *surface, int32_t id,
              wl_fixed_t x, wl_fixed_t y)
{
    if (!layer_surface_configured || !popup_xdg_surface_configured ||
        surface != draw_surf.surf || touch_active || gesture_done) {
        return;
    }

    struct key *next_key;
    int32_t touch_x = wl_fixed_to_int(x);
    int32_t touch_y = wl_fixed_to_int(y);

    touch_active = true;
    touch_id = id;
    cur_press = false;
    dms_click = false;
    kbd_unpress_key(&keyboard, time);
    drag_x = touch_x;
    drag_y = touch_y;
    drag_left = left_margin;
    drag_bottom = bottom_margin;
    drag_height = keyboard.h;

    if (kbd_on_resize_handle(&keyboard, touch_x, touch_y)) {
        resizing = true;
        resize_offset = (keyboard.h - keyboard.handle_height) / ANSI_ROWS;
        kbd_clear_last_popup(&keyboard);
        return;
    }

    if (kbd_on_dms_button(&keyboard, touch_x, touch_y)) {
        dms_touch = dms_armed = true;
        return;
    }

    if (touch_y >= 0 && touch_y < (int32_t)keyboard.handle_height) {
        if (kbd_on_hide_button(&keyboard, touch_x, touch_y)) {
            keyboard.dismiss = true;
            return;
        }
        dragging = true;
        kbd_clear_last_popup(&keyboard);
        return;
    }

    next_key = kbd_get_key(&keyboard, touch_x, touch_y);
    if (next_key) {
        kbd_press_key(&keyboard, next_key, time);
    } else if (keyboard.compose) {
        keyboard.compose = 0;
        kbd_switch_layout(&keyboard, keyboard.prevlayout,
                          keyboard.last_abc_index);
    }
}

void
wl_touch_up(void *data, struct wl_touch *wl_touch, uint32_t serial,
            uint32_t time, int32_t id)
{
    if (!touch_active || id != touch_id) {
        return;
    }
    touch_active = false;
    if (dms_touch) {
        dms_touch = false;
        if (dms_armed) {
            dms_armed = false;
            dms_activate();
        }
    } else if (resizing || dragging)
        gesture_done = true;
    else
        kbd_release_key(&keyboard, time);
}

void
wl_touch_motion(void *data, struct wl_touch *wl_touch, uint32_t time,
                int32_t id, wl_fixed_t x, wl_fixed_t y)
{
    if (!layer_surface_configured || !touch_active || id != touch_id) {
        return;
    }

    if (resizing || dragging) {
        /* shortcut: assumes niri/Smithay's fixed grab origin; revisit for other compositors. */
        drag_dx = wl_fixed_to_int(x) - drag_x;
        drag_dy = wl_fixed_to_int(y) - drag_y;
        gesture_dirty = true;
        return;
    }

    if (dms_touch) {
        dms_armed &= kbd_on_dms_button(&keyboard, wl_fixed_to_int(x), wl_fixed_to_int(y));
        return;
    }

    uint32_t touch_x, touch_y;

    touch_x = wl_fixed_to_int(x);
    touch_y = wl_fixed_to_int(y);

    kbd_motion_key(&keyboard, time, touch_x, touch_y);
}

void
wl_touch_frame(void *data, struct wl_touch *wl_touch)
{
}

void
wl_touch_cancel(void *data, struct wl_touch *wl_touch)
{
    if (!touch_active) {
        return;
    }
    touch_active = false;
    if (dms_touch) {
        dms_touch = dms_armed = false;
    } else if (resizing || dragging) {
        gesture_dirty = false;
        gesture_done = true;
    } else {
        kbd_release_key(&keyboard, monotime() + keyboard.last_press_offset);
    }
}

void
wl_touch_shape(void *data, struct wl_touch *wl_touch, int32_t id,
               wl_fixed_t major, wl_fixed_t minor)
{
}

void
wl_touch_orientation(void *data, struct wl_touch *wl_touch, int32_t id,
                     wl_fixed_t orientation)
{
}

void
wl_pointer_enter(void *data, struct wl_pointer *wl_pointer, uint32_t serial,
                 struct wl_surface *surface, wl_fixed_t surface_x,
                 wl_fixed_t surface_y)
{
    cur_x = wl_fixed_to_int(surface_x);
    cur_y = wl_fixed_to_int(surface_y);
}

void
wl_pointer_leave(void *data, struct wl_pointer *wl_pointer, uint32_t serial,
                 struct wl_surface *surface)
{
    cur_x = cur_y = -1;
    dms_click = false;
}

void
wl_pointer_motion(void *data, struct wl_pointer *wl_pointer, uint32_t time,
                  wl_fixed_t surface_x, wl_fixed_t surface_y)
{
    if(!layer_surface_configured || !popup_xdg_surface_configured) {
        return;
    }

    cur_x = wl_fixed_to_int(surface_x);
    cur_y = wl_fixed_to_int(surface_y);

    if (cur_press && !touch_active) {
        kbd_motion_key(&keyboard, time, cur_x, cur_y);
    }
}

void
wl_pointer_button(void *data, struct wl_pointer *wl_pointer, uint32_t serial,
                  uint32_t time, uint32_t button, uint32_t state)
{
    if (!layer_surface_configured || !popup_xdg_surface_configured || touch_active || gesture_done) {
        return;
    }

    struct key *next_key;
    cur_press = state == WL_POINTER_BUTTON_STATE_PRESSED;

    if (button == BTN_LEFT && (dms_click ||
        (cur_press && kbd_on_dms_button(&keyboard, cur_x, cur_y)))) {
        dms_click = cur_press;
        cur_press = false;
        if (!dms_click && kbd_on_dms_button(&keyboard, cur_x, cur_y))
            dms_activate();
        return;
    }

    if (cur_press && cur_y < (int)keyboard.handle_height) {
        cur_press = false;
        if (button == BTN_LEFT && kbd_on_hide_button(&keyboard, cur_x, cur_y))
            keyboard.dismiss = true;
        return;
    }

    if (cur_press) {
        kbd_unpress_key(&keyboard, time);
    } else {
        kbd_release_key(&keyboard, time);
    }

    if (cur_press && cur_x >= 0) {
        next_key = kbd_get_key(&keyboard, cur_x, cur_y);
        if (next_key) {
            kbd_press_key(&keyboard, next_key, time);
        } else if (keyboard.compose) {
            keyboard.compose = 0;
            kbd_switch_layout(&keyboard, keyboard.prevlayout,
                              keyboard.last_abc_index);
        }
    }
}

void
wl_pointer_axis(void *data, struct wl_pointer *wl_pointer, uint32_t time,
                uint32_t axis, wl_fixed_t value)
{
    if (!layer_surface_configured || !popup_xdg_surface_configured || touch_active) {
        return;
    }

    kbd_next_layer(&keyboard, NULL, (value >= 0));
}

void
seat_handle_capabilities(void *data, struct wl_seat *wl_seat,
                         enum wl_seat_capability caps)
{
    if ((caps & WL_SEAT_CAPABILITY_POINTER)) {
        if (pointer == NULL) {
            pointer = wl_seat_get_pointer(wl_seat);
            wl_pointer_add_listener(pointer, &pointer_listener, NULL);
        }
    } else {
        if (pointer != NULL) {
            wl_pointer_destroy(pointer);
            pointer = NULL;
        }
    }
    if ((caps & WL_SEAT_CAPABILITY_TOUCH)) {
        if (touch == NULL) {
            touch = wl_seat_get_touch(wl_seat);
            wl_touch_add_listener(touch, &touch_listener, NULL);
        }
    } else {
        if (touch != NULL) {
            wl_touch_cancel(NULL, touch);
            wl_touch_destroy(touch);
            touch = NULL;
        }
    }
}

void
seat_handle_name(void *data, struct wl_seat *wl_seat, const char *name)
{
}

static void
xdg_wm_base_ping(void *data, struct xdg_wm_base *xdg_wm_base, uint32_t serial)
{
    xdg_wm_base_pong(xdg_wm_base, serial);
}

static const struct xdg_wm_base_listener xdg_wm_base_listener = {
    .ping = xdg_wm_base_ping,
};

void
handle_global(void *data, struct wl_registry *registry, uint32_t name,
              const char *interface, uint32_t version)
{
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        compositor =
            wl_registry_bind(registry, name, &wl_compositor_interface, 6);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        draw_ctx.shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
        wl_seat_add_listener(seat, &seat_listener, NULL);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        layer_shell =
            wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(wm_base, &xdg_wm_base_listener, NULL);
    } else if (strcmp(interface,
                      wp_fractional_scale_manager_v1_interface.name) == 0) {
        wfs_mgr = wl_registry_bind(
            registry, name, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0) {
        viewporter =
            wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    } else if (strcmp(interface,
                      zwp_virtual_keyboard_manager_v1_interface.name) == 0) {
        vkbd_mgr = wl_registry_bind(
            registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
    } else if (im_auto && strcmp(interface, zwp_input_method_manager_v2_interface.name) == 0) {
        im_mgr = wl_registry_bind(registry, name, &zwp_input_method_manager_v2_interface, 1);
    }
}

void
handle_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static void
xdg_popup_surface_configure(void *data, struct xdg_surface *xdg_surface,
                            uint32_t serial)
{
    xdg_surface_ack_configure(xdg_surface, serial);
    popup_xdg_surface_configured = true;
    drwsurf_attach(&popup_draw_surf);
}

static const struct xdg_surface_listener xdg_popup_surface_listener = {
    .configure = xdg_popup_surface_configure,
};

static void
xdg_popup_configure(void *data, struct xdg_popup *xdg_popup, int32_t x,
                    int32_t y, int32_t width, int32_t height)
{
}

static void
xdg_popup_done(void *data, struct xdg_popup *xdg_popup)
{
}

static const struct xdg_popup_listener xdg_popup_listener = {
    .configure = xdg_popup_configure,
    .popup_done = xdg_popup_done,
};

static void
wp_fractional_scale_preferred_scale(
    void *data, struct wp_fractional_scale_v1 *wp_fractional_scale_v1,
    uint32_t scale)
{
    keyboard.preferred_fractional_scale = (double)scale / 120;
}

static const struct wp_fractional_scale_v1_listener
    wp_fractional_scale_listener = {
        .preferred_scale = wp_fractional_scale_preferred_scale,
};

void
im_activate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
{
    show();
}

void
im_deactivate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
{
    hide();
}

void
im_surrounding_text(void *data, struct zwp_input_method_v2 *zwp_input_method_v2,
                    const char *text, uint32_t cursor, uint32_t anchor)
{
}

void im_text_change_cause(void *data, struct zwp_input_method_v2 *zwp_input_method_v2,
                          uint32_t cause)
{
}

void im_content_type(void *data, struct zwp_input_method_v2 *zwp_input_method_v2,
                     uint32_t hint, uint32_t purpose)
{
}

void
im_done(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
{
}

void
im_unavailable(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
{
}

void
redimension_keyboard()
{
    keyboard.landscape = available_width > available_height;

    enum layout_id layer;
    uint32_t height;
    if (keyboard.landscape) {
        layer = keyboard.landscape_layers[0];
        height = landscape_height;
    } else {
        layer = keyboard.layers[0];
        height = normal_height;
    }

    uint32_t max_width = available_width > 48 ? available_width - 48 : 1;
    keyboard.handle_height = MIN(dragbar_height, MAX(MIN_DRAG_HANDLE_HEIGHT, available_height / 4));
    /* Allow six full-height rows on scaled tablet outputs. */
    uint32_t max_height = available_height > 56 ? available_height - 28 : available_height;
    if (max_height <= keyboard.handle_height)
        die("Output %ux%u is too small for the touch bar and keys\n", available_width, available_height);
#ifdef RESIZABLE_ANSI
    uint32_t requested = height ? height : saved_height ? saved_height : KBD_PIXEL_HEIGHT;
    if (custom_width && !height)
        requested = INT32_MAX;
    if (resized_height)
        requested = resized_height;
    struct ansi_size size = ansi_size_for(max_width, max_height - keyboard.handle_height,
                                         resized_height ? 0 : custom_width, requested, key_aspect,
                                         min_key, min_unit_height);
    if (!size.unit_w || !size.unit_h)
        die("Output too small for keyboard\n");
    keyboard.w = ANSI_UNITS * size.unit_w;
    height = ANSI_ROWS * size.unit_h;
    if (size.unit_w < min_key || size.unit_h < MAX(min_key, min_unit_height))
        fprintf(stderr, "Output too small for requested minimum: %ux%u logical pixels per 1u\n",
                size.unit_w, size.unit_h);
#else
    uint32_t wanted_width = custom_width ? custom_width : available_width * 0.78;
    keyboard.w = wanted_width < max_width ? wanted_width : max_width;
#endif
    if (keyboard.w < (keyboard.resizable ? 3 : 2) * MIN_DRAG_HANDLE_HEIGHT)
        die("Output %ux%u is too small for separate touch controls\n", available_width, available_height);
    if (height > max_height - keyboard.handle_height)
        height = max_height - keyboard.handle_height;
    keyboard.h = height + keyboard.handle_height;
    keyboard.layout = &keyboard.layouts[layer];
    keyboard.layer_index = 0;
    keyboard.prevlayout = keyboard.layout;
    keyboard.last_abc_layout = keyboard.layout;
    keyboard.last_abc_index = 0;
}

static void
resize_popup(void)
{
    if (popup_draw_surf.surf) {
        xdg_popup_destroy(popup_xdg_popup);
        if (popup_draw_surf_viewport)
            wp_viewport_destroy(popup_draw_surf_viewport);
        xdg_surface_destroy(popup_xdg_surface);
        wl_surface_destroy(popup_draw_surf.surf);
    }
    drwsurf_resize(&popup_draw_surf, keyboard.w, keyboard.h * 2, keyboard.scale, 0);
    popup_draw_surf.surf = wl_compositor_create_surface(compositor);
    xdg_positioner_set_size(popup_xdg_positioner, keyboard.w, keyboard.h * 2);
    xdg_positioner_set_anchor_rect(popup_xdg_positioner, 0, -(int32_t)keyboard.h,
                                   keyboard.w, keyboard.h * 2);

    wl_surface_set_input_region(popup_draw_surf.surf, empty_region);
    popup_xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, popup_draw_surf.surf);
    popup_xdg_surface_configured = false;
    xdg_surface_add_listener(popup_xdg_surface, &xdg_popup_surface_listener, NULL);
    popup_xdg_popup = xdg_surface_get_popup(popup_xdg_surface, NULL, popup_xdg_positioner);
    xdg_popup_add_listener(popup_xdg_popup, &xdg_popup_listener, NULL);
    zwlr_layer_surface_v1_get_popup(layer_surface, popup_xdg_popup);

    if (wfs_mgr && viewporter) {
        popup_draw_surf_viewport = wp_viewporter_get_viewport(viewporter, popup_draw_surf.surf);
        wp_viewport_set_destination(popup_draw_surf_viewport, keyboard.w, keyboard.h * 2);
    } else {
        wl_surface_set_buffer_scale(popup_draw_surf.surf, keyboard.scale);
    }

    wl_surface_commit(popup_draw_surf.surf);
}

static void
resize_drawing(void)
{
    if (draw_surf_viewport)
        wp_viewport_set_destination(draw_surf_viewport, keyboard.w, keyboard.h);
    else
        wl_surface_set_buffer_scale(draw_surf.surf, keyboard.scale);
    kbd_resize(&keyboard, layouts, NumLayouts);
    drwsurf_attach(&draw_surf);
}

static void
gesture_frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
    wl_callback_destroy(callback);
    gesture_frame = NULL;
}

static const struct wl_callback_listener gesture_frame_listener = {
    .done = gesture_frame_done,
};

static void
finish_gesture(bool refresh_popup)
{
    if (resizing && keyboard.h != drag_height) {
        resized_height = keyboard.h - keyboard.handle_height;
        if (refresh_popup && keyboard.show_popup)
            resize_popup();
        save_size();
    }
    save_position();
    resizing = dragging = gesture_done = gesture_dirty = false;
}

static void
update_gesture(void)
{
    struct timespec start;
    if (keyboard.debug)
        clock_gettime(CLOCK_MONOTONIC, &start);
    bool size_changed = false;
    int32_t left = left_margin, bottom = bottom_margin;
    if (gesture_dirty && resizing) {
        /* Project onto the corner's allowed direction in the fixed touch coordinates. */
        double horizontal = ANSI_UNITS * key_aspect, vertical = ANSI_ROWS;
        double delta = (drag_dx * horizontal - drag_dy * vertical) /
                       (horizontal * horizontal + vertical * vertical);
        long requested_unit = lround(resize_offset + delta);
        struct ansi_size size = ansi_size_for(available_width > 48 ? available_width - 48 : 1,
            (available_height > 56 ? available_height - 28 : available_height) - keyboard.handle_height,
            0, requested_unit > 0 ? requested_unit * ANSI_ROWS : 1, key_aspect,
            min_key, min_unit_height);
        /* Drop excess travel at either limit so reversing direction responds immediately. */
        if (requested_unit != (long)size.unit_h)
            resize_offset = size.unit_h - delta;
        uint32_t new_height = keyboard.handle_height + ANSI_ROWS * size.unit_h;
        size_changed = new_height != keyboard.h;
        keyboard.w = ANSI_UNITS * size.unit_w;
        keyboard.h = new_height;
        left = clamp_margin(drag_left, available_width, keyboard.w);
        bottom = clamp_margin(drag_bottom, available_height, new_height);
    } else if (gesture_dirty && dragging) {
        left = clamp_margin((int64_t)drag_left + drag_dx, available_width, keyboard.w);
        bottom = clamp_margin((int64_t)drag_bottom - drag_dy, available_height, keyboard.h);
    }
    gesture_dirty = false;

    if (size_changed || left != left_margin || bottom != bottom_margin) {
        left_margin = left;
        bottom_margin = bottom;
        set_position();
        gesture_frame = wl_surface_frame(draw_surf.surf);
        wl_callback_add_listener(gesture_frame, &gesture_frame_listener, NULL);
        if (size_changed) {
            zwlr_layer_surface_v1_set_size(layer_surface, keyboard.w, keyboard.h);
            bool show_popup = keyboard.show_popup;
            keyboard.show_popup = false;
            resize_drawing();
            keyboard.show_popup = show_popup;
        } else {
            wl_surface_commit(draw_surf.surf);
        }
        if (keyboard.debug) {
            struct timespec end;
            clock_gettime(CLOCK_MONOTONIC, &end);
            double elapsed = (end.tv_sec - start.tv_sec) * 1000.0 +
                             (end.tv_nsec - start.tv_nsec) / 1000000.0;
            fprintf(stderr, "Gesture %s: %ux%u +%d,%d, %.3f ms\n",
                    resizing ? "resize" : "move", keyboard.w, keyboard.h,
                    left_margin, bottom_margin, elapsed);
        }
    }

    if (gesture_done)
        finish_gesture(true);
}

void
layer_surface_configure(void *data, struct zwlr_layer_surface_v1 *surface,
                        uint32_t serial, uint32_t w, uint32_t h)
{
    zwlr_layer_surface_v1_ack_configure(surface, serial);
    if (surface != layer_surface || layer_surface_configured)
        return;

    if (keyboard.w != w || keyboard.h != h) {
        hide();
        show();
        return;
    }
    layer_surface_configured = true;
    keyboard.scale = keyboard.preferred_fractional_scale ?
                     keyboard.preferred_fractional_scale : keyboard.preferred_scale;
    hidden = false;
    resize_popup();
    resize_drawing();
}

void
layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *surface)
{
    zwlr_layer_surface_v1_destroy(surface);
    wl_surface_destroy(draw_surf.surf);
    run_display = false;
}

void
usage(char *argv0)
{
    fprintf(stderr,
            "usage: %s [-hov] [-H height] [-L landscape height] [-fn font] [-l "
            "layers]\n",
            argv0);
    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -D          - Enable debug\n");
    fprintf(stderr, "  -o          - Print pressed keys to standard output\n");
    fprintf(stderr,
            "  -O          - Print intersected keys to standard output\n");
    fprintf(stderr, "  -H [int]    - Height in pixels\n");
    fprintf(stderr, "  -L [int]    - Landscape height in pixels\n");
    fprintf(stderr, "  --height [int] - Key area height in both orientations\n");
#ifdef RESIZABLE_ANSI
    fprintf(stderr, "  --key-aspect [0.5-2.0] - ANSI key width/height (default 1.0)\n");
    fprintf(stderr, "  --min-key [pixels]     - Shorter 1u edge (%d-%d, default %d)\n",
            SMALLEST_MIN_KEY_SIZE, LARGEST_MIN_KEY_SIZE, DEFAULT_MIN_KEY_SIZE);
    fprintf(stderr, "  --min-scale [0-1]      - Minimum scale relative to default 1u height\n");
#endif
    fprintf(stderr, "  -R [int]    - Rounding radius in pixels\n");
    fprintf(stderr, "  --fn [font] - Set font (e.g: DejaVu Sans 20)\n");
    fprintf(stderr, "  --hidden    - Start hidden (send SIGUSR2 to show)\n");
    fprintf(stderr, "  --no-popup             - Disable the key-press popup\n");
    fprintf(stderr, "  --no-highlight         - Don't highlight a key while pressed\n");
    fprintf(stderr, "  --no-feedback          - Disable all key-press feedback "
                    "(--no-popup and --no-highlight)\n");
    fprintf(
        stderr,
        "  --alpha [int]          - Set alpha value for all colors [0-255]\n");
    fprintf(stderr, "  --auto                 - Automatically toggle visibility based on focus\n");
    fprintf(stderr, "  --bg [rrggbb|aa]       - Set color of background\n");
    fprintf(stderr, "  --fg [rrggbb|aa]       - Set color of keys\n");
    fprintf(stderr, "  --fg-sp [rrggbb|aa]    - Set color of special keys\n");
    fprintf(stderr, "  --press [rrggbb|aa]    - Set color of pressed keys\n");
    fprintf(stderr,
            "  --press-sp [rrggbb|aa] - Set color of pressed special keys\n");
    fprintf(stderr, "  --swipe [rrggbb|aa]    - Set color of swiped keys\n");
    fprintf(stderr,
            "  --swipe-sp [rrggbb|aa] - Set color of swiped special keys\n");
    fprintf(stderr, "  --text [rrggbb|aa]     - Set color of text on keys\n");
    fprintf(stderr,
            "  --text-sp [rrggbb|aa]  - Set color of text on special keys\n");
    fprintf(stderr,
            "  --text-press [rrggbb|aa]    - Set color of text on pressed keys\n");
    fprintf(stderr,
            "  --text-press-sp [rrggbb|aa] - Set color of text on pressed special keys\n");
    fprintf(stderr,
            "  --text-swipe [rrggbb|aa]    - Set color of text on swiped keys\n");
    fprintf(stderr,
            "  --text-swipe-sp [rrggbb|aa] - Set color of text on swiped special keys\n");
    fprintf(stderr,
            "  --list-layers      - Print the list of available layers\n");
    fprintf(stderr,
            "  -l                 - Comma separated list of layers\n");
    fprintf(stderr, "  --landscape-layers - Comma separated list of "
                    "landscape layers\n");
    fprintf(stderr, "  --dock [left|right|full] - Dock keyboard to left or right edge\n");
    fprintf(stderr, "  --ratio [0.3-1.0]        - Screen width ratio for docked keyboard\n");
#ifdef RESIZABLE_ANSI
    fprintf(stderr, "  --width [pixels]         - Requested panel width\n");
#else
    fprintf(stderr, "  --width [pixels]         - Custom fixed width in pixels\n");
#endif
    fprintf(stderr, "  --corner-radius [pixels] - Outer radius (default %d, 0 for square)\n", DEFAULT_CORNER_RADIUS);
    fprintf(stderr, "  --bg-alpha [0-255]       - Background opacity (default %d)\n", DEFAULT_BG_ALPHA);
    fprintf(stderr, "  --dragbar-height [pixels] - Top touch bar height (default %d, minimum %d)\n",
            DRAG_HANDLE_HEIGHT, MIN_DRAG_HANDLE_HEIGHT);
    fprintf(stderr, "  --double-space-period    - Double tap space to insert period and space\n");
    fprintf(stderr, "  --no-dms-button          - Hide the optional DMS Dock button\n");
    fprintf(stderr, "  --non-exclusive    - Allow the keyboard to overlap "
                    "windows. Do not request an exclusive zone from the "
                    "compositor\n");
    fprintf(stderr, "  --wayland-layer [background|bottom|top|overlay]"
                    " - Wayland layer shell z index\n");
}

void
list_layers()
{
    int i;
    for (i = 0; i < NumLayouts - 1; i++) {
        if (layouts[i].name) {
            puts(layouts[i].name);
        }
    }
}

void
hide()
{
    if (!layer_surface) {
        return;
    }

    // Ensure active keys are released, so they're not repeated infinitely.
    uint32_t time = (uint32_t) (monotime() + keyboard.last_press_offset);
    wl_touch_cancel(NULL, touch);
    if (gesture_done)
        finish_gesture(false);
    if (gesture_frame) {
        wl_callback_destroy(gesture_frame);
        gesture_frame = NULL;
    }
    cur_press = false;
    dms_armed = dms_click = dms_pending = false;
    kbd_unpress_key(&keyboard, time);

    if (wfs_draw_surf) {
        wp_fractional_scale_v1_destroy(wfs_draw_surf);
        wfs_draw_surf = NULL;
    }
    if (draw_surf_viewport) {
        wp_viewport_destroy(draw_surf_viewport);
        draw_surf_viewport = NULL;
    }
    if (popup_xdg_popup) {
        xdg_popup_destroy(popup_xdg_popup);
        popup_xdg_popup = NULL;
    }
    if (popup_draw_surf_viewport) {
        wp_viewport_destroy(popup_draw_surf_viewport);
        popup_draw_surf_viewport = NULL;
    }
    if (popup_xdg_surface) {
        xdg_surface_destroy(popup_xdg_surface);
        popup_xdg_surface = NULL;
    }
    if (popup_draw_surf.surf) {
        wl_surface_destroy(popup_draw_surf.surf);
        popup_draw_surf.surf = NULL;
    }

    zwlr_layer_surface_v1_destroy(layer_surface);
    layer_surface = NULL;
    layer_surface_configured = false;
    dms_set_available(0);

    // Cancel pending frame callback before destroying surface
    if (draw_surf.frame_cb) {
        wl_callback_destroy(draw_surf.frame_cb);
        draw_surf.frame_cb = NULL;
    }
    if (popup_draw_surf.frame_cb) {
        wl_callback_destroy(popup_draw_surf.frame_cb);
        popup_draw_surf.frame_cb = NULL;
    }

    wl_surface_destroy(draw_surf.surf);
    draw_surf.attached = false;
    popup_draw_surf.attached = false;
    popup_xdg_surface_configured = false;
    keyboard.last_popup_w = keyboard.last_popup_h = 0;

    hidden = true;
}

void
show()
{
    if (layer_surface) {
        return;
    }

    refresh_available_dimension();
    redimension_keyboard();
    dms_next_probe = 0;

    draw_surf.surf = wl_compositor_create_surface(compositor);
    wl_surface_add_listener(
        draw_surf.surf, &surface_listener, NULL);
    if (wfs_mgr && viewporter) {
        wfs_draw_surf = wp_fractional_scale_manager_v1_get_fractional_scale(
            wfs_mgr, draw_surf.surf);
        wp_fractional_scale_v1_add_listener(
            wfs_draw_surf, &wp_fractional_scale_listener, NULL);
        draw_surf_viewport =
            wp_viewporter_get_viewport(viewporter, draw_surf.surf);
    }

    struct wl_output *current_output_data = NULL;

    layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        layer_shell, draw_surf.surf, current_output_data, layer, namespace);

    anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
    if (!position_saved) {
        left_margin = available_width > keyboard.w ? (available_width - keyboard.w) / 2 : 0;
        bottom_margin = 28;
    }
    left_margin = clamp_margin(left_margin, available_width, keyboard.w);
    bottom_margin = clamp_margin(bottom_margin, available_height, keyboard.h);
    zwlr_layer_surface_v1_set_size(layer_surface, keyboard.w, keyboard.h);
    zwlr_layer_surface_v1_set_anchor(layer_surface, anchor);
    zwlr_layer_surface_v1_set_exclusive_zone(layer_surface, 0);
    set_position();
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer_surface, false);
    zwlr_layer_surface_v1_add_listener(layer_surface, &layer_surface_listener,
                                       NULL);
    wl_surface_commit(draw_surf.surf);
}

void
toggle_visibility()
{
    if (hidden)
        show();
    else
        hide();
}

void
pipewarn()
{
    fprintf(stderr, "wvkbd: cannot pipe data out.\n");
}

static unsigned
parse_appearance_option(const char *option, const char *value, long max)
{
    char *end;
    errno = 0;
    long number = strtol(value, &end, 10);
    if (errno || end == value || *end || number < 0 || number > max) {
        fprintf(stderr, "%s requires an integer from 0 to %ld\n", option, max);
        exit(1);
    }
    return number;
}

void
set_kbd_colors(uint8_t *bgra, char *hex)
{
    // bg, fg, text, high, swipe
    int length = strlen(hex);
    if (length == 6 || length == 8) {
        char subhex[3] = { 0 };
        memcpy(subhex, hex, 2);
        bgra[2] = (int)strtol(subhex, NULL, 16);
        memcpy(subhex, hex + 2, 2);
        bgra[1] = (int)strtol(subhex, NULL, 16);
        memcpy(subhex, hex + 4, 2);
        bgra[0] = (int)strtol(subhex, NULL, 16);
        if (length == 8) {
            memcpy(subhex, hex + 6, 2);
            bgra[3] = (int)strtol(subhex, NULL, 16);
        }
    }
}

void
refresh_available_dimension()
{
    struct wl_surface *surface = wl_compositor_create_surface(compositor);
    struct zwlr_layer_surface_v1 *layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        layer_shell, surface, NULL, layer, namespace);
    zwlr_layer_surface_v1_set_anchor(layer_surface,
                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_add_listener(layer_surface, &initiate_listener, NULL);
    wl_surface_commit(surface);
    wl_display_roundtrip(display);
    zwlr_layer_surface_v1_destroy(layer_surface);
    wl_surface_destroy(surface);
    wl_display_roundtrip(display);
}

int
main(int argc, char **argv)
{
    /* parse command line arguments */
    char *layer_names_list = NULL, *landscape_layer_names_list = NULL;
    char *fc_font_pattern = NULL;
#ifndef RESIZABLE_ANSI
    landscape_height = KBD_PIXEL_LANDSCAPE_HEIGHT;
    normal_height = KBD_PIXEL_HEIGHT;
#else
    keyboard.resizable = true;
#endif

    char *tmp;
    if ((tmp = getenv("WVKBD_LAYERS")))
        layer_names_list = estrdup(tmp);
    if ((tmp = getenv("WVKBD_LANDSCAPE_LAYERS")))
        landscape_layer_names_list = estrdup(tmp);
    if ((tmp = getenv("WVKBD_HEIGHT")))
        normal_height = atoi(tmp);
    if ((tmp = getenv("WVKBD_LANDSCAPE_HEIGHT")))
        landscape_height = atoi(tmp);

    /* keyboard settings */
    keyboard.layers = (enum layout_id *)&layers;
    keyboard.landscape_layers = (enum layout_id *)&landscape_layers;
    keyboard.schemes = schemes;
    for (size_t i = 0; i < countof(schemes); i++)
        schemes[i].bg.bgra[3] = DEFAULT_BG_ALPHA;
    keyboard.landscape = true;
    keyboard.layer_index = 0;
    keyboard.preferred_scale = 1;
    keyboard.preferred_fractional_scale = 0;
    keyboard.exclusive = true;
    keyboard.corner_radius = DEFAULT_CORNER_RADIUS;
    keyboard.show_popup = true;
    keyboard.show_highlight = true;

    uint8_t alpha = 0;
    bool alpha_defined = false;

    int i;
    for (i = 1; argv[i]; i++) {
        if ((!strcmp(argv[i], "-v")) || (!strcmp(argv[i], "--version"))) {
            printf("wvkbd-%s\n", VERSION);
            exit(0);
        } else if ((!strcmp(argv[i], "-h")) || (!strcmp(argv[i], "--help"))) {
            usage(argv[0]);
            exit(0);
        } else if (!strcmp(argv[i], "-l")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            if (layer_names_list)
                free(layer_names_list);
            layer_names_list = estrdup(argv[++i]);
        } else if ((!strcmp(argv[i], "-landscape-layers")) ||
                   (!strcmp(argv[i], "--landscape-layers"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            if (landscape_layer_names_list)
                free(landscape_layer_names_list);
            landscape_layer_names_list = estrdup(argv[++i]);
        } else if ((!strcmp(argv[i], "-bg")) || (!strcmp(argv[i], "--bg"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].bg.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-alpha")) ||
                   (!strcmp(argv[i], "--alpha"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            alpha = atoi(argv[++i]);
            alpha_defined = true;
        } else if (!strcmp(argv[i], "--bg-alpha")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            bg_alpha = parse_appearance_option("--bg-alpha", argv[++i], 255);
            bg_alpha_defined = true;
        } else if ((!strcmp(argv[i], "-fg")) || (!strcmp(argv[i], "--fg"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].fg.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-fg-sp")) ||
                   (!strcmp(argv[i], "--fg-sp"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[1].fg.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-press")) ||
                   (!strcmp(argv[i], "--press"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].high.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-press-sp")) ||
                   (!strcmp(argv[i], "--press-sp"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[1].high.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-swipe")) ||
                   (!strcmp(argv[i], "--swipe"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].swipe.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-swipe-sp")) ||
                   (!strcmp(argv[i], "--swipe-sp"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[1].swipe.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-text")) ||
                   (!strcmp(argv[i], "--text"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].text.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-text-sp")) ||
                   (!strcmp(argv[i], "--text-sp"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[1].text.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-text-press")) ||
                   (!strcmp(argv[i], "--text-press"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].text_press.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-text-press-sp")) ||
                   (!strcmp(argv[i], "--text-press-sp"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[1].text_press.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-text-swipe")) ||
                   (!strcmp(argv[i], "--text-swipe"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[0].text_swipe.bgra, argv[++i]);
        } else if ((!strcmp(argv[i], "-text-swipe-sp")) ||
                   (!strcmp(argv[i], "--text-swipe-sp"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            set_kbd_colors(keyboard.schemes[1].text_swipe.bgra, argv[++i]);
        } else if (!strcmp(argv[i], "-H")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            normal_height = parse_appearance_option("-H", argv[++i], INT32_MAX);
            if (!normal_height) die("-H must be positive\n");
        } else if (!strcmp(argv[i], "-L")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            landscape_height = parse_appearance_option("-L", argv[++i], INT32_MAX);
            if (!landscape_height) die("-L must be positive\n");
        } else if (!strcmp(argv[i], "--height")) {
            if (i >= argc - 1) die("--height requires a value\n");
            normal_height = landscape_height = parse_appearance_option("--height", argv[++i], INT32_MAX);
            if (!normal_height) die("--height must be positive\n");
#ifdef RESIZABLE_ANSI
        } else if (!strcmp(argv[i], "--key-aspect")) {
            if (i >= argc - 1) die("--key-aspect requires a value\n");
            char *end;
            key_aspect = strtod(argv[++i], &end);
            if (end == argv[i] || *end || !(key_aspect >= 0.5 && key_aspect <= 2.0))
                die("--key-aspect requires a number from 0.5 to 2.0\n");
            aspect_defined = true;
        } else if (!strcmp(argv[i], "--min-key")) {
            if (i >= argc - 1) die("--min-key requires a value\n");
            min_key = parse_appearance_option("--min-key", argv[++i], LARGEST_MIN_KEY_SIZE);
            if (min_key < SMALLEST_MIN_KEY_SIZE)
                die("--min-key must be at least %d\n", SMALLEST_MIN_KEY_SIZE);
            min_key_defined = true;
        } else if (!strcmp(argv[i], "--min-scale")) {
            if (i >= argc - 1) die("--min-scale requires a value\n");
            char *end;
            const char *value = argv[++i];
            double scale = strtod(value, &end);
            if (end == value || *end || !(scale >= 0.0 && scale <= 1.0))
                die("--min-scale requires a number from 0 to 1\n");
            min_unit_height = (uint32_t)ceil(scale * (KBD_PIXEL_HEIGHT / ANSI_ROWS));
#endif
        } else if (!strcmp(argv[i], "-R")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            rounding = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-D")) {
            keyboard.debug = true;
        } else if ((!strcmp(argv[i], "-fn")) || (!strcmp(argv[i], "--fn"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            fc_font_pattern = estrdup(argv[++i]);
        } else if (!strcmp(argv[i], "-o")) {
            keyboard.print = true;
        } else if (!strcmp(argv[i], "-O")) {
            keyboard.print_intersect = true;
        } else if ((!strcmp(argv[i], "-hidden")) ||
                   (!strcmp(argv[i], "--hidden"))) {
            hidden = true;
        } else if ((!strcmp(argv[i], "-no-popup")) ||
                   (!strcmp(argv[i], "--no-popup"))) {
            keyboard.show_popup = false;
        } else if ((!strcmp(argv[i], "-no-highlight")) ||
                   (!strcmp(argv[i], "--no-highlight"))) {
            keyboard.show_highlight = false;
        } else if ((!strcmp(argv[i], "-no-feedback")) ||
                   (!strcmp(argv[i], "--no-feedback"))) {
            keyboard.show_popup = false;
            keyboard.show_highlight = false;
        } else if ((!strcmp(argv[i], "-list-layers")) ||
                   (!strcmp(argv[i], "--list-layers"))) {
            list_layers();
            exit(0);
        } else if ((!strcmp(argv[i], "-non-exclusive")) || (!strcmp(argv[i], "--non-exclusive"))) {
            keyboard.exclusive = false;
        } else if ((!strcmp(argv[i], "-auto")) ||
                   (!strcmp(argv[i], "--auto"))) {
            im_auto = true;
        } else if ((!strcmp(argv[i], "-wayland-layer")) ||
                   (!strcmp(argv[i], "--wayland-layer"))) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            ++i;

            if (!strcmp(argv[i], "background")) {
                layer = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
            } else if (!strcmp(argv[i], "bottom")) {
                layer = ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
            } else if (!strcmp(argv[i], "top")) {
                layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
            } else if (!strcmp(argv[i], "overlay")) {
                layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
            } else {
                usage(argv[0]);
                exit(1);
            }
        } else if (!strcmp(argv[i], "--dock")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            i++;
            if (!strcmp(argv[i], "left")) {
                dock_mode = DOCK_LEFT;
                if (width_ratio == 1.0) width_ratio = 0.68;
            } else if (!strcmp(argv[i], "right")) {
                dock_mode = DOCK_RIGHT;
                if (width_ratio == 1.0) width_ratio = 0.68;
            } else {
                dock_mode = DOCK_FULL;
                width_ratio = 1.0;
            }
        } else if (!strcmp(argv[i], "--no-dms-button")) {
            dms_disabled = true;
        } else if (!strcmp(argv[i], "--dragbar-height")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            dragbar_height = parse_appearance_option("--dragbar-height", argv[++i], INT32_MAX);
            if (dragbar_height < MIN_DRAG_HANDLE_HEIGHT) {
                fprintf(stderr, "--dragbar-height must be at least %d\n", MIN_DRAG_HANDLE_HEIGHT);
                exit(1);
            }
        } else if (!strcmp(argv[i], "--corner-radius")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            corner_radius = parse_appearance_option("--corner-radius", argv[++i], INT32_MAX);
        } else if (!strcmp(argv[i], "--width")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            custom_width = parse_appearance_option("--width", argv[++i], INT32_MAX);
            if (!custom_width) die("--width must be positive\n");
        } else if (!strcmp(argv[i], "--ratio")) {
            if (i >= argc - 1) {
                usage(argv[0]);
                exit(1);
            }
            width_ratio = atof(argv[++i]);
            if (width_ratio < 0.3) width_ratio = 0.3;
            if (width_ratio > 1.0) width_ratio = 1.0;
        } else {
            fprintf(stderr, "Invalid argument: %s\n", argv[i]);
            usage(argv[0]);
            exit(1);
        }
    }

    if (corner_radius >= 0) {
        keyboard.corner_radius = corner_radius;
    } else if (dock_mode != DOCK_FULL) {
        keyboard.corner_radius = 16;
    }

    if (alpha_defined) {
        keyboard.schemes[0].bg.bgra[3] = bg_alpha_defined ? bg_alpha : alpha;
        keyboard.schemes[0].fg.bgra[3] = alpha;
        keyboard.schemes[0].high.bgra[3] = alpha;
        keyboard.schemes[1].bg.bgra[3] = bg_alpha_defined ? bg_alpha : alpha;
        keyboard.schemes[1].fg.bgra[3] = alpha;
        keyboard.schemes[1].high.bgra[3] = alpha;
    } else if (bg_alpha_defined) {
        keyboard.schemes[0].bg.bgra[3] = bg_alpha;
        keyboard.schemes[1].bg.bgra[3] = bg_alpha;
    }

    if (fc_font_pattern) {
        for (i = 0; i < countof(schemes); i++)
            schemes[i].font = fc_font_pattern;
    }

    if (rounding != DEFAULT_ROUNDING) {
        for (i = 0; i < countof(schemes); i++)
            schemes[i].rounding = rounding;
    }

    lock_instance();
    display = wl_display_connect(NULL);
    if (display == NULL) {
        die("Failed to create display\n");
    }

    draw_surf.ctx = &draw_ctx;
    draw_surf.back_buffer = &draw_surf_back_buffer;
    draw_surf.display_buffer = &draw_surf_display_buffer;
    popup_draw_surf.ctx = &draw_ctx;
    popup_draw_surf.back_buffer = &popup_draw_surf_back_buffer;
    popup_draw_surf.display_buffer = &popup_draw_surf_display_buffer;
    keyboard.surf = &draw_surf;
    keyboard.popup_surf = &popup_draw_surf;

    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    wl_display_roundtrip(display);

    if (compositor == NULL) {
        die("wl_compositor not available\n");
    }
    if (draw_ctx.shm == NULL) {
        die("wl_shm not available\n");
    }
    if (layer_shell == NULL) {
        die("layer_shell not available\n");
    }
    if (wm_base == NULL) {
        die("wm_base not available\n");
    }
    if (vkbd_mgr == NULL) {
        die("virtual_keyboard_manager not available\n");
    }

    // A second round-trip to receive wl_outputs events
    wl_display_roundtrip(display);

    empty_region = wl_compositor_create_region(compositor);
    popup_xdg_positioner = xdg_wm_base_create_positioner(wm_base);

    keyboard.vkbd =
        zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(vkbd_mgr, seat);
    if (keyboard.vkbd == NULL) {
        die("failed to init virtual keyboard_manager\n");
    }
    #ifdef SHIFT_SPACE_IS_TAB
    keyboard.shift_space_is_tab = true;
    #else
    keyboard.shift_space_is_tab = false;
    #endif

    kbd_init(&keyboard, (struct layout *)&layouts, layer_names_list,
             landscape_layer_names_list);

    if (im_mgr != NULL) {
        struct zwp_input_method_v2 *input_method =
            zwp_input_method_manager_v2_get_input_method(im_mgr, seat);
        zwp_input_method_v2_add_listener(input_method, &input_method_listener, NULL);
    }

    for (i = 0; i < countof(schemes); i++) {
        schemes[i].font_description =
            pango_font_description_from_string(schemes[i].font);
    }

    load_position();
    load_size();
    if (!hidden)
        show();

    struct pollfd fds[2];
    int WAYLAND_FD = 0;
    int SIGNAL_FD = 1;
    fds[WAYLAND_FD].events = POLLIN;
    fds[SIGNAL_FD].events = POLLIN;

    fds[WAYLAND_FD].fd = wl_display_get_fd(display);
    if (fds[WAYLAND_FD].fd == -1) {
        die("Failed to get wayland_fd: %d\n", errno);
    }

    sigset_t signal_mask;
    sigemptyset(&signal_mask);
    sigaddset(&signal_mask, SIGUSR1);
    sigaddset(&signal_mask, SIGUSR2);
    sigaddset(&signal_mask, SIGRTMIN);
    sigaddset(&signal_mask, SIGPIPE);
    if (sigprocmask(SIG_BLOCK, &signal_mask, NULL) == -1) {
        die("Failed to disable handled signals: %d\n", errno);
    }

    fds[SIGNAL_FD].fd = signalfd(-1, &signal_mask, SFD_CLOEXEC);
    if (fds[SIGNAL_FD].fd == -1) {
        die("Failed to get signalfd: %d\n", errno);
    }

    while (run_display && !keyboard.dismiss) {
        int timeout = dms_update();
        wl_display_flush(display);
        poll(fds, 2, timeout);

        if (fds[WAYLAND_FD].revents & POLLIN)
            wl_display_dispatch(display);
        if (layer_surface && (gesture_dirty ? !gesture_frame : gesture_done))
            update_gesture();
        if (fds[WAYLAND_FD].revents & POLLERR) {
            die("Exceptional condition on wayland socket.\n");
        }
        if (fds[WAYLAND_FD].revents & POLLHUP) {
            die("Wayland socket has been disconnected.\n");
        }

        if (fds[SIGNAL_FD].revents & POLLIN) {
            struct signalfd_siginfo si;

            if (read(fds[SIGNAL_FD].fd, &si, sizeof(si)) != sizeof(si))
                fprintf(stderr, "Signal read error: %d", errno);
            else if (si.ssi_signo == SIGUSR1)
                hide();
            else if (si.ssi_signo == SIGUSR2)
                show();
            else if (si.ssi_signo == SIGRTMIN)
                toggle_visibility();
            else if (si.ssi_signo == SIGPIPE)
                pipewarn();
        }
    }

    if (keyboard.dismiss) {
        hide();
        kbd_clear_modifiers(&keyboard, monotime() + keyboard.last_press_offset);
        wl_display_flush(display);
    }

    if (fc_font_pattern) {
        free((void *)fc_font_pattern);
        for (i = 0; i < countof(schemes); i++)
            schemes[i].font = NULL;
    }

    free(position_path);
    g_free(size_path);
    if (dms_child) {
        kill(dms_child, SIGKILL);
        while (waitpid(dms_child, NULL, 0) == -1 && errno == EINTR) {}
        close(dms_output);
    }
    return 0;
}
