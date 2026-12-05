#!/bin/sh
set -eu

project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
app="$project_root/build/darwin-arm64/Release/chordlist_viewer"
if [ ! -x "$app" ]; then
    echo "Simulator not found: $app" >&2
    echo "Build it with: cmake --build --preset darwin-arm64-rel" >&2
    exit 1
fi

fixture=$(mktemp -d "${TMPDIR:-/tmp}/chordlist-unicode.XXXXXX")
session_file="${TMPDIR:-/tmp}/chordlist-viewer-simulator-path"
printf '%s\n' "$fixture" > "$session_file"
cleanup() {
    if [ -f "$session_file" ] && [ "$(cat "$session_file")" = "$fixture" ]; then
        rm -f "$session_file"
    fi
    rm -rf "$fixture"
}
trap cleanup EXIT HUP INT TERM
mkdir -p "$fixture/Alex Clare" "$fixture/Björk" "$fixture/Zoë Keating"

cat > "$fixture/Alex Clare/I Won’t Let You Down.md" <<'SONG'
---
title: I Won’t Let You Down
artist: Alex Clare
chords: Am F C G
---

[Verse]
Don’t let the naïve heart fall
SONG

cat > "$fixture/Alex Clare/Café.md" <<'SONG'
---
title: Café
artist: Alex Clare
chords: D A Bm G
---

[Verse]
A song with café and résumé accents
SONG

cat > "$fixture/Björk/Jóga.md" <<'SONG'
---
title: Jóga
artist: Björk
chords: Em C G D
---

[Verse]
Björk sings Jóga
SONG

cat > "$fixture/Zoë Keating/Über.md" <<'SONG'
---
title: Über
artist: Zoë Keating
chords: C G Am F
---

[Verse]
Über and naïve
SONG

CHORDLIST_DIR="$fixture" \
CHORDLIST_SIMULATOR_CAPTURE="${TMPDIR:-/tmp}/chordlist-viewer-simulator.png" \
CHORDLIST_SIMULATOR_CONTROL_FIFO="$fixture/control.fifo" \
    "$app"
