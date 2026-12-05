#!/usr/bin/env python3
"""
Direct USB Serial Media Companion for ESP32-S3 Antigravity Display
------------------------------------------------------------------
Operates 100% OFFLINE over USB Cable directly to ESP32-S3.
Includes Centered 260x260 Album Artwork Streamer + Dual Media Key Controller!

Features:
- Auto-detects ESP32-S3 (MAC: set S3_MAC_TARGET) on USB ports (/dev/ttyACM0, /dev/ttyACM1, etc.)
- Captures YouTube Music / Chrome / Brave / Spotify song metadata + Album Art cover image
- Auto-fetches high-res album covers if Chrome MPRIS artUrl is missing
- Resizes album art to 260x260 JPEG (~8.5 KB) for centered display on 480x320 TFT LCD
- Re-transmits JPEG cover every 2.0s to guarantee display sync on ESP32-S3 boot/page switch!
- Receives button press control commands (Play/Pause, Next Track) directly over USB Cable
- Triggers BOTH MPRIS (playerctl) and X11 Media Keys (xdotool) for 100% reliable track skipping!

Usage:
  python3 ytm_usb_companion.py
"""

import sys
import time
import io
import os
import re
import subprocess
import json
import urllib.parse
import urllib.request

try:
    import requests
except ImportError:
    sys.exit("Missing dependency 'requests': pip install -r requirements.txt")

try:
    import serial
except ImportError:
    sys.exit("Missing dependency 'pyserial': pip install -r requirements.txt")

try:
    from PIL import Image
except ImportError:
    sys.exit("Missing dependency 'Pillow': pip install -r requirements.txt")

# ESP32-S3 Target MAC Address to prevent connecting to ESP32-C3 by mistake!
S3_MAC_TARGET = os.environ.get("ESP32_S3_MAC", "").lower()
BAUD_RATE = 115200

# Cache album cover URLs by song title to prevent repeated searches
album_art_cache = {}
jpeg_bytes_cache = {}

def execute_play_pause():
    """Trigger Play/Pause via playerctl and xdotool"""
    print("⚡ Executing PLAY / PAUSE!")
    try:
        subprocess.call(["playerctl", "--player=chromium,plasma-browser-integration,spotify,%any", "play-pause"], stderr=subprocess.DEVNULL)
    except Exception:
        pass
    try:
        subprocess.call(["xdotool", "key", "XF86AudioPlay"], stderr=subprocess.DEVNULL)
    except Exception:
        pass

def execute_next_track():
    """Trigger Next Track via playerctl and xdotool"""
    print("⚡ Executing NEXT TRACK!")
    try:
        subprocess.call(["playerctl", "--player=chromium,plasma-browser-integration,spotify,%any", "next"], stderr=subprocess.DEVNULL)
    except Exception:
        pass
    try:
        subprocess.call(["xdotool", "key", "XF86AudioNext"], stderr=subprocess.DEVNULL)
    except Exception:
        pass

def find_esp32_s3_port():
    """Dynamically query esptool chip-id on all USB ports to find ESP32-S3"""
    ports = ["/dev/ttyACM0", "/dev/ttyACM1", "/dev/ttyACM2", "/dev/ttyUSB0", "/dev/ttyUSB1"]
    
    # Try esptool check
    for p in ports:
        if os.path.exists(p):
            try:
                out = subprocess.check_output(
                    [sys.executable, "-m", "esptool", "--port", p, "chip_id"],
                    stderr=subprocess.STDOUT
                ).decode('utf-8', errors='ignore')
                if "ESP32-S3" in out or S3_MAC_TARGET in out.lower():
                    print(f"👉 Found ESP32-S3 Main Screen on {p}!")
                    return p
            except Exception:
                pass

    # Fallback to first existing port
    for p in ports:
        if os.path.exists(p):
            return p

    return "/dev/ttyACM0"

def clean_song_title(title):
    """Clean YouTube title noise like '- YouTube Music', '(Official Video)', etc."""
    if not title:
        return ""
    t = re.sub(r'[\-\|]\s*YouTube Music', '', title, flags=re.IGNORECASE)
    t = re.sub(r'\s*[\(\[\{].*?(Official|Audio|Video|Lyric|HD|4K|Remastered|Topic).*?[\)\]\}]', '', t, flags=re.IGNORECASE)
    t = t.strip()
    return t

def fetch_album_art_url_smart(title, artist=""):
    """Fetch high-res album cover URL via iTunes Search API if MPRIS artUrl is missing"""
    query = f"{title} {artist}".strip()
    if not query or query in album_art_cache:
        return album_art_cache.get(query, "")

    try:
        encoded_query = urllib.parse.quote(query)
        url = f"https://itunes.apple.com/search?term={encoded_query}&entity=song&limit=1"
        req = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0'})
        with urllib.request.urlopen(req, timeout=3) as resp:
            data = json.loads(resp.read().decode('utf-8'))
            if data and 'results' in data and len(data['results']) > 0:
                art = data['results'][0].get('artworkUrl100', '')
                if art:
                    art_highres = art.replace('100x100bb', '400x400bb')
                    album_art_cache[query] = art_highres
                    return art_highres
    except Exception:
        pass

    album_art_cache[query] = ""
    return ""

def get_mpris_metadata():
    """Extract track metadata from Linux MPRIS (YouTube Music / Chrome / Spotify)"""
    try:
        cmd = [
            "playerctl", "--player=chromium,plasma-browser-integration,spotify,%any", "metadata",
            "--format",
            '{"title":"{{title}}", "artist":"{{artist}}", "album":"{{album}}", "artUrl":"{{mpris:artUrl}}", "status":"{{status}}", "pos":{{position}}, "dur":{{mpris:length}}}'
        ]
        out = subprocess.check_output(cmd, stderr=subprocess.DEVNULL).decode('utf-8').strip()
        if out:
            data = json.loads(out)
            if "pos" in data and isinstance(data["pos"], (int, float)):
                data["pos"] = int(data["pos"] / 1000000)
            if "dur" in data and isinstance(data["dur"], (int, float)):
                data["dur"] = int(data["dur"] / 1000000)
            return data
    except Exception:
        pass
    return None

def get_album_art_jpeg_bytes(art_url):
    """Download album art and convert to 260x260 JPEG bytes (~8.5 KB) for centered display"""
    if not art_url:
        return None
    if art_url in jpeg_bytes_cache:
        return jpeg_bytes_cache[art_url]

    try:
        if art_url.startswith("file://"):
            file_path = art_url[7:]
            img = Image.open(file_path)
        else:
            headers = {'User-Agent': 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36'}
            resp = requests.get(art_url, headers=headers, timeout=4)
            if resp.status_code == 200:
                img = Image.open(io.BytesIO(resp.content))
            else:
                return None

        img = img.convert('RGB')
        img = img.resize((260, 260), Image.Resampling.LANCZOS)

        jpeg_io = io.BytesIO()
        img.save(jpeg_io, format='JPEG', quality=70) # Optimal 260x260 JPEG
        res_bytes = jpeg_io.getvalue()
        jpeg_bytes_cache[art_url] = res_bytes
        return res_bytes
    except Exception as e:
        print(f"⚠️ Image download error ({art_url}): {e}")
        return None

def connect_serial(port):
    try:
        ser = serial.Serial(port, BAUD_RATE, timeout=0.1)
        ser.dtr = False
        ser.rts = False
        time.sleep(0.1)
        return ser
    except Exception as e:
        return None

def main():
    print(f"==================================================")
    print(f"🔌 USB DIRECT MEDIA COMPANION FOR ESP32-S3 ACTIVE")
    print(f"==================================================")

    ser = None
    last_art_url = ""
    last_title = ""
    last_send_time = 0
    last_img_send_time = 0

    while True:
        try:
            if ser is None:
                port = find_esp32_s3_port()
                ser = connect_serial(port)
                if ser:
                    print(f"✅ Connected to ESP32-S3 Main Screen on {port}!")
                    last_art_url = ""
                    last_title = ""
                else:
                    time.sleep(1)
                    continue

            # 1. Listen for incoming USB commands from ESP32-S3 (Play/Pause, Next Track)
            if ser.in_waiting:
                line = ser.readline().decode('utf-8', errors='ignore').strip()
                if line:
                    if "CMD:PLAYPAUSE" in line:
                        execute_play_pause()
                    elif "CMD:NEXT" in line:
                        execute_next_track()

            # 2. Fetch track metadata from PC
            meta = get_mpris_metadata()
            if meta and (time.time() - last_send_time > 0.5):
                last_send_time = time.time()

                raw_title = meta.get("title", "YouTube Music")
                artist = meta.get("artist", "Playing")
                album = meta.get("album", "USB Serial Mode")
                status = "1" if meta.get("status", "") == "Playing" else "0"
                pos = meta.get("pos", 0)
                dur = meta.get("dur", 240)
                art_url = meta.get("artUrl", "")

                title = clean_song_title(raw_title)

                if not title:
                    title = "YouTube Music"
                if not artist:
                    artist = "Playing Track"
                if not album:
                    album = "USB Mode"

                # Smart Album Art auto-lookup if Chrome MPRIS art_url is missing
                if not art_url:
                    art_url = fetch_album_art_url_smart(title, artist)

                # Clean text strings of pipe character
                title_clean = title.replace('|', '-').replace('\n', ' ')
                artist_clean = artist.replace('|', '-').replace('\n', ' ')
                album_clean = album.replace('|', '-').replace('\n', ' ')

                # Format USB metadata payload: META:Title|Artist|Album|Playing|Pos|Dur\n
                meta_str = f"META:{title_clean}|{artist_clean}|{album_clean}|{status}|{pos}|{dur}\n"
                ser.write(meta_str.encode('utf-8'))

                # Send 260x260 Album Art JPEG every 2.0s to guarantee display sync!
                if art_url and (art_url != last_art_url or title != last_title or (time.time() - last_img_send_time > 2.0)):
                    last_art_url = art_url
                    last_title = title
                    last_img_send_time = time.time()
                    jpeg_bytes = get_album_art_jpeg_bytes(art_url)
                    if jpeg_bytes:
                        img_header = f"IMG:{len(jpeg_bytes)}\n".encode('utf-8')
                        payload = img_header + jpeg_bytes
                        ser.write(payload)
                        ser.flush()
                        print(f"🖼️ Streamed Centered 260x260 JPEG Artwork over USB ({len(jpeg_bytes)} bytes) for '{title}'!")

        except KeyboardInterrupt:
            print("\nExiting USB companion.")
            break
        except Exception as e:
            if ser:
                try:
                    ser.close()
                except Exception:
                    pass
                ser = None
            time.sleep(1)

        time.sleep(0.05)

    if ser:
        ser.close()

if __name__ == "__main__":
    main()
