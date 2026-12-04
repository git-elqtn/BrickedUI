#!/bin/sh
# BrickedUI — Scan New Games & Scrape Box Art (No-Auth Libretro Thumbnails)
# Targets NextUI's native artwork path: /mnt/SDCARD/Roms/<System>/.media/<RomName>.png

SDCARD_PATH="${SDCARD_PATH:-/mnt/SDCARD}"
ROMS_DIR="$SDCARD_PATH/Roms"
BASE_URL="https://thumbnails.libretro.com"
SHOW2="$SDCARD_PATH/.system/tg5040/bin/show2.elf"
LOGO="$SDCARD_PATH/.system/res/logo.png"
FIFO="/tmp/show2.fifo"

SHOW_PID=""

clear_say() {
    if [ -p "$FIFO" ]; then
        printf 'QUIT\n' > "$FIFO" 2>/dev/null &
        sleep 0.2
    fi
    if [ -n "$SHOW_PID" ]; then
        kill -9 "$SHOW_PID" 2>/dev/null
        SHOW_PID=""
    fi
    killall -9 show2.elf 2>/dev/null
    rm -f "$FIFO"
}
trap clear_say EXIT INT TERM

start_ui() {
    killall -9 show2.elf 2>/dev/null
    rm -f "$FIFO"
    if [ -x "$SHOW2" ]; then
        "$SHOW2" --mode=daemon --image="$LOGO" --bgcolor=0x000000 --fontcolor=0xFFFFFF --text="$1" --progress=-1 >/dev/null 2>&1 &
        SHOW_PID=$!
        i=0
        while [ ! -p "$FIFO" ] && [ "$i" -lt 20 ]; do
            sleep 0.1
            i=$((i + 1))
        done
    else
        echo "[BrickedUI Scrape] $1"
    fi
}

say() {
    msg="$1"
    pct="${2:--1}"
    if [ -p "$FIFO" ]; then
        printf 'TEXT:%s\nPROGRESS:%s\n' "$msg" "$pct" > "$FIFO" 2>/dev/null
    else
        echo "[BrickedUI Scrape] $msg ($pct%)"
    fi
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
        curl -k -4 -fsSL --connect-timeout 4 --max-time 10 "$url" -o "$out" && [ -s "$out" ]
    else
        wget --no-check-certificate -q -T 10 -O "$out" "$url" && [ -s "$out" ]
    fi
}

start_ui "Checking Wi-Fi & scanning ROMs..."

# Fast local interface check first so offline mode never stalls on DNS
if ! ip addr show wlan0 2>/dev/null | grep -q "inet "; then
    say "Wi-Fi not connected — connect in Settings" 0
    sleep 3
    exit 1
fi

# Quick HTTPS reachability check (IPv4 + -k for embedded CA stores)
if command -v curl >/dev/null 2>&1; then
    if ! curl -k -4 -fsSI --connect-timeout 4 --max-time 6 "$BASE_URL/" >/dev/null 2>&1; then
        say "Can't reach Libretro — check Wi-Fi" 0
        sleep 3
        exit 1
    fi
fi

# Count total missing artworks first for real progress percentage
TOTAL_NEW=0
for sys_dir in "$ROMS_DIR"/*; do
    [ -d "$sys_dir" ] || continue
    [ -n "$(map_system "$(basename "$sys_dir")")" ] || continue
    media_dir="$sys_dir/.media"
    for rom in "$sys_dir"/*; do
        [ -f "$rom" ] || continue
        fname="$(basename "$rom")"
        case "$fname" in
            .*|*.txt|*.xml|*.png|*.jpg|*.sav|*.srm|*[Bb][Ii][Oo][Ss]*|scph*|disksys.rom) continue ;;
        esac
        base="${fname%.*}"
        [ -f "$media_dir/$base.png" ] && continue
        TOTAL_NEW=$((TOTAL_NEW + 1))
    done
done

if [ "$TOTAL_NEW" -eq 0 ]; then
    say "All games already have box art!" 100
    sleep 2
    exit 0
fi

DONE=0
SCRAPED=0
FAILED=0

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
            .*|*.txt|*.xml|*.png|*.jpg|*.sav|*.srm|*[Bb][Ii][Oo][Ss]*|scph*|disksys.rom) continue ;;
        esac
        base="${fname%.*}"
        art_path="$media_dir/$base.png"
        [ -f "$art_path" ] && continue

        DONE=$((DONE + 1))
        PCT=$((DONE * 100 / TOTAL_NEW))
        say "Scraping $DONE/$TOTAL_NEW: $base" "$PCT"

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

say "Done! $SCRAPED scraped, $FAILED missing" 100
sleep 2
exit 0
