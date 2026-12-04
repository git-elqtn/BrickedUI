#!/bin/sh
# BrickedUI — Side FN Switch Lighting Toggle (AGB-001 Daylight <-> AGB-001 Dim Room)
# Bind this pak to the physical side FN switch in NextUI Settings > FN Switch.

SDCARD_PATH="${SDCARD_PATH:-/mnt/SDCARD}"
STATE_FILE="$SDCARD_PATH/.userdata/shared/.minui/bricked_fn_light.txt"
GBA_CFG="$SDCARD_PATH/.userdata/tg5040/GBA-mgba/minarch.cfg"
SHADERS_DIR="$SDCARD_PATH/Shaders"
SHOW2="$SDCARD_PATH/.system/tg5040/bin/show2.elf"
LOGO="$SDCARD_PATH/.system/res/logo.png"

MODE="$(cat "$STATE_FILE" 2>/dev/null || echo daylight)"
mkdir -p "$(dirname "$STATE_FILE")" "$(dirname "$GBA_CFG")"

if [ "$MODE" = "daylight" ]; then
    echo "dim" > "$STATE_FILE"
    [ -f "$SHADERS_DIR/brickedui-agb001-dim.cfg" ] && cp "$SHADERS_DIR/brickedui-agb001-dim.cfg" "$GBA_CFG"
    [ -x "$SHOW2" ] && "$SHOW2" --mode=simple --image="$LOGO" --bgcolor=0x14171C --fontcolor=0xFFFFFF --text="AGB-001 Dim Room (Gamma 3.10)" --timeout=2 >/dev/null 2>&1
else
    echo "daylight" > "$STATE_FILE"
    [ -f "$SHADERS_DIR/brickedui-agb001.cfg" ] && cp "$SHADERS_DIR/brickedui-agb001.cfg" "$GBA_CFG"
    [ -x "$SHOW2" ] && "$SHOW2" --mode=simple --image="$LOGO" --bgcolor=0x14171C --fontcolor=0xFFFFFF --text="AGB-001 Daylight (Gamma 2.70)" --timeout=2 >/dev/null 2>&1
fi
exit 0
