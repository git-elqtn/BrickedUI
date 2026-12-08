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

# A fresh 4-digit PIN each time the pak opens: only someone who can see the
# Brick's screen can upload, so other people on the same Wi-Fi cannot.
PIN="$(od -An -N2 -tu2 /dev/urandom 2>/dev/null | tr -d ' ')"
[ -z "$PIN" ] && PIN="$$"
PIN="$(printf '%04d' $((PIN % 10000)))"

SHOW_PID=""
if [ -x "$SHOW2" ]; then
    "$SHOW2" --mode=daemon --image="$LOGO" --bgcolor=0x14171C --fontcolor=0xFFFFFF --text="Wi-Fi Drop: http://$IP:$PORT   PIN $PIN   (Power to exit)" >/dev/null 2>&1 &
    SHOW_PID=$!
fi

python3 - "$ROMS_DIR" "$PORT" "$SDCARD_PATH" "$PIN" << 'PYEOF'
import http.server, os, sys, subprocess, hmac, email.parser, email.policy

roms_dir, port, sdcard, pin = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
EXT_MAP = {'.gba': 'Game Boy Advance (GBA)', '.gbc': 'Game Boy Color (GBC)', '.gb': 'Game Boy (GB)'}
MAX_UPLOAD = 128 * 1024 * 1024   # whole request; the largest GBA ROM is 32 MB

HTML = """<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>
<title>BrickedUI Wi-Fi Drop</title><style>
body{font-family:system-ui;background:#121315;color:#e8ecf2;max-width:520px;margin:40px auto;padding:20px}
.card{background:#1b1e24;border:1px solid #2e3440;border-radius:14px;padding:22px}
h1{margin:0 0 8px;font-size:20px;color:#42d88a}
input,button{width:100%;box-sizing:border-box;margin-top:12px;padding:12px;border-radius:10px;border:1px solid #343c48;background:#121418;color:#fff}
button{background:#22a062;border-color:#42d88a;font-weight:700;cursor:pointer}
</style></head><body><div class=card><h1>BrickedUI Wi-Fi Drop</h1>
<p>Upload .gba, .gbc or .gb ROMs. Enter the PIN shown on the Brick's screen.</p>
<form method=POST enctype=multipart/form-data>
<input name=pin inputmode=numeric autocomplete=off placeholder="PIN from the Brick" required>
<input type=file name=rom accept=".gba,.gbc,.gb" multiple required>
<button type=submit>Upload</button></form></div></body></html>"""

def page(code, msg):
    return code, ("<html><head><meta charset=utf-8></head><body style='background:#121315;color:#e8ecf2;font-family:system-ui;padding:40px'>"
                  "<h2>%s</h2><a style='color:#42d88a' href='/'>Back</a></body></html>" % msg).encode()

def safe_name(name):
    name = os.path.basename((name or '').replace('\\', '/')).strip().lstrip('.')
    return ''.join(c for c in name if c not in '\0/') if name else ''

class Handler(http.server.BaseHTTPRequestHandler):
    def reply(self, code, body):
        self.send_response(code); self.send_header('Content-Type', 'text/html'); self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.reply(200, HTML.encode())

    def do_POST(self):
        try:
            length = int(self.headers.get('Content-Length', '0'))
        except ValueError:
            length = 0
        if length <= 0 or length > MAX_UPLOAD:
            return self.reply(*page(413, 'Upload is empty or too large.'))
        ctype = self.headers.get('Content-Type', '')
        if not ctype.startswith('multipart/form-data'):
            return self.reply(*page(400, 'Unexpected upload format.'))
        body = self.rfile.read(length)
        msg = email.parser.BytesParser(policy=email.policy.HTTP).parsebytes(
            b'Content-Type: ' + ctype.encode() + b'\r\n\r\n' + body)
        fields, files = {}, []
        for part in msg.iter_parts():
            name = part.get_param('name', header='content-disposition')
            fname = part.get_filename()
            data = part.get_payload(decode=True) or b''
            if fname is not None: files.append((fname, data))
            elif name: fields[name] = data.decode('utf-8', 'replace').strip()
        if not hmac.compare_digest(fields.get('pin', ''), pin):
            return self.reply(*page(403, 'Wrong PIN. Check the number on the Brick.'))
        saved, skipped = 0, []
        for fname, data in files:
            fname = safe_name(fname)
            ext = os.path.splitext(fname)[1].lower()
            if not fname or ext not in EXT_MAP or not data:
                skipped.append(fname or '(no name)'); continue
            target_dir = os.path.join(roms_dir, EXT_MAP[ext])
            os.makedirs(target_dir, exist_ok=True)
            tmp = os.path.join(target_dir, '.upload-' + fname)
            with open(tmp, 'wb') as f:
                f.write(data)
            os.replace(tmp, os.path.join(target_dir, fname))
            saved += 1
        scrape = os.path.join(sdcard, 'Tools', 'tg5040', 'Scan & Scrape.pak', 'launch.sh')
        if saved > 0 and os.path.exists(scrape):
            subprocess.Popen(['/bin/sh', scrape])
        note = ' Skipped (not a Game Boy ROM): ' + ', '.join(skipped) if skipped else ''
        self.reply(*page(200, 'Uploaded %d ROM(s), box art is being fetched.%s' % (saved, note)))

http.server.HTTPServer(('0.0.0.0', port), Handler).serve_forever()
PYEOF

[ -n "$SHOW_PID" ] && kill "$SHOW_PID" 2>/dev/null
killall -9 show2.elf 2>/dev/null
exit 0
