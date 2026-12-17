#!/bin/sh
# Apply patches/<submodule>-*.patch to lib/<submodule>. Safe to re-run: already-applied patches are skipped.
set -e
root="$(cd "$(dirname "$0")/.." && pwd)"
for p in "$root"/patches/*.patch; do
    [ -e "$p" ] || continue
    sub="$(basename "$p" | sed 's/-[0-9][0-9][0-9][0-9]-.*//')"
    dir="$root/lib/$sub"
    if git -C "$dir" apply --reverse --check "$p" 2>/dev/null; then
        echo "already applied: $(basename "$p")"
    else
        git -C "$dir" apply "$p"
        echo "applied: $(basename "$p")"
    fi
done
