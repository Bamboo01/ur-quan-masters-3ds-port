#!/bin/bash
# Builds the 3DS port inside the official devkitPro devkitARM Docker image.
# Usage: ./docker-build.sh [make args...]     e.g. ./docker-build.sh -j8
# The project is mounted at /work, which also sidesteps the spaces in the
# host path (make cannot handle those).
set -e
cd "$(dirname "$0")"
IMAGE="${DEVKITARM_IMAGE:-devkitpro/devkitarm:latest}"
MSYS_NO_PATHCONV=1 exec docker run --rm \
	-v "$(pwd -W 2>/dev/null || pwd)":/work -w /work \
	"$IMAGE" make "$@"
