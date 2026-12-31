"""Black-Box-Tests der Kasse (Pico 1) über HTTP – Testumgebung.

Zwei Ziele (Anleitung: test/api/README.md):

* Simulator (Standard): Für JEDEN Testfall wird der Kasse-Simulator
  (.pio/kasse-sim/kasse-sim.exe, gebaut mit test/sim/build-sim.bat) frisch
  gestartet. Jeder Test beginnt also mit leerem Parkhaus, leerem Protokoll und
  Uhr bei 0 – die Tests sind wiederholbar und unabhängig von der Reihenfolge.
  Parkdauern werden über den nur im Simulator vorhandenen Endpunkt
  POST /sim/advance vorgestellt.

* Echter Pico: KASSE_URL=http://192.168.42.1 setzen (Notebook im WLAN
  "Parkhaus-M450", Kasse vorher neu starten). Statt die Uhr vorzustellen,
  wird gewartet. Jeder Test meldet seine Fahrzeuge am Ende als ausgefahren,
  damit der nächste Test wieder freie Plätze hat.
"""

import os
import socket
import subprocess
import time
import uuid
from pathlib import Path

import pytest
import requests

ROOT = Path(__file__).resolve().parents[2]
SIM_EXE = Path(os.environ.get("KASSE_SIM", ROOT / ".pio" / "kasse-sim" / "kasse-sim.exe"))
KASSE_URL = os.environ.get("KASSE_URL", "").rstrip("/")
TIMEOUT_S = 3.0

# Testkonfiguration (include/Config.h, PARK_TEST_CONFIG = 1)
CAPACITY = 3
MINUTE_MS = 60_000
FREE_MS = 1 * MINUTE_MS  # Freigrenze
GRACE_MS = 2 * MINUTE_MS  # Karenzzeit nach Bezahlung
PRICE_PER_MINUTE = 100  # Rappen


def parse(text):
    """Antwort "key=value\\n…" → dict (Reihenfolge bleibt erhalten)."""
    fields = {}
    for line in text.split("\n"):
        if line == "":
            continue
        key, sep, value = line.partition("=")
        assert sep == "=", f"Zeile ohne '=': {line!r}"
        assert key not in fields, f"Feld doppelt: {key}"
        fields[key] = value
    return fields


class Kasse:
    """Zugriff auf die Kasse wie Pico 2 (Formular rein, key=value raus)."""

    def __init__(self, base, simulated):
        self.base = base
        self.simulated = simulated
        self.entered = []  # zum Aufräumen auf dem echten Pico

    @staticmethod
    def new_rid():
        return "t-" + uuid.uuid4().hex[:12]

    def request(self, method, path, data=None, headers=None, **kwargs):
        return requests.request(method, self.base + path, data=data, headers=headers, timeout=TIMEOUT_S, **kwargs)

    def post(self, path, rid="auto", **params):
        """POST mit Formularparametern. rid: "auto" = neue eindeutige ID, None = ohne rid."""
        if rid == "auto":
            rid = self.new_rid()
        if rid is not None:
            params["rid"] = rid
        return self.request("POST", path, data=params)

    def entry(self, plate=None, **params):
        if plate is not None:
            params["plate"] = plate
        r = self.post("/api/entry", **params)
        if r.status_code == 200 and parse(r.text).get("result") == "GRANTED":
            self.entered.append(parse(r.text)["id"])
        return r

    def exit_check(self, plate, **params):
        return self.post("/api/exit/check", plate=plate, **params)

    def confirm(self, plate, **params):
        return self.post("/api/exit/confirm", plate=plate, **params)

    def abort(self, plate, **params):
        return self.post("/api/exit/abort", plate=plate, **params)

    def status(self):
        return parse(self.request("GET", "/api/status").text)

    def pay(self, plate, amount=""):
        """Bezahlen wie an der Weboberfläche der Kasse (JSON-Antwort)."""
        r = self.request("POST", "/ui/pay", data={"plate": plate, "amount": amount, "rid": self.new_rid()})
        assert r.status_code == 200
        return r.json()

    def log_csv(self):
        return self.request("GET", "/log.csv").text

    def advance(self, ms):
        """Parkdauer vergehen lassen: Simulator → Uhr vorstellen, Pico → warten."""
        if self.simulated:
            r = self.request("POST", f"/sim/advance?ms={ms}")
            assert r.status_code == 200
        else:
            time.sleep(ms / 1000)

    def cleanup(self):
        for plate in self.entered:
            try:
                self.confirm(plate)
            except requests.RequestException:
                pass


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@pytest.fixture
def kasse():
    if KASSE_URL:
        k = Kasse(KASSE_URL, simulated=False)
        yield k
        k.cleanup()
        return

    if not SIM_EXE.exists():
        pytest.exit(f"Simulator fehlt: {SIM_EXE} – zuerst test\\sim\\build-sim.bat ausführen", returncode=2)
    port = free_port()
    proc = subprocess.Popen([str(SIM_EXE), str(port)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    k = Kasse(f"http://127.0.0.1:{port}", simulated=True)
    deadline = time.monotonic() + 5
    while True:
        try:
            if k.request("GET", "/api/status").status_code == 200:
                break
        except requests.ConnectionError:
            pass
        if time.monotonic() > deadline:
            proc.kill()
            pytest.fail("Simulator startet nicht")
        time.sleep(0.05)
    yield k
    proc.kill()
    proc.wait()


def pytest_report_header(config):
    target = KASSE_URL or f"Simulator {SIM_EXE}"
    return f"Kasse: {target}"
