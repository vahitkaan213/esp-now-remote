#!/usr/bin/env python3
"""
YouTube Music & Media Companion for ESP32-S3 Antigravity Display
----------------------------------------------------------------
Captures current song title, artist, album, progress, and album cover image
from YouTube Music / Chrome / Brave / Firefox / Spotify on Linux
and streams live metadata + JPEG album art to ESP32-S3 over Wi-Fi!

Usage:
  python3 ytm_companion.py
"""

import os
import sys
import time
import io
import urllib.request
import subprocess
import json

try:
    from PIL import Image
except ImportError:
    sys.exit("Missing dependency 'Pillow': pip install -r requirements.txt")

# ESP32-S3 Target IP Address
ESP32_IP = os.environ.get("ESP32_IP", "esp32.local")
API_NOWPLAYING = f"http://{ESP32_IP}/api/nowplaying"
API_ALBUMART = f"http://{ESP32_IP}/api/albumart"

last_art_url = ""
last_title = ""

def get_mpris_metadata():
    """Extract live track metadata from Linux MPRIS (Chrome / Brave / Firefox / Spotify / YTM)"""
    try:
        cmd = [
            "playerctl", "metadata",
            "--format",
            '{"title":"{{title}}", "artist":"{{artist}}", "album":"{{album}}", "artUrl":"{{mpris:artUrl}}", "status":"{{status}}", "pos":{{position}}, "dur":{{mpris:length}}}'
        ]
        out = subprocess.check_output(cmd, stderr=subprocess.DEVNULL).decode('utf-8').strip()
        if out:
            data = json.loads(out)
            # Convert microsecond positions to seconds
            if "pos" in data and isinstance(data["pos"], (int, float)):
                data["pos"] = int(data["pos"] / 1000000)
            if "dur" in data and isinstance(data["dur"], (int, float)):
                data["dur"] = int(data["dur"] / 1000000)
            return data
    except Exception:
        pass
    return None

def send_metadata_to_esp32(meta):
    """Send track metadata to ESP32-S3 and check for remote control actions"""
    global last_art_url, last_title
    if not meta:
        return

    title = meta.get("title", "YouTube Music")
    artist = meta.get("artist", "Playing")
    album = meta.get("album", "Orange Swiatlowod")
    status = meta.get("status", "Playing")
    pos = meta.get("pos", 0)
    dur = meta.get("dur", 240)
    art_url = meta.get("artUrl", "")

    # URL encode parameters
    params = urllib.parse.urlencode({
        "title": title,
        "artist": artist,
        "album": album,
        "playing": "1" if status == "Playing" else "0",
        "pos": pos,
        "dur": dur
    }).encode('utf-8')

    try:
        req = urllib.request.Request(API_NOWPLAYING, data=params, headers={'Content-Type': 'application/x-www-form-urlencoded'})
        with urllib.request.urlopen(req, timeout=1.5) as resp:
            body = resp.read().decode('utf-8')
            res_json = json.loads(body)
            action = res_json.get("action", "")

            # Execute Remote Media Actions (Play/Pause, Next)
            if action == "playpause":
                print("⚡ Executing Remote Play/Pause!")
                subprocess.call(["playerctl", "play-pause"])
            elif action == "next":
                print("⚡ Executing Remote Next Track!")
                subprocess.call(["playerctl", "next"])

    except Exception as e:
        print(f"⚠️ Error sending metadata to ESP32 ({ESP32_IP}): {e}")

    # Send Album Art if changed
    if art_url and (art_url != last_art_url or title != last_title):
        last_art_url = art_url
        last_title = title
        upload_album_art(art_url)

def upload_album_art(art_url):
    """Download, resize to 180x180 JPEG, and upload to ESP32-S3"""
    try:
        print(f"🖼️ Fetching new Album Art: {art_url}")
        
        # Handle file:// or http:// URLs
        if art_url.startswith("file://"):
            file_path = art_url[7:]
            img = Image.open(file_path)
        else:
            req = urllib.request.Request(art_url, headers={'User-Agent': 'Mozilla/5.0'})
            with urllib.request.urlopen(req, timeout=4) as response:
                img_data = response.read()
                img = Image.open(io.BytesIO(img_data))

        # Convert RGB and resize to 180x180
        img = img.convert('RGB')
        img = img.resize((180, 180), Image.Resampling.LANCZOS)

        # Compress as JPEG
        jpeg_io = io.BytesIO()
        img.save(jpeg_io, format='JPEG', quality=85)
        jpeg_bytes = jpeg_io.getvalue()

        # Send binary JPEG payload to ESP32-S3 /api/albumart
        req = urllib.request.Request(API_ALBUMART, data=jpeg_bytes, headers={'Content-Type': 'application/octet-stream'})
        with urllib.request.urlopen(req, timeout=3) as resp:
            print(f"✅ Album Art uploaded ({len(jpeg_bytes)} bytes)!")

    except Exception as e:
        print(f"⚠️ Failed to upload album art: {e}")

def main():
    print(f"🎵 YouTube Music & Media Companion for ESP32-S3 ({ESP32_IP}) Active!")
    print("Press Ctrl+C to stop.")

    while True:
        try:
            meta = get_mpris_metadata()
            if meta:
                send_metadata_to_esp32(meta)
            else:
                # Fallback check
                send_metadata_to_esp32({
                    "title": "YouTube Music Active",
                    "artist": "Play music on PC",
                    "album": "Antigravity Control Unit",
                    "status": "Stopped",
                    "pos": 0,
                    "dur": 100
                })
        except KeyboardInterrupt:
            print("\nExiting companion service.")
            break
        except Exception as e:
            print(f"Loop error: {e}")

        time.sleep(1.0) # Poll every 1 second

if __name__ == "__main__":
    main()
