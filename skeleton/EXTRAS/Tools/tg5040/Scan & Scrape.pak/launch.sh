#!/bin/sh
# BrickedUI — Scan New Games & Scrape Box Art (No-Auth Libretro Thumbnails)
# Targets NextUI's native artwork path: /mnt/SDCARD/Roms/<System>/.media/<RomName>.png

SDCARD_PATH="${SDCARD_PATH:-/mnt/SDCARD}"
ROMS_DIR="$SDCARD_PATH/Roms"
BASE_URL="https://thumbnails.libretro.com"

say() {
    if command -v show.elf >/dev/null 2>&1; then
        show.elf "$1" &
        SHOW_PID=$!
    else
        echo "[BrickedUI Scrape] $1"
    fi
}

clear_say() {
    [ -n "$SHOW_PID" ] && kill "$SHOW_PID" 2>/dev/null
    SHOW_PID=""
}

map_system() {
    case "$1" in
        *GBA*|*MGBA*) echo "Nintendo - Game Boy Advance" ;;
        *GBC*)        echo "Nintendo - Game Boy Color" ;;
        *GB*)         echo "Nintendo - Game Boy" ;;
        *SFC*|*SNES*) echo "Nintendo - Super Nintendo Entertainment System" ;;
        *FC*|*NES*)   echo "Nintendo - Nintendo Entertainment System" ;;
        *MD*|*GEN*)   echo "Sega - Mega Drive - Genesis" ;;
        *PS*|*PSX*)   echo "Sony - PlayStation" ;;
        *PCE*)        echo "NEC - PC Engine - TurboGrafx 16" ;;
        *GG*)         echo "Sega - Game Gear" ;;
        *NGP*)        echo "SNK - Neo Geo Pocket Color" ;;
        *)            echo "" ;;
    esac
}

url_encode() {
    # Libretro sanitizes &*/:`<>?\|" to _ and percent-encodes spaces/specials
    printf '%s' "$1" | sed \
        -e 's/[&*\/:`<>?\\|"]/_/g' \
        -e 's/%/%25/g' \
        -e 's/ /%20/g' \
        -e 's/(/%28/g' \
        -e 's/)/%29/g' \
        -e 's/,/%2C/g' \
        -e "s/'/%27/g" \
        -e 's/!/%21/g' \
        -e 's/+/%2B/g'
}

fetch_png() {
    url="$1"
    out="$2"
    if command -v curl >/dev/null 2>&1; then
        curl -fsSL --connect-timeout 6 --max-time 15 "$url" -o "$out" && [ -s "$out" ]
    else
        wget -q -T 15 -O "$out" "$url" && [ -s "$out" ]
    fi
}

NEW_FOUND=0
SCRAPED=0
FAILED=0

say "Scanning ROM folders for new games..."

for sys_dir in "$ROMS_DIR"/*; do
    [ -d "$sys_dir" ] || continue
    sys_folder="$(basename "$sys_dir")"
    libretro_sys="$(map_system "$sys_folder")"
    [ -n "$libretro_sys" ] || continue

    media_dir="$sys_dir/.media"
    mkdir -p "$media_dir"
    enc_sys="$(url_encode "$libretro_sys")"

    for rom in "$sys_dir"/*; do
        [ -f "$rom" ] || continue
        fname="$(basename "$rom")"
        case "$fname" in
            .*|*.txt|*.xml|*.png|*.jpg|*.sav|*.srm) continue ;;
        esac
        base="${fname%.*}"
        art_path="$media_dir/$base.png"
        [ -f "$art_path" ] && continue

        NEW_FOUND=$((NEW_FOUND + 1))
        clear_say
        say "Scraping ($NEW_FOUND): $base"

        enc_name="$(url_encode "$base")"
        tmp_png="$art_path.tmp"
        if fetch_png "$BASE_URL/$enc_sys/Named_Boxarts/$enc_name.png" "$tmp_png" || \
           fetch_png "$BASE_URL/$enc_sys/Named_Snaps/$enc_name.png" "$tmp_png"; then
            mv -f "$tmp_png" "$art_path"
            SCRAPED=$((SCRAPED + 1))
        else
            rm -f "$tmp_png"
            FAILED=$((FAILED + 1))
        fi
    done
done

clear_say
say "Scan complete: $SCRAPED scraped, $FAILED missing ($NEW_FOUND new)"
sleep 2
clear_say
exit 0
