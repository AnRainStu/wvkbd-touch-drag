#include "proto/virtual-keyboard-unstable-v1-client-protocol.h"
#include <linux/input-event-codes.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/mman.h>
#include <ctype.h>
#include <time.h>
#include "keyboard.h"
#include <linux/input-event-codes.h>

#include "drw.h"
#include "drag.h"
#include "os-compatibility.h"

#define MAX_LAYERS 25

/* lazy die macro */
#define die(...)                                                               \
    fprintf(stderr, __VA_ARGS__);                                              \
    exit(1)

#ifndef KEYMAP
#error "make sure to define KEYMAP"
#endif
#include KEYMAP

void
kbd_switch_layout(struct kbd *kb, struct layout *l, size_t layer_index)
{
    kb->prevlayout = kb->layout;
    if ((kb->layer_index != kb->last_abc_index) && (kb->layout->abc)) {
        kb->last_abc_layout = kb->layout;
        kb->last_abc_index = kb->layer_index;
    }
    kb->layer_index = layer_index;
    kb->layout = l;
    if (kb->debug)
        fprintf(stderr, "Switching to layout %s, layer_index %ld\n",
                kb->layout->name, layer_index);
    if (!l->keymap_name)
        fprintf(stderr, "Layout has no keymap!"); // sanity check
    if ((!kb->prevlayout) ||
        (strcmp(kb->prevlayout->keymap_name, kb->layout->keymap_name) != 0)) {
        fprintf(stderr, "Switching to keymap %s\n", kb->layout->keymap_name);
        create_and_upload_keymap(kb, kb->layout->keymap_name, 0);
    }
    kbd_draw_layout(kb);
}

void
kbd_next_layer(struct kbd *kb, struct key *k, bool invert)
{
    size_t layer_index = kb->layer_index;
    if ((kb->mods & Ctrl) || (kb->mods & Alt) || (kb->mods & AltGr) ||
        ((bool)kb->compose)) {
        // with modifiers ctrl/alt/altgr: switch to the first layer
        layer_index = 0;
        kbd_clear_modifiers(kb, monotime() + kb->last_press_offset);
    } else if ((kb->mods & Shift) || (kb->mods & CapsLock) || (invert)) {
        // with modifiers shift/capslock or invert set: switch to the previous
        // layout in the layer sequence
        if (layer_index > 0) {
            layer_index--;
        } else {
            size_t layercount = 0;
            for (size_t i = 0; layercount == 0; i++) {
                if (kb->landscape) {
                    if (kb->landscape_layers[i] == NumLayouts)
                        layercount = i;
                } else {
                    if (kb->layers[i] == NumLayouts)
                        layercount = i;
                }
            }
            layer_index = layercount - 1;
        }
        if (!invert && (kb->mods & Shift))
            kbd_clear_modifiers(kb, monotime() + kb->last_press_offset);
    } else {
        // normal behaviour: switch to the next layout in the layer sequence
        layer_index++;
    }
    size_t layercount = 0;
    for (size_t i = 0; layercount == 0; i++) {
        if (kb->landscape) {
            if (kb->landscape_layers[i] == NumLayouts)
                layercount = i;
        } else {
            if (kb->layers[i] == NumLayouts)
                layercount = i;
        }
    }
    if (layer_index >= layercount) {
        if (kb->debug)
            fprintf(stderr, "wrapping layer_index back to start\n");
        layer_index = 0;
    }
    enum layout_id layer;
    if (kb->landscape) {
        layer = kb->landscape_layers[layer_index];
    } else {
        layer = kb->layers[layer_index];
    }
    if (((bool)kb->compose) && (k)) {
        kb->compose = 0;
        kbd_draw_key(kb, k, Unpress);
    }
    kbd_switch_layout(kb, &kb->layouts[layer], layer_index);
}

uint8_t
kbd_get_rows(struct layout *l)
{
    uint8_t rows = 0;
    struct key *k = l->keys;
    while (k->type != Last) {
        if (k->type == EndRow) {
            rows++;
        }
        k++;
    }
    return rows + 1;
}

enum layout_id *
kbd_init_layers(char *layer_names_list)
{
    enum layout_id *layers;
    uint8_t numlayers = 0;
    bool found;
    char *s;
    int i;

    layers = malloc(MAX_LAYERS * sizeof(enum layout_id));
    s = strtok(layer_names_list, ",");
    while (s != NULL) {
        if (numlayers + 1 == MAX_LAYERS) {
            fprintf(stderr, "too many layers specified");
            exit(3);
        }
        found = false;
        for (i = 0; i < NumLayouts - 1; i++) {
            if (layouts[i].name && strcmp(layouts[i].name, s) == 0) {
                fprintf(stderr, "layer #%d = %s\n", numlayers + 1, s);
                layers[numlayers++] = i;
                found = true;
                break;
            }
        }
        if (!found) {
            fprintf(stderr, "No such layer: %s\n", s);
            exit(3);
        }
        s = strtok(NULL, ",");
    }
    layers[numlayers] = NumLayouts; // mark the end of the sequence
    if (numlayers == 0) {
        fprintf(stderr, "No layers defined\n");
        exit(3);
    }

    return layers;
}

void
kbd_init(struct kbd *kb, struct layout *layouts, char *layer_names_list,
         char *landscape_layer_names_list)
{
    int i;

    fprintf(stderr, "Initializing keyboard\n");

    kb->layouts = layouts;

    for (i = 0; i < NumLayouts - 1; i++)
        ;
    fprintf(stderr, "Found %d layouts\n", i);

    kb->layer_index = 0;
    kb->last_abc_index = 0;

    if (layer_names_list)
        kb->layers = kbd_init_layers(layer_names_list);
    if (landscape_layer_names_list)
        kb->landscape_layers = kbd_init_layers(landscape_layer_names_list);

    i = 0;
    enum layout_id lid = kb->layers[0];
    while (lid != NumLayouts) {
        lid = kb->layers[++i];
    }
    fprintf(stderr, "Found %d layers\n", i);

    enum layout_id layer;
    if (kb->landscape) {
        layer = kb->landscape_layers[kb->layer_index];
    } else {
        layer = kb->layers[kb->layer_index];
    }

    kb->layout = &kb->layouts[layer];
    kb->last_abc_layout = &kb->layouts[layer];

    /* upload keymap */
    create_and_upload_keymap(kb, kb->layout->keymap_name, 0);
}

void
kbd_init_layout(struct layout *l, uint32_t width, uint32_t height, uint32_t top)
{
    uint32_t x = 0, y = top;
    uint8_t rows = kbd_get_rows(l);

    l->keyheight = height / rows;

    struct key *k = l->keys;
    double rowlength = kbd_get_row_length(k);
    double rowwidth = 0.0;
    while (k->type != Last) {
        if (k->type == EndRow) {
            y += l->keyheight;
            x = 0;
            rowwidth = 0.0;
            rowlength = kbd_get_row_length(k + 1);
        } else if (k->width > 0) {
            k->x = x;
            k->y = y;
            k->w = ((double)width / rowlength) * k->width;
            x += k->w;
            rowwidth += k->width;
            if (x < (rowwidth / rowlength) * (double)width) {
                k->w++;
                x++;
            }
        }
        k->h = l->keyheight;
        k++;
    }
}

double
kbd_get_row_length(struct key *k)
{
    double l = 0.0;
    while ((k->type != Last) && (k->type != EndRow)) {
        l += k->width;
        k++;
    }
    return l;
}

static uint32_t
hide_button_width(const struct kbd *kb)
{
    return MIN(kb->w / (kb->resizable ? 3 : 2), kb->handle_height);
}

static uint32_t
drag_area_width(const struct kbd *kb)
{
    return kb->w - hide_button_width(kb) * (kb->resizable ? 2 : 1);
}

static uint32_t
dms_button_width(const struct kbd *kb)
{
    uint32_t width = MIN(kb->handle_height, DRAG_HANDLE_HEIGHT);
    return kb->dms_available && drag_area_width(kb) >= width + MIN_DRAG_HANDLE_HEIGHT
        ? width : 0;
}

bool
kbd_on_hide_button(const struct kbd *kb, uint32_t x, uint32_t y)
{
    return y < kb->handle_height && x < kb->w && x >= kb->w - hide_button_width(kb);
}

bool
kbd_on_resize_handle(const struct kbd *kb, uint32_t x, uint32_t y)
{
    return kb->resizable && y < kb->handle_height &&
        x >= drag_area_width(kb) && x < kb->w - hide_button_width(kb);
}

bool
kbd_on_dms_button(const struct kbd *kb, uint32_t x, uint32_t y)
{
    uint32_t right = drag_area_width(kb);
    return y < kb->handle_height && x < right && x >= right - dms_button_width(kb);
}

struct key *
kbd_get_key(struct kbd *kb, uint32_t x, uint32_t y)
{
    struct layout *l = kb->layout;
    struct key *k = l->keys;
    if (kb->debug)
        fprintf(stderr, "get key: +%d+%d\n", x, y);
    while (k->type != Last) {
        if ((k->type != EndRow) && (k->type != Pad) && (k->type != Pad) &&
            (x >= k->x) && (y >= k->y) && (x < k->x + k->w) &&
            (y < k->y + k->h)) {
            return k;
        }
        k++;
    }
    return NULL;
}

size_t
kbd_get_layer_index(struct kbd *kb, struct layout *l)
{
    for (size_t i = 0; i < NumLayouts - 1; i++) {
        if (l == &kb->layouts[i]) {
            return i;
        }
    }
    return 0;
}

void
zwp_virtual_keyboard_v1_key_mods(struct kbd *kb, uint32_t time, uint32_t mods, enum wl_keyboard_key_state state)
{
    struct zwp_virtual_keyboard_v1 *vkbd = kb->vkbd;
    if ((mods & Shift) == Shift) {
        zwp_virtual_keyboard_v1_key(vkbd, time, kb->shift_keycode ? kb->shift_keycode : KEY_LEFTSHIFT, state);
        if (state == WL_KEYBOARD_KEY_STATE_RELEASED)
            kb->shift_keycode = 0;
    }
    if ((mods & CapsLock) == CapsLock)
        zwp_virtual_keyboard_v1_key(vkbd, time, KEY_CAPSLOCK, state);
    if ((mods & Ctrl) == Ctrl) {
        zwp_virtual_keyboard_v1_key(vkbd, time, kb->ctrl_keycode ? kb->ctrl_keycode : KEY_LEFTCTRL, state);
        if (state == WL_KEYBOARD_KEY_STATE_RELEASED)
            kb->ctrl_keycode = 0;
    }
    if ((mods & Alt) == Alt)
        zwp_virtual_keyboard_v1_key(vkbd, time, KEY_LEFTALT, state);
    if ((mods & Super) == Super)
        zwp_virtual_keyboard_v1_key(vkbd, time, KEY_LEFTMETA, state);
    if ((mods & AltGr) == AltGr)
        zwp_virtual_keyboard_v1_key(vkbd, time, KEY_RIGHTALT, state);
}

void
kbd_clear_modifiers(struct kbd *kb, uint32_t time)
{
    zwp_virtual_keyboard_v1_key_mods(kb, time, kb->mods, WL_KEYBOARD_KEY_STATE_RELEASED);
    zwp_virtual_keyboard_v1_modifiers(kb->vkbd, 0, 0, 0, 0);
    kb->mods = 0;
}

void
kbd_unpress_key(struct kbd *kb, uint32_t time)
{
    bool unlatch_shift, unlatch_ctrl, unlatch_alt, unlatch_super, unlatch_altgr, unlatch_tab;
    unlatch_shift = unlatch_ctrl = unlatch_alt = unlatch_super = unlatch_altgr = unlatch_tab = false;
    if (kb->last_press) {
        uint32_t forced_mods = kb->last_press->type == Code ? kb->last_press->code_mod : 0;
        uint32_t added_mods = forced_mods & ~kb->mods;
        unlatch_shift = (kb->mods & Shift) == Shift;
        unlatch_ctrl = (kb->mods & Ctrl) == Ctrl;
        unlatch_alt = (kb->mods & Alt) == Alt;
        unlatch_super = (kb->mods & Super) == Super;
        unlatch_altgr = (kb->mods & AltGr) == AltGr;

        if (kb->last_press->type == Copy) {
            if (kb->debug) fprintf(stderr, "release copy key (unlatch_shift=%d, mods=%d)\n", unlatch_shift, kb->mods);
            zwp_virtual_keyboard_v1_key(kb->vkbd, time, 127, // COMP key
                                        WL_KEYBOARD_KEY_STATE_RELEASED);
        } else {
            if (kb->debug) fprintf(stderr, "release key %d", kb->last_press->code);
            if ((kb->shift_space_is_tab) && (kb->last_press->code == KEY_SPACE) && (unlatch_shift)) {
                // shift + space is tab
                unlatch_shift = false;
                unlatch_tab = true;
                kb->mods ^= Shift;
                zwp_virtual_keyboard_v1_key(kb->vkbd, time, KEY_TAB,
                                            WL_KEYBOARD_KEY_STATE_RELEASED);
            } else {
                zwp_virtual_keyboard_v1_key(kb->vkbd, time,
                                            unlatch_shift && kb->last_press->shift_code ?
                                            kb->last_press->shift_code : kb->last_press->code,
                                            WL_KEYBOARD_KEY_STATE_RELEASED);
            }
        }

        if (unlatch_shift) {
            if (kb->debug) fprintf(stderr, "unlatch shift");
            kb->mods ^= Shift;
            zwp_virtual_keyboard_v1_key_mods(kb, time, Shift, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        if (unlatch_ctrl) {
            kb->mods ^= Ctrl;
            zwp_virtual_keyboard_v1_key_mods(kb, time, Ctrl, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        if (unlatch_alt) {
            kb->mods ^= Alt;
            zwp_virtual_keyboard_v1_key_mods(kb, time, Alt, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        if (unlatch_super) {
            kb->mods ^= Super;
            zwp_virtual_keyboard_v1_key_mods(kb, time, Super, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        if (unlatch_altgr) {
            kb->mods ^= AltGr;
            zwp_virtual_keyboard_v1_key_mods(kb, time, AltGr, WL_KEYBOARD_KEY_STATE_RELEASED);
        }

        if (added_mods)
            zwp_virtual_keyboard_v1_key_mods(kb, time, added_mods,
                                             WL_KEYBOARD_KEY_STATE_RELEASED);
        if (forced_mods || unlatch_shift || unlatch_ctrl || unlatch_alt ||
            unlatch_super || unlatch_altgr || unlatch_tab) {
            zwp_virtual_keyboard_v1_modifiers(kb->vkbd, kb->mods, 0, 0, 0);
        }

        if (kb->compose >= 2) {
            kb->compose = 0;
            kbd_switch_layout(kb, kb->last_abc_layout, kb->last_abc_index);
        } else if (unlatch_shift||unlatch_ctrl||unlatch_alt||unlatch_super||unlatch_altgr||unlatch_tab) {
            kbd_draw_layout(kb);
        } else {
            kbd_draw_key(kb, kb->last_press, Unpress);
        }

        kb->last_press = NULL;
    }
}

void
kbd_release_key(struct kbd *kb, uint32_t time)
{
    kbd_unpress_key(kb, time);
    if (kb->print_intersect && kb->last_swipe) {
        printf("\n");
        // Important so autocompleted words get typed in time
        fflush(stdout);
        kbd_draw_layout(kb);
        kb->last_swipe = NULL;
    }

    kbd_clear_last_popup(kb);
}

void
kbd_motion_key(struct kbd *kb, uint32_t time, uint32_t x, uint32_t y)
{
    struct key *intersect_key;
    intersect_key = kbd_get_key(kb, x, y);

    // Ignore keyboard motion until a new key is reached.
    if (kb->last_press == intersect_key) {
        return;
    }

    // Output intersecting keys
    // (for external 'swiping'-based accelerators).
    if (kb->print_intersect) {
        if (kb->last_press) {
            kbd_unpress_key(kb, time);
            // Redraw last press as a swipe.
            kbd_draw_key(kb, kb->last_swipe, Swipe);
        }

        if (intersect_key && (!kb->last_swipe ||
                              intersect_key->label != kb->last_swipe->label)) {
            kbd_print_key_stdout(kb, intersect_key);
            kb->last_swipe = intersect_key;
            kbd_draw_key(kb, kb->last_swipe, Swipe);
        }
    } else {
        kbd_unpress_key(kb, time);
    }

    kbd_clear_last_popup(kb);
}

void
kbd_press_key(struct kbd *kb, struct key *k, uint32_t time)
{
    if (k->type == Dismiss) {
        kb->dismiss = true;
        return;
    }
    if ((kb->compose == 1) && (k->type != Compose) && (k->type != Mod)) {
        if ((k->type == NextLayer) || (k->type == BackLayer) ||
            ((k->type == Code) && (k->code == KEY_SPACE))) {
            kb->compose = 0;
            if (kb->debug)
                fprintf(stderr, "showing layout index\n");
            kbd_switch_layout(kb, &kb->layouts[Index], 0);
            return;
        } else if (k->layout) {
            kb->compose++;
            if (kb->debug)
                fprintf(stderr, "showing compose %d\n", kb->compose);
            kbd_switch_layout(kb, k->layout,
                              kbd_get_layer_index(kb, k->layout));
            return;
        } else {
            return;
        }
    }

    switch (k->type) {
    case Code:
        if (k->code_mod) {
            zwp_virtual_keyboard_v1_key_mods(kb, time, k->code_mod & ~kb->mods,
                                             WL_KEYBOARD_KEY_STATE_PRESSED);
            if (k->reset_mod) {
                zwp_virtual_keyboard_v1_modifiers(kb->vkbd, k->code_mod, 0, 0,
                                                  0);
            } else {
                zwp_virtual_keyboard_v1_modifiers(
                    kb->vkbd, kb->mods ^ k->code_mod, 0, 0, 0);
            }
        } else {
            zwp_virtual_keyboard_v1_modifiers(kb->vkbd, kb->mods, 0, 0, 0);
        }
        kb->last_swipe = kb->last_press = k;
        kb->last_press_offset = time - monotime();
        kbd_draw_key(kb, k, Press);
        if ((kb->shift_space_is_tab) && (k->code == KEY_SPACE) && (kb->mods & Shift)) {
            // shift space is tab
            zwp_virtual_keyboard_v1_key_mods(kb, time, Shift, WL_KEYBOARD_KEY_STATE_RELEASED);
            zwp_virtual_keyboard_v1_modifiers(kb->vkbd, kb->mods ^ Shift, 0, 0, 0);
            zwp_virtual_keyboard_v1_key(kb->vkbd, time, KEY_TAB,
                                        WL_KEYBOARD_KEY_STATE_PRESSED);
        } else {
            zwp_virtual_keyboard_v1_key(kb->vkbd, time, (kb->mods & Shift) && k->shift_code ?
                                        k->shift_code : k->code,
                                        WL_KEYBOARD_KEY_STATE_PRESSED);
        }
        if (kb->print || kb->print_intersect)
            kbd_print_key_stdout(kb, k);
        if (kb->compose) {
            if (kb->debug)
                fprintf(stderr, "pressing composed key\n");
            kb->compose++;
        }
        break;
    case Mod:
        kb->mods ^= k->code;
        if (kb->mods & k->code) {
            if (kb->debug)
                fprintf(stderr, "mod pressed\n");
            if (k->code == Shift)
                kb->shift_keycode = k->shift_code;
            if (k->code == Ctrl)
                kb->ctrl_keycode = k->shift_code;
            zwp_virtual_keyboard_v1_key_mods(kb, time, k->code, WL_KEYBOARD_KEY_STATE_PRESSED);
        } else {
            if (kb->debug)
                fprintf(stderr, "mod released\n");
            zwp_virtual_keyboard_v1_key_mods(kb, time, k->code, WL_KEYBOARD_KEY_STATE_RELEASED);
        }
        if ((k->code == Shift) || (k->code == CapsLock)) {
            kbd_draw_layout(kb);
        } else {
            if (kb->mods & k->code) {
                kbd_draw_key(kb, k, Press);
            } else {
                kbd_draw_key(kb, k, Unpress);
            }
        }
        zwp_virtual_keyboard_v1_modifiers(kb->vkbd, kb->mods, 0, 0, 0);
        break;
    case Layout:
        // switch to the layout determined by the key
        kbd_switch_layout(kb, k->layout, kbd_get_layer_index(kb, k->layout));
        // reset previous layout to default/first so we don't get any weird
        // cycles
        kb->last_abc_index = 0;
        if (kb->landscape) {
            kb->last_abc_layout = &kb->layouts[kb->landscape_layers[0]];
        } else {
            kb->last_abc_layout = &kb->layouts[kb->layers[0]];
        }
        break;
    case Compose:
        // switch to the associated layout determined by the *next* keypress
        if (kb->compose == 0) {
            kb->compose = 1;
        } else {
            kb->compose = 0;
        }
        if ((bool)kb->compose) {
            kbd_draw_key(kb, k, Press);
        } else {
            kbd_draw_key(kb, k, Unpress);
        }
        break;
    case NextLayer: //(also handles previous layer when shift modifier is on, or
                    //"first layer" with other modifiers)
        kbd_next_layer(kb, k, false);
        break;
    case BackLayer: // triggered when "Abc" keys are pressed
        // switch to the last active alphabetical layout
        if (kb->last_abc_layout) {
            kb->compose = 0;
            kbd_switch_layout(kb, kb->last_abc_layout, kb->last_abc_index);
            // reset previous layout to default/first so we don't get any weird
            // cycles
            kb->last_abc_index = 0;
            if (kb->landscape) {
                kb->last_abc_layout = &kb->layouts[kb->landscape_layers[0]];
            } else {
                kb->last_abc_layout = &kb->layouts[kb->layers[0]];
            }
        }
        break;
    case Copy:
        // copy code as unicode chr by setting a temporary keymap
        kb->last_swipe = kb->last_press = k;
        kb->last_press_offset = time - monotime();
        kbd_draw_key(kb, k, Press);
        if (kb->mods & Shift) {
            if (kb->debug)
                    fprintf(stderr, "Pressing copy key (with shift)\n");
            create_and_upload_keymap(kb, kb->layout->keymap_name, k->code_mod);
        } else {
            if (kb->debug)
                    fprintf(stderr, "Pressing copy key\n");
            create_and_upload_keymap(kb, kb->layout->keymap_name, k->code);
        }
        zwp_virtual_keyboard_v1_modifiers(kb->vkbd, kb->mods, 0, 0, 0);
        zwp_virtual_keyboard_v1_key(kb->vkbd, time, 127, // COMP key
                                    WL_KEYBOARD_KEY_STATE_PRESSED);
        if (kb->print || kb->print_intersect)
            kbd_print_key_stdout(kb, k);
        break;
    default:
        break;
    }
}

void
kbd_print_key_stdout(struct kbd *kb, struct key *k)
{
    /* Printed keys may slightly differ from the actual output
     * we generally print what is on the key LABEL and only support the normal
     * and shift layers. Other modifiers produce no output (Ctrl,Alt).
     * If a label has more than one character,
     * only the first character is printed,
     * because downpipe programs otherwise have no way of differentiating a swipe
     * from a single keypress.
     * */

    bool handled = true;
    if (k->type == Code) {
        switch (k->code) {
        case KEY_SPACE:
            printf(" ");
            break;
        case KEY_ENTER:
            printf("\n");
            break;
        case KEY_BACKSPACE:
            printf("\b");
            break;
        case KEY_TAB:
            printf("\t");
            break;
        default:
            handled = false;
            break;
        }
    } else if (k->type != Copy) {
        return;
    }

    if (!handled) {
        if ((kb->mods & Shift) || 
            ((kb->mods & CapsLock) & (strlen(k->label) == 1 && isalpha(k->label[0]))))
            kbd_print_first_utf8_char_stdout(k->shift_label);
        else if (!(kb->mods & Ctrl) && !(kb->mods & Alt) && !(kb->mods & Super))
            kbd_print_first_utf8_char_stdout(k->label);
    }
    fflush(stdout);
}

void kbd_print_first_utf8_char_stdout(const char *str) {
    unsigned char c = (unsigned char)str[0];
    int len;

    if ((c & 0x80) == 0) {
        len = 1;
    } else if ((c & 0xE0) == 0xC0) {
        len = 2;
    } else if ((c & 0xF0) == 0xE0) {
        len = 3;
    } else if ((c & 0xF8) == 0xF0) {
        len = 4;
    } else {
        len = 1; // Invalid UTF-8
    }

    for (int i = 0; i < len && str[i] != '\0'; i++) {
        putchar(str[i]);
    }
}

void
kbd_clear_last_popup(struct kbd *kb)
{
    if (kb->last_popup_w && kb->last_popup_h) {
        drw_do_clear(kb->popup_surf, kb->last_popup_x, kb->last_popup_y,
                     kb->last_popup_w, kb->last_popup_h);
        kb->last_popup_w = kb->last_popup_h = 0;
    }
}

void
kbd_draw_key(struct kbd *kb, struct key *k, enum key_draw_type type)
{
    const char *label = ((kb->mods & Shift)||((kb->mods & CapsLock) && 
        strlen(k->label) == 1 && isalpha(k->label[0]))) ? k->shift_label : k->label;
    if (kb->resizable && (k->h < 40 || k->w < 40)) {
        static const struct { const char *full, *short_label; } compact[] = {
            {"Backspace", "⌫"}, {"Shift", "⇧"}, {"Enter", "↵"}, {"Tab", "⇥"},
            {"Space", ""}, {"PgUp", "P↑"}, {"PgDn", "P↓"}, {"Caps", "⇪"},
            {"Super", "◆"}, {"AltGr", "AG"}, {"Ctrl", "Ctl"}, {"RCtrl", "RCt"},
            {"Home", "Hm"}, {"Math", "±"}, {"Punct", "…"},
        };
        for (size_t i = 0; i < sizeof(compact) / sizeof(*compact); ++i) {
            if (!strcmp(label, compact[i].full)) {
                label = compact[i].short_label;
                break;
            }
        }
    }
    if (kb->debug)
        fprintf(stderr, "Draw key +%d+%d %dx%d -> %s\n", k->x, k->y, k->w, k->h,
                label);
    struct clr_scheme *scheme = &kb->schemes[k->scheme];
    if (k->w <= 2 * KBD_KEY_BORDER || k->h <= 2 * KBD_KEY_BORDER)
        return;
    double font_scale = kb->resizable ?
        (kb->h - kb->handle_height) / (double)KBD_PIXEL_HEIGHT : 1.0;

    switch (type) {
    case None:
    case Unpress:
        draw_inset(kb->surf, k->x, k->y, k->w, k->h, KBD_KEY_BORDER,
                   scheme->fg, scheme->rounding);
        drw_draw_text(kb->surf, scheme->text, k->x, k->y, k->w, k->h,
                  KBD_KEY_BORDER, label, scheme->font_description, font_scale);
        break;
    case Press:
        draw_inset(kb->surf, k->x, k->y, k->w, k->h, KBD_KEY_BORDER,
                   kb->show_highlight ? scheme->high : scheme->fg,
                   scheme->rounding);
        drw_draw_text(kb->surf,
                  kb->show_highlight ? scheme->text_press : scheme->text,
                  k->x, k->y, k->w, k->h, KBD_KEY_BORDER, label,
                  scheme->font_description, font_scale);
        break;
    case Swipe:
        draw_over_inset(kb->surf, k->x, k->y, k->w, k->h, KBD_KEY_BORDER,
                        scheme->swipe, scheme->rounding);
        drw_draw_text(kb->surf, scheme->text_swipe, k->x, k->y, k->w, k->h,
                  KBD_KEY_BORDER, label, scheme->font_description, font_scale);
        break;
    default:
        drw_draw_text(kb->surf, scheme->text, k->x, k->y, k->w, k->h,
                  KBD_KEY_BORDER, label, scheme->font_description, font_scale);
    }


    if (kb->show_popup && (type == Press || type == Unpress)) {
        kbd_clear_last_popup(kb);

        kb->last_popup_x = k->x;
        kb->last_popup_y = kb->h + k->y - k->h;
        kb->last_popup_w = k->w;
        kb->last_popup_h = k->h;

        drw_fill_rectangle(kb->popup_surf, scheme->bg, k->x,
                           kb->last_popup_y, k->w, k->h, scheme->rounding);
        draw_inset(kb->popup_surf, k->x, kb->last_popup_y, k->w, k->h,
                   KBD_KEY_BORDER,
                   kb->show_highlight ? scheme->high : scheme->fg,
                   scheme->rounding);
        drw_draw_text(kb->popup_surf,
                      kb->show_highlight ? scheme->text_press : scheme->text,
                      k->x, kb->last_popup_y, k->w, k->h, KBD_KEY_BORDER, label,
                      scheme->font_description, font_scale);
    }
}

void
kbd_draw_header(struct kbd *kb)
{
    struct drwsurf *d = kb->surf;
    drw_do_clear(d, 0, 0, kb->w, kb->handle_height);
    drw_fill_rectangle(d, kb->schemes[0].bg, 0, 0, kb->w, kb->handle_height, 0);

    uint32_t button_width = hide_button_width(kb);
    uint32_t dms_width = dms_button_width(kb);
    uint32_t drag_width = drag_area_width(kb) - dms_width;
    uint32_t grip_width = MIN(80, drag_width);
    uint32_t grip_x = MIN((kb->w - grip_width) / 2, drag_width - grip_width);
    if (kb->handle_height >= 8)
        drw_fill_rectangle(d, kb->schemes[1].text, grip_x,
                           (kb->handle_height - 4) / 2, grip_width, 4, 2);
    if (kb->handle_height >= 24 && button_width >= 24)
        drw_draw_text(d, kb->schemes[1].text, kb->w - button_width, 0,
                      button_width, kb->handle_height, 0, "⌄",
                      kb->schemes[1].font_description, 1.0);

    if (kb->resizable)
        drw_draw_text(d, kb->schemes[1].text, drag_area_width(kb), 0,
                      button_width, kb->handle_height, 0, "↗",
                      kb->schemes[1].font_description, 1.0);
    if (dms_width)
        drw_draw_text(d, kb->schemes[1].text, drag_width, 0,
                      dms_width, kb->handle_height, 2, "DMS",
                      kb->schemes[1].font_description, 1.0);
}

void
kbd_draw_layout(struct kbd *kb)
{
    struct drwsurf *d = kb->surf;
    struct key *next_key = kb->layout->keys;
    if (kb->debug)
        fprintf(stderr, "Draw layout\n");

    if (kb->corner_radius > 0)
        drw_do_clear(d, 0, 0, kb->w, kb->h);
    drw_fill_rectangle(d, kb->schemes[0].bg, 0, kb->handle_height,
                       kb->w, kb->h - kb->handle_height, 0);
    kbd_draw_header(kb);

    while (next_key->type != Last) {
        if ((next_key->type == Pad) || (next_key->type == EndRow)) {
            next_key++;
            continue;
        }
        if ((next_key->type == Mod && kb->mods & next_key->code) ||
            (next_key->type == Compose && kb->compose)) {
            kbd_draw_key(kb, next_key, Press);
        } else {
            kbd_draw_key(kb, next_key, None);
        }
        next_key++;
    }
}

void
kbd_resize(struct kbd *kb, struct layout *layouts, uint8_t layoutcount)
{
    fprintf(stderr, "Resize %dx%d %f, %d layouts\n", kb->w, kb->h, kb->scale,
            layoutcount);

    int radius = kb->corner_radius;
    /* Keep the header control inside the curve, even on narrow displays. */
    if (radius > (int)kb->handle_height)
        radius = kb->handle_height;
    if (radius > (int)(kb->w / 4))
        radius = kb->w / 4;
    drwsurf_resize(kb->surf, kb->w, kb->h, kb->scale, radius);
    for (int i = 0; i < layoutcount; i++) {
        if (kb->debug) {
            if (layouts[i].name)
                fprintf(stderr, "Initialising layout %s, keymap %s\n",
                        layouts[i].name, layouts[i].keymap_name);
            else
                fprintf(stderr, "Initialising unnamed layout %d, keymap %s\n",
                        i, layouts[i].keymap_name);
        }
        kbd_init_layout(&layouts[i], kb->w, kb->h - kb->handle_height,
                        kb->handle_height);
    }
    kbd_draw_layout(kb);
}

void
draw_inset(struct drwsurf *ds, uint32_t x, uint32_t y, uint32_t width,
           uint32_t height, uint32_t border, Color color, int rounding)
{
    drw_fill_rectangle(ds, color, x + border, y + border, width - (border * 2),
                       height - (border * 2), rounding);
}
void
draw_over_inset(struct drwsurf *ds, uint32_t x, uint32_t y, uint32_t width,
                uint32_t height, uint32_t border, Color color, int rounding)
{
    drw_over_rectangle(ds, color, x + border, y + border, width - (border * 2),
                       height - (border * 2), rounding);
}

void
create_and_upload_keymap(struct kbd *kb, const char *name, uint32_t comp_unichr)
{
    int keymap_index = -1;
    for (int i = 0; i < NUMKEYMAPS; i++) {
        if (!strcmp(keymap_names[i], name)) {
            keymap_index = i;
        }
    }
    if (keymap_index == -1) {
        fprintf(stderr, "No such keymap defined: %s\n", name);
        exit(9);
    }
    const char *keymap_template = keymaps[keymap_index];
    size_t keymap_size = strlen(keymap_template) + 64;
    char *keymap_str = malloc(keymap_size);
    sprintf(keymap_str, keymap_template, comp_unichr, comp_unichr);
    keymap_size = strlen(keymap_str);
    int keymap_fd = os_create_anonymous_file(keymap_size);
    if (keymap_fd < 0) {
        die("could not create keymap fd\n");
    }
    void *ptr = mmap(NULL, keymap_size, PROT_READ | PROT_WRITE, MAP_SHARED,
                     keymap_fd, 0);
    if (ptr == (void *)-1) {
        die("could not map keymap data\n");
    }
    if (kb->vkbd == NULL) {
        die("kb.vkbd = NULL\n");
    }
    strcpy(ptr, keymap_str);
    zwp_virtual_keyboard_v1_keymap(kb->vkbd, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1,
                                   keymap_fd, keymap_size);
    free((void *)keymap_str);
}

// Get a monotonic millisecond timer.
int64_t
monotime()
{
    struct timespec spec;
    clock_gettime(CLOCK_MONOTONIC, &spec);

    return (spec.tv_sec * 1000 + spec.tv_nsec / 1000000);
}
