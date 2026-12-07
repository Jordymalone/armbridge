#!/usr/bin/env bash
set -euo pipefail

# Where upstream sources live. Override it for a clean test, e.g.
#   ARMBRIDGE_SRC=/tmp/armbridge-src bash scripts/fetch-sources.sh
src_root=${ARMBRIDGE_SRC:-$HOME/src}
repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)

# fetch <dir> <url> <tag> <commit>
fetch() {
  local dir="$src_root/$1" url=$2 tag=$3 want=$4 have

  if [[ ! -d "$dir/.git" ]]; then
    git -c advice.detachedHead=false \
      clone --depth 1 --branch "$tag" "$url" "$dir"
  fi

  have=$(git -C "$dir" rev-parse HEAD)
  if [[ "$have" != "$want" ]]; then
    printf '%s: HEAD is %s, expected %s\n' "$1" "$have" "$want" >&2
    exit 1
  fi
  printf '%s: OK at %s\n' "$1" "$want"
}

# apply_series <dir> <patch-dir>
apply_series() {
  local dir="$src_root/$1" p

  # A tree with changes was patched before (or edited by hand): leave it alone.
  if ! git -C "$dir" diff --quiet HEAD; then
    printf '%s: has local changes, skipping patches\n' "$1"
    return
  fi

  for p in $(cat "$repo_root/$2/series"); do
    git -C "$dir" apply --whitespace=nowarn "$repo_root/$2/$p"
    printf '%s: applied %s\n' "$1" "$p"
  done
}

mkdir -p "$src_root"

fetch u-boot-2026.10 https://github.com/u-boot/u-boot.git \
  v2026.10 5508406582f6f7120dce0c4b3059819a41788db2
fetch busybox-1.37.0 https://github.com/vda-linux/busybox_mirror.git \
  1_37_0 be7d1b7b1701d225379bc1665487ed0871b592a5
fetch linux-6.12 https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git \
  v6.12 adc218676eef25575469234709c2d87185ca223a
apply_series linux-6.12 patches/linux-6.12
