pkgname=audioplayer
pkgver=0.1.0
pkgrel=1
pkgdesc="Lightweight C audio player using SDL3 and FFmpeg for files and directories"
arch=('x86_64')
url="https://example.local/audioplayer"
license=('MIT')
depends=('sdl3' 'sdl3_ttf' 'ffmpeg' 'systemd-libs' 'hicolor-icon-theme')
makedepends=('gcc')
provides=('audioplayer')
source=('audioplayer.c' 'audioplayer.desktop' 'headless_ipc.c' 'headless_ipc.h' 'audioplayer.svg')
sha256sums=('SKIP' 'SKIP' 'SKIP' 'SKIP')
options+=('!debug' 'strip')

build() {
  gcc -O2 -Wall -Wextra audioplayer.c headless_ipc.c -o audioplayer \
    $(pkg-config --cflags --libs sdl3 sdl3-ttf libavformat libavcodec libavutil libswresample libsystemd) -lm
}

package() {
    cd "$srcdir"
    install -Dm755 audioplayer "$pkgdir/usr/bin/audioplayer"
    install -Dm644 audioplayer.desktop "$pkgdir/usr/share/applications/audioplayer.desktop"
		install -Dm644 audioplayer.svg "$pkgdir/usr/share/icons/hicolor/scalable/apps/audioplayer.svg"
}
