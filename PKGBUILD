# Maintainer: Your Name <you@example.com>
pkgname=audioplayer
pkgver=0.1.0
pkgrel=1
pkgdesc="Lightweight C audio player using SDL3 and FFmpeg for files and directories"
arch=('x86_64')
url="https://example.local/audioplayer"
license=('MIT')
depends=('sdl3' 'sdl3_ttf' 'ffmpeg' 'systemd-libs')
makedepends=('gcc')
provides=('audioplayer')
source=('audioPlayer.c' 'audioplayer.desktop' 'headless_ipc.c' 'headless_ipc.h')
sha256sums=('4966e49a782091d522611224d567695db6bc837176b9379e647c919b7974769a'
            'c0341b917f41a340b1f661a76196dbcdf61020baefc606ce36db3e45f107449e'
            'd9b37a32d2d93d92bd56e843119101136aea7a5f8debd5cc90c9d78748a4ea54'
            '3092107762630dd82960e27887e76bf02ed8bd59b5a636df2455a0c92c57a0cd')
options+=('!debug' 'strip')

build() {
  gcc -O2 -Wall -Wextra audioPlayer.c headless_ipc.c -o audioPlayer \
    $(pkg-config --cflags --libs sdl3 sdl3-ttf libavformat libavcodec libavutil libswresample libsystemd) -lm
}

package() {
    cd "$srcdir"
    install -Dm755 audioPlayer "$pkgdir/usr/bin/audioplayer"
    install -Dm644 audioplayer.desktop "$pkgdir/usr/share/applications/audioplayer.desktop"
}
