#!/bin/sh
# BrickedUI — Wi-Fi ROM Drop + Auto-Scrape (Local HTTP Uploader on Port 8080)
# Drag-and-drop .gba/.gbc/.gb ROMs from your Mac/phone browser, then auto-scrapes via Libretro!

SDCARD_PATH="${SDCARD_PATH:-/mnt/SDCARD}"
ROMS_DIR="$SDCARD_PATH/Roms"
SHOW2="$SDCARD_PATH/.system/tg5040/bin/show2.elf"
LOGO="$SDCARD_PATH/.system/res/logo.png"
PORT=8080
IP="$(ip -4 addr show wlan0 2>/dev/null | awk '/inet /{print $2}' | cut -d/ -f1 | head -n1)"
[ -z "$IP" ] && IP="trimui-brick.local"

SHOW_PID=""
if [ -x "$SHOW2" ]; then
    "$SHOW2" --mode=daemon --image="$LOGO" --bgcolor=0x14171C --fontcolor=0xFFFFFF --text="Wi-Fi Drop: http://$IP:$PORT  (Power to Reboot/Exit)" >/dev/null 2>&1 &
    SHOW_PID=$!
fi

python3 - "$ROMS_DIR" "$PORT" "$SDCARD_PATH" << 'PYEOF'
import http.server, os, sys, subprocess, cgi

roms_dir, port, sdcard = sys.argv[1], int(sys.argv[2]), sys.argv[3]
EXT_MAP = {'.gba': 'Game Boy Advance (GBA)', '.gbc': 'Game Boy Color (GBC)', '.gb': 'Game Boy (GB)'}

HTML = """<!doctype html><html><head><meta name=viewport content='width=device-width,initial-scale=1'>
<title>BrickedUI Wi-Fi Drop</title><style>
body{font-family:system-ui;background:#121315;color:#e8ecf2;max-width:520px;margin:40px auto;padding:20px}
.card{background:#1b1e24;border:1px solid #2e3440;border-radius:14px;padding:22px}
h1{margin:0 0 8px;font-size:20px;color:#42d88a}
input,button{width:100%;margin-top:12px;padding:12px;border-radius:10px;border:1px solid #343c48;background:#121418;color:#fff}
button{background:#22a062;border-color:#42d88a;font-weight:700;cursor:pointer}
</style></head><body><div class=card><h1>BrickedUI Wi-Fi Drop</h1>
<p>Drop .gba / .gbc / .gb ROMs. Box art auto-scrapes via Libretro (no auth).</p>
<form method=POST enctype=multipart/form-data><input type=file name=rom multiple required>
<button type=submit>Upload &amp; Auto-Scrape</button></form></div></body></html>"""

class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200); self.send_header('Content-Type', 'text/html'); self.end_headers()
        self.wfile.write(HTML.encode())
    def do_POST(self):
        form = cgi.FieldStorage(fp=self.rfile, headers=self.headers, environ={'REQUEST_METHOD':'POST'})
        items = form['rom'] if isinstance(form['rom'], list) else [form['rom']]
        saved = 0
        for item in items:
            if not getattr(item, 'filename', None): continue
            fname = os.path.basename(item.filename)
            ext = os.path.splitext(fname)[1].lower()
            target_dir = os.path.join(roms_dir, EXT_MAP.get(ext, 'Game Boy Advance (GBA)'))
            os.makedirs(target_dir, exist_ok=True)
            with open(os.path.join(target_dir, fname), 'wb') as f:
                f.write(item.file.read())
            saved += 1
        scrape = os.path.join(sdcard, 'Tools', 'tg5040', 'Scan & Scrape.pak', 'launch.sh')
        if saved > 0 and os.path.exists(scrape):
            subprocess.Popen(['/bin/sh', scrape])
        self.send_response(200); self.send_header('Content-Type', 'text/html'); self.end_headers()
        self.wfile.write(f"<html><body style='background:#121315;color:#42d88a;font-family:system-ui;padding:40px'><h2>Uploaded {saved} ROM(s) &amp; started Libretro Scrape!</h2><a style='color:#fff' href='/'>Upload more</a></body></html>".encode())

http.server.HTTPServer(('0.0.0.0', port), Handler).serve_forever()
PYEOF

[ -n "$SHOW_PID" ] && kill "$SHOW_PID" 2>/dev/null
killall -9 show2.elf 2>/dev/null
exit 0
