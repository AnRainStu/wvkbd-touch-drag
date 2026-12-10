pkgname=wvkbd-touch-drag
pkgver=0.21
pkgrel=2
pkgdesc='Draggable Wayland touchscreen keyboard with a compact 75% layout'
arch=('aarch64')
url='https://github.com/AnRainStu/wvkbd-touch-drag'
license=('GPL-3.0-only' 'MIT')
depends=('glibc' 'wayland' 'libxkbcommon' 'pango' 'cairo' 'harfbuzz' 'glib2' 'ttf-dejavu')
makedepends=('pkgconf')
# Distinct entry points: coexists with wvkbd and does not provide its commands.
source=("$url/releases/download/v0.21-touch-drag.2/$pkgname-$pkgver.tar.gz")
sha256sums=('5245cebfbe742713f41d6c0903b0520ed9d6ef7ac34b49c9103147ab0ce53cec')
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
