pkgname=wvkbd-touch-drag
pkgver=0.21
pkgrel=4
pkgdesc='Draggable Wayland touchscreen keyboard with an 81-key 75% ANSI layout'
arch=('aarch64')
url='https://github.com/AnRainStu/wvkbd-touch-drag'
license=('GPL-3.0-only' 'MIT')
depends=('glibc' 'wayland' 'libxkbcommon' 'pango' 'cairo' 'harfbuzz' 'glib2' 'ttf-dejavu')
makedepends=('pkgconf')
# Distinct entry points: coexists with wvkbd and does not provide its commands.
source=("$url/releases/download/v0.21-touch-drag.4/$pkgname-$pkgver.tar.gz")
sha256sums=('b8d6408b773adeec01ea3bbe161e731018e140adfcaa77ad295411b03d7f6c6b')
options=('!debug')

build() {
  cd "$pkgname-$pkgver"
  make LAYOUT=deskintl wvkbd-deskintl
  make LAYOUT=mobintl wvkbd-mobintl
}

check() {
  cd "$pkgname-$pkgver"
  make LAYOUT=deskintl check
  cc -Wall -Wextra -Werror tests/drag.c -o build-deskintl/drag-test
  build-deskintl/drag-test
}

package() {
  cd "$pkgname-$pkgver"
  install -Dm755 wvkbd-deskintl "$pkgdir/usr/bin/wvkbd-touch-drag"
  install -Dm755 wvkbd-mobintl "$pkgdir/usr/bin/wvkbd-touch-drag-mobile"
  install -Dm644 -t "$pkgdir/usr/share/licenses/$pkgname" LICENSE COPYING COPYING_WESTON
}
