#!/bin/bash
# Makes uqm.cia. Runs inside the image built from tools/cia/Dockerfile,
# with the repository at /work; use tools/make-cia.sh, which sets that up.
#
#   pack.sh <content package> <right|left> [add-on pack...]
#
# With PACK_CCI=yes in the environment, also writes build/cia/uqm.cci;
# with PACK_BANNER=still, makes the banner a still picture instead of the
# animated model; BANNER_SPIN (1, -1 or 0) goes to banner_model.py --spin.
set -e

CONTENT="$1"
SIDE="$2"
shift 2
OUT=build/cia
ART=$OUT/art

mkdir -p "$OUT"

# Pictures (and the flagship's tune) out of the content package. The
# title is optional; make-cia.sh puts it here if there is one.
TITLE=()
if [ -f "$OUT/title.png" ]; then
	TITLE=(--title "$OUT/title.png")
fi
python3.12 tools/cia/banner_art.py "$CONTENT" "$ART" --from "$SIDE" \
	"${TITLE[@]}"

# The animated banner is a 3D model of those pictures (banner_model.py);
# the still one is bannertool's own flat model with banner.png on it.
rm -f "$OUT/banner.cgfx"
if [ "${PACK_BANNER:-animated}" = still ]; then
	BANNER=(-i "$ART/banner.png")
else
	python3.12 tools/cia/banner_model.py "$ART" "$OUT/banner.cgfx" \
		--spin "${BANNER_SPIN:-1}"
	BANNER=(-ci "$OUT/banner.cgfx")
fi

# The banner may hold three seconds of sound; the tune is a little longer,
# so its last quarter second fades out.
ffmpeg -v error -y -i "$ART/flagship.mod" -t 2.95 \
	-af "afade=t=out:st=2.7:d=0.25" -ar 32000 -ac 2 -c:a pcm_s16le \
	"$ART/jingle.wav"

bannertool makebanner "${BANNER[@]}" -a "$ART/jingle.wav" \
	-o "$OUT/banner.bnr"

smdhtool --create "The Ur-Quan Masters" \
	"Star Control II (UQM 0.8.0) for 3DS" "UQM team / 3DS port" \
	"$ART/icon.png" "$OUT/icon.smdh"

# The game data goes into the title's RomFS, laid out as on the SD card;
# the game finds it as romfs:/content, and the add-on packs given in
# romfs:/content/addons.
ROMFS=$OUT/romfs
rm -rf "$ROMFS"
mkdir -p "$ROMFS/content/packages" "$ROMFS/content/addons"
cp uqm-0.8.0/content/version "$ROMFS/content/version"
cp "$CONTENT" "$ROMFS/content/packages/$(basename "$CONTENT")"
for pack in "$@"; do
	echo "add-on: $(basename "$pack")"
	cp "$pack" "$ROMFS/content/addons/$(basename "$pack")"
done

MAKEROM=(-elf build/uqm.elf -rsf platform/3ds/uqm.rsf -DAPP_ROMFS="$ROMFS"
	-icon "$OUT/icon.smdh" -banner "$OUT/banner.bnr")

makerom -f cia -o uqm.cia -target t -exefslogo "${MAKEROM[@]}" \
	-major 0 -minor 8 -micro 0

# The same title as a cartridge image, for emulators, which start one
# without installing it.
if [ "${PACK_CCI:-no}" = yes ]; then
	makerom -f cci -o "$OUT/uqm.cci" -target t -exefslogo "${MAKEROM[@]}"
	echo "built ... $OUT/uqm.cci"
else
	rm -f "$OUT/uqm.cci"
fi

# The copies are not needed any more, and the add-ons are big.
rm -rf "$ROMFS"

echo "built ... uqm.cia"
