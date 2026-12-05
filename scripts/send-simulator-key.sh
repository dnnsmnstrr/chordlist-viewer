#!/bin/sh
set -eu

key=${1:?Usage: send-simulator-key.sh <key>}
session_file="${TMPDIR:-/tmp}/chordlist-viewer-simulator-path"
if [ ! -f "$session_file" ]; then
    echo "No simulator fixture session is running." >&2
    exit 1
fi
fixture=$(cat "$session_file")
fifo="$fixture/control.fifo"
if [ ! -p "$fifo" ]; then
    echo "Simulator control channel is not ready." >&2
    exit 1
fi
printf '%s\n' "$key" > "$fifo"
