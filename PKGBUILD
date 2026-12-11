# Maintainer: Your Name <you@example.com>
pkgname=audioplayer
pkgver=0.1.0
pkgrel=1
pkgdesc="Lightweight C audio player using SDL3 and FFmpeg for files and directories"
arch=('x86_64')
url="https://example.local/audioplayer"
license=('MIT')
depends=('sdl3' 'sdl3_ttf' 'ffmpeg')
makedepends=('gcc')
provides=('audioplayer')
source=('audioPlayer.c' 'audioplayer.desktop')
sha256sums=('SKIP' 'SKIP')
options+=('!debug' 'strip')

build() {
    cd "$srcdir"
    gcc -std=c17 -O2 -Wall -Wextra audioPlayer.c -o audioPlayer $(pkg-config --cflags --libs sdl3 sdl3-ttf) -lsystemd -lm
}

package() {
    cd "$srcdir"
    install -Dm755 audioPlayer "$pkgdir/usr/bin/audioplayer"
    install -Dm644 audioplayer.desktop "$pkgdir/usr/share/applications/audioplayer.desktop"
}
