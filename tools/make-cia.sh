#!/bin/bash
# Packs the port into uqm.cia, a title that installs to the HOME menu
# (with FBI or the like) with its own icon and banner, and carries the
# game data and the add-ons (voices, 3DO music, remixes), so that the SD
# card needs nothing but the game's settings and saves.
#
#   tools/make-cia.sh [--from right|left] [--no-addons] [--cci]
#                     [make args for the game build...]
#
# Needs Docker, like the build itself, and the game's content package,
# which this repository does not contain: it goes into the title, and the
# banner is made from the title card in it. It is looked for in
# downloads/; set UQM_CONTENT to point elsewhere. The add-ons are the
# packs tools/get-content.sh downloads, looked for next to it:
# uqm-*-voice.uqm, uqm-*-3domusic.uqm and uqm-remix-*.uqm. Whichever are
# there go in; all of them come to about 385 MB.
#
#   --no-addons         the game data only (about 13 MB); add-ons can then
#                       go on the SD card, in /3ds/uqm/content/addons
#   --cci               also write build/cia/uqm.cci, the same title as a
#                       cartridge image, which emulators start without
#                       installing it
#
# The banner is the fleet from that card flying in over the title (the
# card's, or any picture with transparency in downloads/banner-title.png
# or where UQM_BANNER_TITLE says), as a 3D model the HOME menu animates;
# see tools/cia/banner_art.py and tools/cia/banner_model.py.
#
#   --from right|left   the side the fleet flies in from on the banner
#                       (default right)
#   --still-banner      a still picture instead (bannertool's flat banner)
#   --banner-spin N     1 (default), -1 or 0: which way the fleet's keys
#                       counter the HOME menu's turn of the model (see
#                       banner_model.py); try -1 if the fleet comes in on
#                       a curve instead of straight across
#
# Steps: build the game if build/uqm.elf is missing; build an image with
# the packing tools (tools/cia/Dockerfile; slow the first time only); in
# it, run tools/cia/pack.sh. Intermediate files go to build/cia/.
set -e
cd "$(dirname "$0")/.."

SIDE=right
ADDONS=yes
CCI=no
BANNER=animated
SPIN=1
while [ $# -gt 0 ]; do
	case "$1" in
		--from) SIDE="$2"; shift 2 ;;
		--no-addons) ADDONS=no; shift ;;
		--cci) CCI=yes; shift ;;
		--still-banner) BANNER=still; shift ;;
		--banner-spin) SPIN="$2"; shift 2 ;;
		*) break ;;
	esac
done
case "$SIDE" in
	right|left) ;;
	*) echo "--from takes right or left" >&2; exit 1 ;;
esac
case "$SPIN" in
	1|-1|0) ;;
	*) echo "--banner-spin takes 1, -1 or 0" >&2; exit 1 ;;
esac

CONTENT="${UQM_CONTENT:-downloads/uqm-0.8.0-content.uqm}"
if [ ! -f "$CONTENT" ]; then
	echo "Content package not found: $CONTENT" >&2
	echo "Get uqm-0.8.0-content.uqm from the SourceForge sc2 project and" >&2
	echo "put it in downloads/, or set UQM_CONTENT to where it is." >&2
	exit 1
fi

if [ ! -f build/uqm.elf ]; then
	./docker-build.sh "$@"
fi

mkdir -p build/cia
TITLE="${UQM_BANNER_TITLE:-downloads/banner-title.png}"
if [ -f "$TITLE" ]; then
	cp "$TITLE" build/cia/title.png
else
	rm -f build/cia/title.png
fi

IMAGE=uqm3ds-cia
docker build -t "$IMAGE" tools/cia

# The add-on packs next to the content package.
PACKS=()
if [ "$ADDONS" = yes ]; then
	for f in "$(dirname "$CONTENT")"/uqm-*-voice.uqm \
			"$(dirname "$CONTENT")"/uqm-*-3domusic.uqm \
			"$(dirname "$CONTENT")"/uqm-remix-*.uqm; do
		[ -f "$f" ] && PACKS+=("/content/$(basename "$f")")
	done
	echo "add-on packs going in: ${#PACKS[@]}"
fi

# The content package is mounted separately in case it is outside the
# repository.
CONTENT_DIR="$(cd "$(dirname "$CONTENT")" && (pwd -W 2>/dev/null || pwd))"
MSYS_NO_PATHCONV=1 exec docker run --rm \
	-v "$(pwd -W 2>/dev/null || pwd)":/work -w /work \
	-v "$CONTENT_DIR":/content:ro \
	-e PACK_CCI="$CCI" -e PACK_BANNER="$BANNER" -e BANNER_SPIN="$SPIN" \
	"$IMAGE" bash tools/cia/pack.sh "/content/$(basename "$CONTENT")" \
	"$SIDE" "${PACKS[@]}"
