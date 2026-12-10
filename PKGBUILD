pkgname=wvkbd-touch-drag
pkgver=0.21
pkgrel=3
pkgdesc='Draggable Wayland touchscreen keyboard with a compact 75% layout'
arch=('aarch64')
url='https://github.com/AnRainStu/wvkbd-touch-drag'
license=('GPL-3.0-only' 'MIT')
depends=('glibc' 'wayland' 'libxkbcommon' 'pango' 'cairo' 'harfbuzz' 'glib2' 'ttf-dejavu')
makedepends=('pkgconf')
# Distinct entry points: coexists with wvkbd and does not provide its commands.
source=("$url/releases/download/v0.21-touch-drag.3/$pkgname-$pkgver.tar.gz")
sha256sums=('3d538404b53b01a1a6bd16254b7e3214a9d4bd0bee7be709d96c5fa5dc46d15f')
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
