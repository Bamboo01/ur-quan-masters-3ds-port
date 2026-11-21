#!/bin/bash
# Downloads the game's data from the SourceForge "sc2" project into
# downloads/, and optionally copies it into place on an SD card.
#
#   tools/get-content.sh [--install <dir>] [what...]
#
# what:
#   content    the game itself (12 MB); needed
#   voice      the voice acting (115 MB)
#   3domusic   the 3DO version's music (19 MB)
#   remix      the Precursors' remixes of the music, four packs (240 MB)
#   all        all of the above
# Without any, just the content package.
#
# --install <dir>: <dir> is the game's folder on the SD card, .../3ds/uqm
# (for the Azahar emulator, %APPDATA%/Azahar/sdmc/3ds/uqm). Everything
# asked for is put where the game looks for it:
#   <dir>/content/version
#   <dir>/content/packages/   the content package
#   <dir>/content/addons/     everything else
#
# Files already downloaded (or already on the card, same size) are not
# fetched or copied again.
#
# In the game, Setup -> Sound has a switch for each: Speech, 3DO music and
# Remixed music. A change takes effect the next time the game is started.
set -e
cd "$(dirname "$0")/.."

BASE="https://sourceforge.net/projects/sc2/files"
INSTALL=""
WANT=""

while [ $# -gt 0 ]; do
	case "$1" in
		--install)
			INSTALL="$2"
			shift 2
			;;
		content|voice|3domusic|remix)
			WANT="$WANT $1"
			shift
			;;
		all)
			WANT="content voice 3domusic remix"
			shift
			;;
		*)
			echo "unknown argument: $1 (see the top of $0)" >&2
			exit 1
			;;
	esac
done
[ -n "$WANT" ] || WANT="content"

# name -> path on SourceForge, one per line
files_for() {
	case "$1" in
		content)  echo "UQM/0.8/uqm-0.8.0-content.uqm" ;;
		voice)    echo "UQM/0.8/uqm-0.8.0-voice.uqm" ;;
		3domusic) echo "UQM/0.8/uqm-0.8.0-3domusic.uqm" ;;
		remix)
			echo "UQM Remix Packs/UQM Remix Pack 1/uqm-remix-disc1.uqm"
			echo "UQM Remix Packs/UQM Remix Pack 2/uqm-remix-disc2.uqm"
			echo "UQM Remix Packs/UQM Remix Pack 3/uqm-remix-disc3.uqm"
			echo "UQM Remix Packs/UQM Remix Pack 4/uqm-remix-disc4-1.uqm"
			;;
	esac
}

mkdir -p downloads
if [ -n "$INSTALL" ]; then
	mkdir -p "$INSTALL/content/packages" "$INSTALL/content/addons"
	cp uqm-0.8.0/content/version "$INSTALL/content/version"
fi

for what in $WANT; do
	files_for "$what" | while IFS= read -r path; do
		name="$(basename "$path")"
		if [ ! -s "downloads/$name" ]; then
			echo "downloading $name"
			# Spaces in the path as %20; -f: an error page is not a file.
			curl -fSL --progress-bar -o "downloads/$name.part" \
				"$BASE/${path// /%20}/download"
			mv "downloads/$name.part" "downloads/$name"
		else
			echo "have $name"
		fi

		if [ -n "$INSTALL" ]; then
			if [ "$what" = content ]; then
				dest="$INSTALL/content/packages/$name"
			else
				dest="$INSTALL/content/addons/$name"
			fi
			if [ -f "$dest" ] && [ "$(wc -c < "$dest")" = "$(wc -c < "downloads/$name")" ]; then
				echo "  already at $dest"
			else
				cp "downloads/$name" "$dest"
				echo "  copied to $dest"
			fi
		fi
	done
done
