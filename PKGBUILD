pkgname=audioplayer
pkgver=0.1.0
pkgrel=1
pkgdesc="Lightweight C audio player using SDL3 and FFmpeg"
arch=('x86_64')
url="https://example.local/audioplayer"
license=('MIT')
depends=('sdl3' 'sdl3_ttf' 'ffmpeg' 'systemd-libs' 'hicolor-icon-theme')
makedepends=('gcc' 'pkgconf')
source=('audioplayer.c' 'audioplayer.desktop' 'audioplayer.svg')
sha256sums=('SKIP' 'SKIP' 'SKIP' 'SKIP' 'SKIP')
options=('strip' '!debug')

build() {
  cd "$srcdir"

  local -a pkg_config_modules=(
    sdl3
    sdl3-ttf
    libavformat
    libavcodec
    libavutil
    libswresample
    libsystemd
  )

  gcc ${CPPFLAGS-} ${CFLAGS-} \
    $(pkg-config --cflags "${pkg_config_modules[@]}") \
    audioplayer.c \
    ${LDFLAGS-} $(pkg-config --libs "${pkg_config_modules[@]}") -lm -o audioplayer
}

package() {
  cd "$srcdir"
  install -Dm755 audioplayer "$pkgdir/usr/bin/audioplayer"
  install -Dm644 audioplayer.desktop "$pkgdir/usr/share/applications/audioplayer.desktop"
  install -Dm644 audioplayer.svg "$pkgdir/usr/share/icons/hicolor/scalable/apps/audioplayer.svg"
}
