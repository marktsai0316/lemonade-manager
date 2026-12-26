"""Pretend to be several Lemonade servers on this PC, for trying the scanner.

    python tools/fake_servers.py

Beacons stay inside this PC (127.255.255.255 is the loopback broadcast address). Ctrl+C stops it.
gpu-workstation asks for an API key: demo-key
"""

import json
import random
import socket
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def model(name, kind, device, busy=False):
    return {"model_name": name, "type": kind, "device": device, "is_busy": busy}


SERVERS = [  # hostname, port, API key, loaded models (None = refuses connections)
    ("會議室電腦", 23301, "", []),
    ("gpu-workstation", 23302, "demo-key", [
        model("Qwen3.5-35B-A3B-GGUF", "llm", "gpu", busy=True),
        model("SDXL-Turbo", "image", "gpu"),
        model("Whisper-Large-v3-Turbo", "transcription", "npu"),
    ]),
    ("localhost-only", 23303, "", None),
]


def system_stats(busy):
    if not busy:
        return {"cpu_percent": 3.0, "memory_gb": 9.4, "gpu_percent": None, "vram_gb": None, "gpus": [], "npu_percent": None}
    return {"cpu_percent": random.uniform(20, 40), "memory_gb": 41.2, "gpu_percent": random.uniform(85, 99),
            "vram_gb": 27.8, "gpus": [], "npu_percent": random.uniform(5, 15)}


def stats(busy):
    if not busy:
        return {"tokens_per_second": 0.0, "time_to_first_token": 0.0, "request_count_total": 0,
                "live": {"active_requests": 0}}
    return {"tokens_per_second": 48.62, "time_to_first_token": 0.184, "request_count_total": 12840,
            "live": {"active_requests": 2}}


def handler(key, models):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if key and self.headers.get("Authorization") != f"Bearer {key}":
                self.reply(401, {"error": "Invalid or missing API key"})
            elif self.path == "/v1/health":
                self.reply(200, {"status": "ok", "version": "2026.52.0", "all_models_loaded": models})
            elif self.path == "/v1/system-stats":
                self.reply(200, system_stats(bool(models)))
            elif self.path == "/v1/system-info":
                self.reply(200, {"OS Version": "Ubuntu 26.04", "Processor": "AMD Ryzen AI Max+ 395",
                                 "Physical Memory": "128.00 GB",
                                 "model_storage": {"free_bytes": 614608285696, "total_bytes": 2013755310080}})
            elif self.path == "/v1/stats":
                self.reply(200, stats(bool(models)))
            else:
                self.reply(404, {"error": "Not found"})

        def reply(self, status, value):
            body = json.dumps(value).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    return Handler


for _, port, key, models in SERVERS:
    if models is not None:
        server = ThreadingHTTPServer(("127.0.0.1", port), handler(key, models))
        threading.Thread(target=server.serve_forever, daemon=True).start()

sender = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sender.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
print("Sending beacons every 2 s, press Ctrl+C to stop", flush=True)
try:
    while True:
        for hostname, port, *_ in SERVERS:
            beacon = {"service": "lemonade", "hostname": hostname, "url": f"http://127.0.0.1:{port}/api/v1/"}
            sender.sendto(json.dumps(beacon).encode(), ("127.255.255.255", 13305))
        time.sleep(2)
except KeyboardInterrupt:
    pass
