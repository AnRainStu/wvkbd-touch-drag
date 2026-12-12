pkgname=wvkbd-touch-drag
pkgver=0.21
pkgrel=8
pkgdesc='Resizable Wayland touchscreen keyboard with an 81-key 75% ANSI layout'
arch=('aarch64')
url='https://github.com/AnRainStu/wvkbd-touch-drag'
license=('GPL-3.0-only' 'MIT')
depends=('glibc' 'wayland' 'libxkbcommon' 'pango' 'cairo' 'harfbuzz' 'glib2' 'ttf-dejavu')
optdepends=('dux-shell: optional DMS Dock shortcut')
makedepends=('pkgconf')
# Distinct entry points: coexists with wvkbd and does not provide its commands.
source=("$url/releases/download/v0.21-touch-drag.8/$pkgname-$pkgver.tar.gz")
sha256sums=('fcde7059a242a855e5af57d1e8346618707f3592e76892e4353076a529046290')
options=('!debug')

build() {
  cd "$pkgname-$pkgver"
  make LAYOUT=deskintl wvkbd-deskintl
  make LAYOUT=mobintl wvkbd-mobintl
}

check() {
  cd "$pkgname-$pkgver"
  make LAYOUT=deskintl check
  cc -Wall -Wextra -Werror tests/drag.c -lm -o build-deskintl/drag-test
  build-deskintl/drag-test
}

package() {
  cd "$pkgname-$pkgver"
  install -Dm755 wvkbd-deskintl "$pkgdir/usr/bin/wvkbd-touch-drag"
  install -Dm755 wvkbd-mobintl "$pkgdir/usr/bin/wvkbd-touch-drag-mobile"
  install -Dm644 -t "$pkgdir/usr/share/licenses/$pkgname" LICENSE COPYING COPYING_WESTON
}
