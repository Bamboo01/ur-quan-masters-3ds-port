#!/bin/bash
# Regenerates patches/uqm-0.8.0-3ds.patch: every change this port makes to
# the upstream tree, as a diff against the pristine 0.8.0 source tarball.
# Usage: tools/make-patch.sh            (run from the repo root)
set -e
cd "$(dirname "$0")/.."
TARBALL=downloads/uqm-0.8.0-src.tgz
URL="https://sourceforge.net/projects/sc2/files/UQM/0.8/uqm-0.8.0-src.tgz/download"
[ -f "$TARBALL" ] || { mkdir -p downloads; curl -sSL -o "$TARBALL" "$URL"; }

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/a" && tar xzf "$TARBALL" -C "$TMP/a"
mkdir -p patches
# diff exits 1 when there are differences; that is the expected case.
# Run from the repo root so the right-hand side is a relative path (the
# repo path may contain spaces); rewrite both sides to git-style a/ b/.
diff -ruN "$TMP/a/uqm-0.8.0" uqm-0.8.0 \
	| sed -e '/^diff -ruN /d' \
	      -e "s|^--- $TMP/a/uqm-0.8.0|--- a/uqm-0.8.0|" \
	      -e "s|^+++ uqm-0.8.0|+++ b/uqm-0.8.0|" \
	> patches/uqm-0.8.0-3ds.patch || true
echo "patches/uqm-0.8.0-3ds.patch: $(grep -c '^+++ ' patches/uqm-0.8.0-3ds.patch) files changed"
