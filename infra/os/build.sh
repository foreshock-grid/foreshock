#!/usr/bin/env bash
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
board=${1:?usage: build.sh zero2w|rpi4|qemu [config]}
step=${2:-all}
version=2026.02.3
work=${FORESHOCK_OS_WORK:-$repo/target/os}
src=$work/buildroot-$version
out=$work/$board

case "$board" in
  zero2w) base=raspberrypizero2w_64_defconfig; extra=raspberrypi.fragment ;;
  rpi4) base=raspberrypi4_64_defconfig; extra=raspberrypi.fragment ;;
  qemu) base=qemu_aarch64_virt_defconfig; extra=qemu.fragment ;;
  *) echo "unknown board $board" >&2; exit 1 ;;
esac

if [ -z "${FORESHOCK_BIN_DIR:-}" ] && [ "$step" = all ]; then
  export CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER=${CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER:-aarch64-linux-gnu-gcc}
  export CC_aarch64_unknown_linux_gnu=${CC_aarch64_unknown_linux_gnu:-aarch64-linux-gnu-gcc}
  (cd "$repo" && cargo build --release --target aarch64-unknown-linux-gnu -p foreshock-ingest -p foreshock-engine -p foreshock-api)
  (cd "$repo/apps/dashboard" && npm ci && npm run build)
fi

[ -d "$src" ] || git clone -q --depth 1 --branch "$version" https://github.com/buildroot/buildroot.git "$src"
make -s -C "$src" O="$out" BR2_EXTERNAL="$here" "$base"
post=$(sed -n 's/^BR2_ROOTFS_POST_BUILD_SCRIPT="\(.*\)"$/\1/p' "$out/.config")
printf 'BR2_ROOTFS_POST_BUILD_SCRIPT="%s"\n' "${post:+$post }$here/board/post-build.sh" > "$out/foreshock-generated.fragment"
[ -n "${FORESHOCK_DL_DIR:-}" ] && printf 'BR2_DL_DIR="%s"\n' "$FORESHOCK_DL_DIR" >> "$out/foreshock-generated.fragment"
[ -n "${FORESHOCK_CCACHE_DIR:-}" ] && printf 'BR2_CCACHE=y\nBR2_CCACHE_DIR="%s"\n' "$FORESHOCK_CCACHE_DIR" >> "$out/foreshock-generated.fragment"
(cd "$src" && support/kconfig/merge_config.sh -m -O "$out" "$out/.config" "$here/configs/foreshock.fragment" "$here/configs/$extra" "$out/foreshock-generated.fragment" >/dev/null)
make -s -C "$src" O="$out" olddefconfig
[ "$step" = config ] && { echo "config: $out/.config"; exit 0; }
make -C "$src" O="$out"
echo "image: $out/images/$( [ "$board" = qemu ] && echo rootfs.ext4 || echo sdcard.img )"
