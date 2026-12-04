#!/bin/sh
# BrickedUI — Side FN Switch Lighting Toggle (AGB-001 Daylight <-> AGB-001 Dim Room)
# Bind this pak to the physical side FN switch in NextUI Settings > FN Switch.

SDCARD_PATH="${SDCARD_PATH:-/mnt/SDCARD}"
STATE_FILE="$SDCARD_PATH/.userdata/shared/.minui/bricked_fn_light.txt"
GBA_CFG="$SDCARD_PATH/.userdata/tg5040/GBA-mgba/minarch.cfg"
SHADERS_DIR="$SDCARD_PATH/Shaders"

MODE="$(cat "$STATE_FILE" 2>/dev/null || echo daylight)"
mkdir -p "$(dirname "$STATE_FILE")" "$(dirname "$GBA_CFG")"

if [ "$MODE" = "daylight" ]; then
    echo "dim" > "$STATE_FILE"
    [ -f "$SHADERS_DIR/brickedui-agb001-dim.cfg" ] && cp "$SHADERS_DIR/brickedui-agb001-dim.cfg" "$GBA_CFG"
    command -v show.elf >/dev/null 2>&1 && (show.elf "AGB-001 Dim Room (Gamma 3.10)" & sleep 1; kill $! 2>/dev/null)
else
    echo "daylight" > "$STATE_FILE"
    [ -f "$SHADERS_DIR/brickedui-agb001.cfg" ] && cp "$SHADERS_DIR/brickedui-agb001.cfg" "$GBA_CFG"
    command -v show.elf >/dev/null 2>&1 && (show.elf "AGB-001 Daylight (Gamma 2.70)" & sleep 1; kill $! 2>/dev/null)
fi
exit 0
