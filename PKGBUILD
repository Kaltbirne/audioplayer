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
 2   local _common_cflags=(
 3     -O3 -march=native -mtune=native -pipe
 4     -flto=auto -fuse-linker-plugin
 5     -ffunction-sections -fdata-sections
 6     -fno-plt -fno-semantic-interposition
 7     -fno-math-errno -fno-trapping-math -fno-signed-zeros
 8     -fomit-frame-pointer
 9     -fstack-protector-strong -D_FORTIFY_SOURCE=2
10     -Wall -Wextra -Wformat=2 -Werror=format-security
11   )
12     
13   local _common_ldflags=(
14     -Wl,-O2 -Wl,--as-needed -Wl,--gc-sections
15     -Wl,--hash-style=gnu
16     -Wl,-z,relro,-z,now -Wl,-z,noexecstack
17   )
18     
19   local _libs
20   _libs=$(pkg-config --cflags --libs sdl3 sdl3-ttf libavformat libavcodec libavutil libswresa>
21    
22   gcc "${_common_cflags[@]}" audioplayer.c headless_ipc.c -o audioplayer "${_common_ldflags[@>
23 }

package() {
    cd "$srcdir"
    install -Dm755 audioplayer "$pkgdir/usr/bin/audioplayer"
    install -Dm644 audioplayer.desktop "$pkgdir/usr/share/applications/audioplayer.desktop"
	install -Dm644 audioplayer.svg "$pkgdir/usr/share/icons/hicolor/scalable/apps/audioplayer.svg"
}
