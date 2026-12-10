# wvkbd - On-screen keyboard for wlroots that sucks less

## Touch-drag branch for niri

Based on [wvkbd 0.21, commit `4ae7824`](https://github.com/jjsullivan5196/wvkbd/tree/4ae78249f39e1c9ce67a939d338aab2ad1e3d919).
The default is a six-row **75% ANSI** layout modeled on the 81-key
[ATK RS7 Air](https://www.atk.store/products/atk-rs7-air-esports-hall-effect-keyboard), using the upstream `deskintl`
keymap and input engine. It has a touch-only grip above the keys, a centered
initial position 28 logical pixels above the bottom of the usable area, and a
small **⌄** arrow at the right of the top bar. It closes the keyboard from any
layout, including symbol pages, and the next launch in the same session restores
the last dragged position. The default
layer is `overlay`, the exclusive zone is zero, and keyboard interactivity is
`none`. The grip sends no keys.

### Using it on an ARM64 tablet

Download `wvkbd-touch-drag-0.21-4-aarch64.pkg.tar.zst` and `SHA256SUMS` from
[v0.21-touch-drag.4](https://github.com/AnRainStu/wvkbd-touch-drag/releases/tag/v0.21-touch-drag.4).
On Arch Linux ARM (`uname -m` reports `aarch64`), verify and install:

```sh
grep '  wvkbd-touch-drag-0.21-4-aarch64.pkg.tar.zst$' SHA256SUMS | sha256sum -c - &&
  sudo pacman -U ./wvkbd-touch-drag-0.21-4-aarch64.pkg.tar.zst
```

After a successful install, launch it from the niri desktop:

```sh
/usr/bin/wvkbd-touch-drag -H 540 -L 540 --no-popup
```

Run the final command in the **niri desktop** after closing any other active
on-screen keyboard. The release has SHA-256 checksums and no package signature;
leave your pacman policy in place. The package owns only its two named commands
and license files. It neither conflicts with nor provides/replaces upstream
`wvkbd` because it does not install any of its paths. It does not migrate a
manual installation. Installing 0.21-4 upgrades 0.21-3 in place. In an existing
desktop launcher, use the absolute command above and remove old `simple,special`
layer selections, old height flags (including `-H 400 -L 400`), and old appearance overrides.
Leave any login launcher pointed at its existing executable.

For the original desktop layout or the compact mobile layout:

```sh
/usr/bin/wvkbd-touch-drag -l full,special --landscape-layers full,special
/usr/bin/wvkbd-touch-drag-mobile -l simple,special --landscape-layers simple,special
```

### 75% key coverage and sizing

| Row | Keys | Count | Minimum hit width at 2048×1280 |
| --- | --- | ---: | ---: |
| F | Esc, F1–F12 · Ins, Del | 15 | 99 |
| Number | `` ` ``, 1–0, `-`, `=`, Backspace · End | 15 | 99 |
| Q | Tab, Q–P, `[`, `]`, `\` · PgUp | 15 | 99 |
| A | Caps, A–L, `;`, `'`, Enter · PgDn | 14 | 99 |
| Z | Shift, Z–M, `,`, `.`, `/`, Shift · ↑ | 13 | 99 |
| Bottom | Ctrl, Super, Alt, Space, AltGr, Fn · ← ↓ → | 9 | 99 |

Total: 81 keys, plus the separate header arrow. Following the manufacturer's
front-view photo, Home and right Ctrl are on the secondary page rather than
additional main-row keys. Tap Ctrl then Space for **Ctrl+Space**, or use `IME`
on the Fn page. Set Fcitx5's trigger to that shortcut if it was
customized, and omit `--auto` so Fcitx5/Rime can keep its input-method connection.
`Fn` opens shifted punctuation and the upstream math, punctuation and bracket
pages; `Abc` returns to the main layout. Shift/AltGr and upstream Compose
remain available. The main layout has no separate numeric keypad.

Use `-H 540 -L 540` (the new defaults) on a 2048×1280 logical output. The keyboard
is `floor(2048 × 0.78) = 1597` logical pixels wide by default. Each main row
spans 16 units; the narrowest key is one unit, or at least
`floor(1597 / 16) = 99` logical pixels. The six rows are 90 pixels high,
plus a separate 92-pixel header, for a total height of 632. On shorter
outputs the panel fits within the usable height less the initial 28-pixel
bottom gap. Use `--width` to widen it if needed. If 2048×1280 is the physical
mode at scale 1.6667 (roughly 1229×768 logical), use `--width 1056` for
66-logical-pixel minimum key width. Based on a measured 28 logical pixels
≈ 3.7 mm, the 92-pixel header is about 12.2 mm, 90-pixel rows about 11.9 mm.

### Appearance and touch controls

- `--bg-alpha 217` is the default (217/255 ≈ 85% opacity). This changes the
  surface behind and between the keys; keycaps and text are opaque by default.
  Use `--bg-alpha 255` for an opaque background. An explicit `--alpha` also
  changes keycap opacity; use `--bg-alpha` to adjust only the background.
- `--corner-radius 20` is the default outer radius in logical pixels. Use
  `--corner-radius 0` for square corners. The effective radius is limited by
  the header height and window size. The visual corners are transparent; the
  layer-shell input area is still rectangular.
- `--dragbar-height 92` is the default and minimum requested height. The
  **⌄** arrow has a 92×92 logical-pixel target at 2048×1280, with only the
  glyph painted (no keycap). Drag from the rest of the header. On very small
  outputs the header is capped at one quarter of usable height and the
  close target at one third of panel width.

1. Focus a text field. Touch the top grip, move up and sideways, then let go.
   The keyboard should follow the finger, stay where released, and leave the
   text field focused and the application window the same size. The grip
   should produce no characters. Drag to an edge to check the clamp.
2. Tap **⌄** and launch the same command again in the same desktop session.
   Confirm it reopens at the dragged position, then drag it again.
3. Type letters, use Shift and the symbol layer, then test a Rime conversion
   in the same field. After a second close/reopen, check ordinary typing is
   unaffected and no modifier remains held.

The saved state is only two margins in
`$XDG_RUNTIME_DIR/wvkbd-position.$WAYLAND_DISPLAY` (default socket name:
`wayland-0`). This survives closing the keyboard but is session-local, so it
is not guaranteed to survive logout or reboot. With the keyboard closed,
remove that file to restore bottom-center placement. A nonstandard absolute
Wayland socket path uses in-process position only.

### niri support and limits

The existing layer surface moves via `set_margin` for the bottom and left
anchors, followed by `wl_surface.commit`. The protocol makes margins
double-buffered. [niri 26.04](https://github.com/niri-wm/niri/blob/v26.04/src/handlers/layer_shell.rs)
re-arranges layers on commit, and its [Smithay touch path](https://github.com/Smithay/smithay/blob/ff5fa7df392cecfba049ffed55cdaa4e98a8e7ef/src/input/touch/mod.rs#L585-L603)
delivers motion relative to the origin at touch-down. No remap is needed for
that path. On a compositor that positions only when mapping, a possible
fallback is to remap once on release with the final margins; this branch
does not implement that fallback or advertise other compositors as supported.
Dragging is single-finger, touch-only, and within the initial output's usable
area. Reopen after rotating the output or changing its usable area to refresh
the bounds; there is no cross-output drag.

**Verification:** the ARM64 package was built and installed with ARM64
`makepkg` and `pacman -U` in an isolated Arch Linux ARM userland on x86-64.
The six-row geometry and all 81 key centers were checked. ARGB render checks
at 1× and 2× covered opacity, the header control, and clear outer corners.
With synthetic touch in nested niri, **⌄** closed the layer and relaunching
restored the dragged margins.
Physical touch, scaling and Fcitx5/Rime behavior remain to be tested on-device.

### Rebuilding

On Arch Linux ARM, run `PKGEXT=.pkg.tar.zst makepkg -s` from the directory
containing `PKGBUILD`, with `base-devel` installed. The recipe fetches a
checksummed source tarball from this release, builds `deskintl` and `mobintl`
and runs the geometry and margin checks. To build directly from the source:

```sh
make LAYOUT=deskintl wvkbd-deskintl check
make LAYOUT=mobintl wvkbd-mobintl
```

The release also contains the unmodified upstream tarball and the full
patch from wvkbd 0.21. Apply it with `patch -p1` in the unpacked tree.

For a cross-build, use host Clang, LLD, LLVM tools, `make`, `pkgconf`, and
`wayland-scanner`. Set `R` to an absolute Arch Linux ARM sysroot with glibc and
GCC runtime/linker files, plus the headers, shared libraries, and `.pc` files
for Wayland, xkbcommon and Pango/Cairo. Run in the patched source tree:

```sh
export PKG_CONFIG_SYSROOT_DIR="$R"
export PKG_CONFIG_LIBDIR="$R/usr/lib/pkgconfig:$R/usr/share/pkgconfig"
make LAYOUT=deskintl CC="clang --target=aarch64-linux-gnu --sysroot=$R -fuse-ld=lld -rtlib=libgcc -B$R/usr/lib -L$R/usr/lib -Wl,-rpath-link,$R/usr/lib" wvkbd-deskintl
llvm-strip --strip-debug -o wvkbd-touch-drag-aarch64 wvkbd-deskintl
```

The upstream documentation follows.

<img src="https://raw.githubusercontent.com/jjsullivan5196/wvkbd/master/contrib/wvkbd-mobintl.jpg" width=300 /> <img src="https://raw.githubusercontent.com/jjsullivan5196/wvkbd/master/contrib/wvkbd-mobintl-cyrillic.jpg" width=300 />

This project aims to deliver a minimal but practically usable implementation of a wlroots on-screen
keyboard in legible C. This will **only** be a keyboard, not a feedback buzzer,
led blinker, or anything that requires more than what's needed to input text
quickly. The end product should be a static codebase that can be patched to add
new features.

## Features

 - Typing, modifier locking, layout switching
 - Positive visual feedback on key presses
 - Custom layouts and underlying keymaps
 - On-the-fly layout and keymap switching
 - Custom color schemes
 - Proper font drawing
 - Intuitive layouts
 - International layouts (cyrillic, arabic, persian, greek, georgian)
 - Support for 'Copy' keys which are not on the keymap
 - Emoji support
 - Compose key for character variants (e.g. diacritics)
 - Show/hide keyboard on signals (SIGUSR1 = hide, SIGUSR2 = show, SIGRTMIN = toggle)
 - Auto-show/hide keyboard on text input fields (use `--auto` parameter), requires
   a wayland compositor that implements the zwp_input_method_v2 protocol.
 - Automatic portrait/landscape detection and subsequent layout switching

<img src="https://raw.githubusercontent.com/jjsullivan5196/wvkbd/master/contrib/wvkbd-mobintl-landscape.jpg" width=640 />

There are some areas that still need work:

 - Make sure the virtual input method in wayland is working as best as it can
 - Support for input method protocol in wayland, ability to respond to text
   fields

## Install

You'll need the following developer packages

 - cairo
 - pango
 - wayland-client
 - xkbcommon

You also need [scdoc](https://git.sr.ht/~sircmpwn/scdoc/) to generate the documentation.

The default set of layouts is called `mobintl` *(mobile international)*, which groups various layouts aimed at mobile devices
and also attempts to accommodate various international users. Run `make`. The resulting binary is called `wvkbd-mobintl`.

The other set of layouts is called `deskintl` *(desktop international)*, which groups layouts aimed at desktop, laptop, and
tablet devices with a larger touchscreen. The set is US-International English. Run `make LAYOUT=deskintl`. The resulting binary
is called `wvkbd-deskintl`.

You can, however, define your own layouts by copying and modifying `config.mobintl.h`, `layout.mobintl.h` and `keymap.mobintl.h`
(replace `mobintl` for something like `yourlayout`), or `config.deskintl.h`, `layout.deskintl.h` and `keymap.deskintl.h`. Then
make your layout set using `make LAYOUT=yourlayout`, and the resulting binary will be `wvkbd-yourlayout`.

## Usage

Run `wvkbd-mobintl`, `wvkbd-deskintl` or the binary for your custom layout set.

You can switch between the layouts/layers of the keyboard by pressing the
⌨ key (little keyboard) the bottom-left (press shift to iterate back instead of
forward). If you only want a subset of the available layers, you can define
which you want and in what order you want to cycle through them using the
`-l` parameter (or `--landscape-layers` for landscape mode). This takes takes a ordered comma separated list of layout names
that are defined in your layout set.

The keyboard can be hidden by sending it a `SIGUSR1` signal, shown again by sending it `SIGUSR2` or toggled by sending it `SIGRTMIN`.
This saves some start up time and may be appropriate in some low-resource environments. If your compositor implements the zwp_input_method_v2 protocol, you can also have the keyboard automatically pop-up and hide on text input fields; start with the `--auto` parameter to eanble this behaviour.

Wvkbd has an output mode `-o` that will echo its output to standard output. This facility can be used if users want
audio/haptic feedback, a feature explicitly out of scope for wvkbd. To achieve this, simply pipe wvkbd's output through the external tool
[clickclack](https://git.sr.ht/~proycon/clickclack):

`$ wvkbd-mobintl -l simple,special,emoji -o | clickclack -V -f keypress.wav`

Another output mode, `-O` will let the keyboard output keys which are swiped over. It can be used by an external program, such as [swipeGuess](https://git.sr.ht/~earboxer/swipeGuess) to get swipe-typing support.

`$ wvkbd-mobintl -O | swipeGuess.sh words.txt | completelyTypeWord.sh`

### Compose button

The default mobile international layout features a Compose button (`Cmp`)
which, when combined with another key, opens up a layout that offers variants
for that key. This is similar to functionality that other keyboards implemented
using a *long press* (wvkbd has no such notion, holding a key will repeat
it like on a physical keyboard).

For example, press Cmp + a to access variants with diacritics like á,à,â,ä, etc.. 

Most layouts also feature the following that are less obvious:

* Press Cmp + ``.`` to access more punctuation
* Press Cmp + ``-`` or ``,`` to access 'mathematical' symbols (+,-,=,etc)
* Press Cmp + ``'`` or ``0`` or ``9`` to access more brackets and quotes
* Press Cmp + ``q`` to access emojis

Last, but not least, pressing Cmp + space or Cmp + ⌨  or Cmp + Abc opens up an index that allows you to immediately jump to any
layout by name, even layouts not explicitly added to your layers on startup.

## Contribute

Any contributions are welcome, there are two ways to contribute, the first one is **preferred**:

1. [Sourcehut](https://git.sr.ht/~proycon/wvkbd) - Submit your patches using `git send-email` to [~mil/sxmo-devel@lists.sr.ht](mailto:~mil/sxmo-devel@lists.sr.ht), follow [these contribution guidelines](https://sxmo.org/contribute/). Questions can also be asked on Sxmo's [mailing lists](https://sxmo.org/support/).
2. [Github](https://github.com/jjsullivan5196/wvkbd/) - Submit a pull request or open an issue *(legacy method)*

This project was started by [John Sullivan](https://jsullivan.cc/) and is
currently being maintained by the [Sxmo](https://sxmo.org) project, whose
maintainers will ensure both git remotes are kept in sync at all times.

## Related projects

* [clickclack](https://git.sr.ht/~proycon/clickclack) - Audio/haptic feedback (standalone)
* [swipeGuess](https://git.sr.ht/~earboxer/swipeGuess) - Word-completion for swipe-typing
* [Sxmo](https://sxmo.org) - A hackable mobile interface environment for Linux phones that adopted wvkbd as its keyboard
* [svkbd](https://tools.suckless.org/x/svkbd/) - A similar project as wvkbd but for X11 rather than Wayland
* [squeekboard](https://gitlab.gnome.org/World/Phosh/squeekboard) - The virtual keyboard developed for the Librem5 (used
	by Phosh)
