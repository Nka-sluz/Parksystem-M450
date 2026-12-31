"""Black-Box-Tests der Server-Seite (Kasse, Pico 1) über HTTP.

Testfälle ST-01 … ST-43, Spezifikation: docs/HTTP-Protokoll.md bzw. Abgabe A07-01 (PDF), Abschnitt 1.
Kategorien wie im Auftrag: Positiv, Negativ, Grenzwerte, Format, Robustheit.
"""

import re
import threading
import time

import pytest
import requests

from conftest import CAPACITY, FREE_MS, GRACE_MS, PRICE_PER_MINUTE, parse

API_TYPE = "text/plain; charset=utf-8"
NUMBER = re.compile(r"^[0-9]+$")


def ok(r, **expected):
    """HTTP 200 + Felder wie erwartet; liefert die Felder."""
    assert r.status_code == 200, f"HTTP {r.status_code}: {r.text!r}"
    fields = parse(r.text)
    for key, value in expected.items():
        assert fields.get(key) == str(value), f"{key}={fields.get(key)!r}, erwartet {value!r} – {fields}"
    return fields


# ---------------------------------------------------------------------------
#  Positivtests
# ---------------------------------------------------------------------------


def test_st01_einfahrt_gueltiges_kennzeichen(kasse):
    """ST-01 Einfahrt mit gültigem Kennzeichen → GRANTED, Platz belegt (US1)."""
    ok(kasse.entry("ZH-100001"), result="GRANTED", reason="NONE", id="ZH-100001", free=CAPACITY - 1)
    assert kasse.status()["occupied"] == "1"


def test_st02_eingefahren_nicht_bezahlt(kasse):
    """ST-02 Eingefahren, nicht bezahlt, Parkdauer 1:01 → DENIED UNPAID, due=200 (US3, US5)."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS + 1000)
    ok(kasse.exit_check("ZH-100001"), result="DENIED", reason="UNPAID", id="ZH-100001", due=2 * PRICE_PER_MINUTE)


def test_st03_innerhalb_freigrenze(kasse):
    """ST-03 Eingefahren, innerhalb der Freigrenze (< 1 min) → OPEN, due=0 (US3, US5)."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS - 2000)
    ok(kasse.exit_check("ZH-100001"), result="OPEN", reason="NONE", due=0)


def test_st04_bezahlt(kasse):
    """ST-04 Bezahlt → OPEN, due=0 (US4, US5)."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS + 1000)
    assert kasse.pay("ZH-100001")["ok"] is True
    ok(kasse.exit_check("ZH-100001"), result="OPEN", reason="NONE", id="ZH-100001", due=0)


def test_st05_ausfahrt_bestaetigen(kasse):
    """ST-05 Durchfahrt bestätigt → OK, Platz wieder frei (US5, US6)."""
    kasse.entry("ZH-100001")
    ok(kasse.exit_check("ZH-100001"), result="OPEN")
    ok(kasse.confirm("ZH-100001"), result="OK", reason="NONE", free=CAPACITY)
    assert kasse.status()["occupied"] == "0"


def test_st06_manuelle_abfertigung(kasse):
    """ST-06 Manuelle Einfahrt (manual=1, ohne plate) → Ersatz-ID; Ausfahrt mit Ersatz-ID (US8)."""
    ok(kasse.entry(manual="1"), result="GRANTED", id="MANUAL-1")
    ok(kasse.entry(manual="1"), result="GRANTED", id="MANUAL-2")
    ok(kasse.exit_check("manual-1", manual="1"), result="OPEN", id="MANUAL-1")
    ok(kasse.confirm("MANUAL-1", manual="1"), result="OK")


def test_st07_status(kasse):
    """ST-07 GET /api/status → Kapazität, belegt, frei stimmen überein (US6)."""
    ok(kasse.request("GET", "/api/status"), result="OK", capacity=CAPACITY, occupied=0, free=CAPACITY)
    kasse.entry("ZH-100001")
    kasse.entry("BE-12345")
    ok(kasse.request("GET", "/api/status"), occupied=2, free=CAPACITY - 2)


def test_st08_ausfahrt_abgebrochen(kasse):
    """ST-08 /api/exit/abort → OK, Fahrzeug bleibt im Parkhaus, Protokolleintrag."""
    kasse.entry("ZH-100001")
    ok(kasse.abort("ZH-100001"), result="OK")
    assert kasse.status()["occupied"] == "1"
    assert "AUSFAHRT_ABGEBROCHEN;ZH-100001" in kasse.log_csv()


def test_st09_karenzzeit_ueberschritten(kasse):
    """ST-09 Bezahlt, Karenzzeit 2 min überschritten → DENIED UNPAID mit Nachzahlung (US4)."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS + 1000)  # 1:01 → CHF 2.00
    kasse.pay("ZH-100001")
    kasse.advance(GRACE_MS + 1000)  # 3:02 → CHF 4.00, bezahlt 2.00
    ok(kasse.exit_check("ZH-100001"), result="DENIED", reason="UNPAID", due=2 * PRICE_PER_MINUTE)


# ---------------------------------------------------------------------------
#  Negativtests
# ---------------------------------------------------------------------------


def test_st10_doppelte_einfahrt(kasse):
    """ST-10 Gleiches Kennzeichen zweimal (neue rid) → DENIED DUPLICATE (US2)."""
    kasse.entry("ZH-100001")
    ok(kasse.entry("ZH-100001"), result="DENIED", reason="DUPLICATE", id="ZH-100001", free=CAPACITY - 1)


def test_st11_parkhaus_voll(kasse):
    """ST-11 Parkhaus voll → DENIED FULL, free=0; auch manuell (US2)."""
    for plate in ["ZH-1", "ZH-2", "ZH-3"]:
        ok(kasse.entry(plate), result="GRANTED")
    ok(kasse.entry("ZH-4"), result="DENIED", reason="FULL", free=0)
    ok(kasse.entry(manual="1"), result="DENIED", reason="FULL", id="MANUAL")


def test_st12_unbekanntes_kennzeichen(kasse):
    """ST-12 Ausfahrt mit unbekanntem Kennzeichen → DENIED UNKNOWN, due=0."""
    ok(kasse.exit_check("LU-12345"), result="DENIED", reason="UNKNOWN", id="LU-12345", due=0)


def test_st13_bestaetigen_unbekannt_und_doppelt(kasse):
    """ST-13 Bestätigung für unbekanntes Kennzeichen → ERROR UNKNOWN; zweite Bestätigung → ERROR EXITED."""
    ok(kasse.confirm("LU-12345"), result="ERROR", reason="UNKNOWN")
    kasse.entry("ZH-100001")
    ok(kasse.confirm("ZH-100001"), result="OK")
    ok(kasse.confirm("ZH-100001"), result="ERROR", reason="EXITED", free=CAPACITY)


def test_st14_bereits_ausgefahren(kasse):
    """ST-14 Ausfahrt anfragen nach erfolgter Ausfahrt → DENIED EXITED."""
    kasse.entry("ZH-100001")
    kasse.confirm("ZH-100001")
    ok(kasse.exit_check("ZH-100001"), result="DENIED", reason="EXITED")


@pytest.mark.parametrize("path", ["/api/entry", "/api/exit/check", "/api/exit/confirm", "/api/exit/abort"])
def test_st15_parameter_fehlt(kasse, path):
    """ST-15 Parameter plate fehlt → 400, result=ERROR, reason=MISSING_PLATE."""
    r = kasse.post(path)
    assert r.status_code == 400
    assert parse(r.text) == {"result": "ERROR", "reason": "MISSING_PLATE"}


@pytest.mark.parametrize("path", ["/api/entry", "/api/exit/check"])
def test_st16_parameter_leer(kasse, path):
    """ST-16 plate leer bzw. nur Leerzeichen → 200 DENIED INVALID, id=(leer) (wird protokolliert)."""
    for plate in ["", "   "]:
        ok(kasse.post(path, plate=plate), result="DENIED", reason="INVALID", id="(leer)")


@pytest.mark.parametrize(
    "method,path,allow",
    [
        ("GET", "/api/entry", "POST"),
        ("PUT", "/api/exit/check", "POST"),
        ("DELETE", "/api/exit/confirm", "POST"),
        ("GET", "/api/exit/abort", "POST"),
        ("POST", "/api/status", "GET"),
    ],
)
def test_st17_falsche_methode(kasse, method, path, allow):
    """ST-17 Falsche HTTP-Methode auf bekanntem Pfad → 405, Allow-Header, result=ERROR."""
    r = kasse.request(method, path, data={"plate": "ZH-100001"})
    assert r.status_code == 405
    assert r.headers.get("Allow") == allow
    assert parse(r.text) == {"result": "ERROR", "reason": "METHOD_NOT_ALLOWED"}
    assert kasse.status()["occupied"] == "0"  # nichts ausgeführt


@pytest.mark.parametrize("path", ["/api/bezahlt", "/api/entry/", "/API/ENTRY", "/api", "/api/exit"])
def test_st18_unbekannte_url(kasse, path):
    """ST-18 Unbekannter Pfad → 404 (auch Gross-/Kleinschreibung und / am Ende zählen)."""
    r = kasse.request("POST", path, data={"plate": "ZH-100001"})
    assert r.status_code == 404
    assert r.headers["Content-Type"] == API_TYPE


def test_st19_json_statt_formular(kasse):
    """ST-19 Body als JSON bzw. ungültiges JSON → plate fehlt → 400 MISSING_PLATE."""
    for body in ['{"plate": "ZH-100001"}', '{"plate": "ZH-100001"', "plate"]:
        r = kasse.request("POST", "/api/entry", data=body, headers={"Content-Type": "application/json"})
        assert r.status_code == 400, body
        assert parse(r.text)["reason"] == "MISSING_PLATE"
    assert kasse.status()["occupied"] == "0"


def test_st20_parameter_ohne_wert(kasse):
    """ST-20 Formular "plate&rid=x" (plate ohne '=') → wie fehlend → 400."""
    r = kasse.request("POST", "/api/entry", data="plate&rid=x",
                      headers={"Content-Type": "application/x-www-form-urlencoded"})
    assert r.status_code == 400
    assert parse(r.text) == {"result": "ERROR", "reason": "MISSING_PLATE"}


def test_st21_ersatz_id_an_automatischer_einfahrt(kasse):
    """ST-21 Ersatz-ID als Kennzeichen an der automatischen Einfahrt → DENIED INVALID (US8)."""
    ok(kasse.entry("MANUAL-1"), result="DENIED", reason="INVALID")


def test_st22_manual_nur_mit_wert_1(kasse):
    """ST-22 manual=true statt manual=1 → keine manuelle Abfertigung → ohne plate 400."""
    r = kasse.post("/api/entry", manual="true")
    assert r.status_code == 400
    assert parse(r.text) == {"result": "ERROR", "reason": "MISSING_PLATE"}
    ok(kasse.entry("ZH-100001", manual="0"), result="GRANTED", id="ZH-100001")


# ---------------------------------------------------------------------------
#  Grenzwerte
# ---------------------------------------------------------------------------


def test_st23_laenge_maximal(kasse):
    """ST-23 10 Zeichen (Maximum) → GRANTED; 11 Zeichen → INVALID."""
    ok(kasse.entry("ZH-1234567"), result="GRANTED", id="ZH-1234567")
    ok(kasse.entry("ZH-12345678"), result="DENIED", reason="INVALID")


def test_st24_laenge_minimal(kasse):
    """ST-24 2 Zeichen (Minimum) → GRANTED; 1 Zeichen → INVALID."""
    ok(kasse.entry("A1"), result="GRANTED", id="A1")
    ok(kasse.entry("A"), result="DENIED", reason="INVALID")


def test_st25_sehr_langes_kennzeichen(kasse):
    """ST-25 500 Zeichen → 200 DENIED INVALID, id auf 15 Zeichen gekürzt, Ende '~'; Kasse läuft weiter."""
    f = ok(kasse.entry("A" * 500), result="DENIED", reason="INVALID")
    assert len(f["id"]) == 15 and f["id"].endswith("~")
    ok(kasse.entry("ZH-100001"), result="GRANTED")


@pytest.mark.parametrize("plate", ["ZÜ-123", "ZH-1;2", 'ZH"1', "ZH-1&x=1", "<b>ZH1</b>", "ZH-1\n2"])
def test_st26_sonderzeichen_umlaute(kasse, plate):
    """ST-26 Umlaute und Sonderzeichen → DENIED INVALID; id nur druckbares ASCII ohne ;, " und \\."""
    f = ok(kasse.entry(plate), result="DENIED", reason="INVALID")
    assert re.fullmatch(r'[\x20-\x7e]+', f["id"]) and ";" not in f["id"] and '"' not in f["id"] and "\\" not in f["id"]
    assert kasse.status()["occupied"] == "0"


def test_st27_gross_kleinschreibung(kasse):
    """ST-27 Kleinschreibung wird normalisiert: "zh-100001" = "ZH-100001"."""
    ok(kasse.entry("zh-100001"), result="GRANTED", id="ZH-100001")
    ok(kasse.entry("ZH-100001"), result="DENIED", reason="DUPLICATE")
    ok(kasse.exit_check("Zh-100001"), result="OPEN", id="ZH-100001")


def test_st28_leerzeichen(kasse):
    """ST-28 Leerzeichen am Rand werden ignoriert, innen ungültig ('+' im Formular = Leerzeichen)."""
    ok(kasse.entry("  ZH-100001  "), result="GRANTED", id="ZH-100001")
    ok(kasse.entry("ZH 100002"), result="DENIED", reason="INVALID")
    r = kasse.request("POST", "/api/entry", data="plate=ZH+100003&rid=x",
                      headers={"Content-Type": "application/x-www-form-urlencoded"})
    ok(r, result="DENIED", reason="INVALID")


def test_st29_parameter_in_der_url(kasse):
    """ST-29 plate in der Query eines POST wird ebenfalls gelesen."""
    r = kasse.request("POST", "/api/entry?plate=ZH-100001&rid=q1")
    ok(r, result="GRANTED", id="ZH-100001")


# ---------------------------------------------------------------------------
#  Format
# ---------------------------------------------------------------------------


def test_st30_header(kasse):
    """ST-30 Jede API-Antwort: text/plain; charset=utf-8, Connection: close, Cache-Control: no-store."""
    responses = [
        kasse.entry("ZH-100001"),
        kasse.exit_check("ZH-100001"),
        kasse.confirm("ZH-100001"),
        kasse.abort("ZH-100001"),
        kasse.request("GET", "/api/status"),
        kasse.post("/api/entry"),  # 400
        kasse.request("GET", "/api/entry"),  # 405
    ]
    for r in responses:
        assert r.headers["Content-Type"] == API_TYPE
        assert r.headers["Connection"].lower() == "close"
        assert r.headers["Cache-Control"] == "no-store"
        assert int(r.headers["Content-Length"]) == len(r.content)


def test_st31_felder_vollstaendig(kasse):
    """ST-31 Alle Felder vorhanden, keine weiteren, in der spezifizierten Reihenfolge."""
    assert list(parse(kasse.entry("ZH-100001").text)) == ["result", "reason", "id", "free"]
    assert list(parse(kasse.entry("ZH-100001").text)) == ["result", "reason", "id", "free"]  # DENIED
    assert list(parse(kasse.exit_check("ZH-100001").text)) == ["result", "reason", "id", "due", "free"]
    assert list(parse(kasse.exit_check("LU-1").text)) == ["result", "reason", "id", "due", "free"]
    assert list(parse(kasse.confirm("ZH-100001").text)) == ["result", "reason", "free"]
    assert list(parse(kasse.abort("ZH-100001").text)) == ["result"]
    assert list(kasse.status()) == ["result", "capacity", "occupied", "free"]


def test_st32_datentypen(kasse):
    """ST-32 Zahlen als ganze Zahlen ≥ 0 (Rappen), Tokens aus der erlaubten Menge, jede Zeile endet mit \\n."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS + 1000)
    bodies = [kasse.entry("BE-1").text, kasse.exit_check("ZH-100001").text, kasse.confirm("BE-1").text,
              kasse.request("GET", "/api/status").text]
    for body in bodies:
        assert body.endswith("\n") and "\r" not in body
        f = parse(body)
        assert f["result"] in {"GRANTED", "DENIED", "OPEN", "OK", "ERROR"}
        assert f.get("reason", "NONE") in {"NONE", "INVALID", "DUPLICATE", "FULL", "UNPAID", "UNKNOWN", "EXITED"}
        for key in ["due", "free", "capacity", "occupied"]:
            if key in f:
                assert NUMBER.match(f[key]), f"{key}={f[key]!r}"
    assert parse(bodies[1])["due"] == "200"  # CHF 2.00 in Rappen, nicht "2.00"


def test_st33_antwort_404(kasse):
    """ST-33 404-Antwort: text/plain, Text "Nicht gefunden" (kein result-Feld)."""
    r = kasse.request("GET", "/gibt-es-nicht")
    assert r.status_code == 404
    assert r.text == "Nicht gefunden\n"


# ---------------------------------------------------------------------------
#  Robustheit
# ---------------------------------------------------------------------------


def test_st34_viele_anfragen_nacheinander(kasse):
    """ST-34 200 Anfragen direkt nacheinander → alle beantwortet, jede < 1 s (Timeout der Schranke)."""
    times = []
    for i in range(200):
        t0 = time.perf_counter()
        r = kasse.request("GET", "/api/status") if i % 2 else kasse.exit_check("LU-1")
        times.append(time.perf_counter() - t0)
        assert r.status_code == 200
    assert max(times) < 1.0, f"langsamste Antwort {max(times):.3f} s"


def test_st35_parallele_einfahrten(kasse):
    """ST-35 10 Einfahrten gleichzeitig (Threads) → genau 3 GRANTED, 7 FULL, keine Antwort fehlt."""
    results = []
    lock = threading.Lock()

    def worker(n):
        r = kasse.entry(f"ZH-{n:06d}")
        with lock:
            results.append(parse(r.text)["result"] if r.status_code == 200 else f"HTTP {r.status_code}")

    threads = [threading.Thread(target=worker, args=(n,)) for n in range(10)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert sorted(results) == ["DENIED"] * 7 + ["GRANTED"] * 3
    ok(kasse.request("GET", "/api/status"), occupied=CAPACITY, free=0)


def test_st36_anfrage_waehrend_bezahlung(kasse):
    """ST-36 Ausfahrt anfragen, während bezahlt wird → vorher UNPAID oder nachher OPEN, nie etwas dazwischen."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS + 1000)
    answers = []

    def check():
        for _ in range(20):
            answers.append(parse(kasse.exit_check("ZH-100001").text))

    t = threading.Thread(target=check)
    t.start()
    paid = kasse.pay("ZH-100001")
    t.join()
    assert paid["ok"] is True
    for a in answers:
        assert (a["result"], a["reason"], a["due"]) in {("DENIED", "UNPAID", "200"), ("OPEN", "NONE", "0")}
    ok(kasse.exit_check("ZH-100001"), result="OPEN", due=0)
    assert kasse.log_csv().count("ZAHLUNG;ZH-100001") == 1  # genau eine Zahlung


def test_st37_wiederholung_gleiche_rid(kasse):
    """ST-37 Gleiche Anfrage mit gleicher rid → gleiche Antwort, Aktion nur einmal (kein DUPLICATE)."""
    first = kasse.entry("ZH-100001", rid="p2-0000002a-1")
    second = kasse.entry("ZH-100001", rid="p2-0000002a-1")
    assert first.text == second.text
    ok(second, result="GRANTED")
    assert kasse.status()["occupied"] == "1"
    assert kasse.log_csv().count("EINFAHRT;ZH-100001") == 1


def test_st38_gleiche_rid_anderer_endpunkt(kasse):
    """ST-38 Bekannte rid an einem anderen Endpunkt → gespeicherte Antwort der ersten Anfrage (Spezifikation 1.6)."""
    kasse.entry("ZH-100001", rid="same")
    r = kasse.exit_check("BE-99999", rid="same")
    ok(r, result="GRANTED", id="ZH-100001")  # nicht ausgeführt, alte Antwort


def test_st39_wiederholung_nach_8_anderen_anfragen(kasse):
    """ST-39 Antworten werden für die letzten 8 rids gespeichert; danach wird wieder ausgeführt."""
    kasse.entry("ZH-100001", rid="r0")
    for i in range(8):
        kasse.exit_check("LU-1", rid=f"other-{i}")
    ok(kasse.entry("ZH-100001", rid="r0"), result="DENIED", reason="DUPLICATE")


def test_st40_ungueltige_anfrage(kasse):
    """ST-40 Unbekannte HTTP-Methode → Verbindung ohne Antwort geschlossen; Kasse läuft weiter."""
    with pytest.raises(requests.ConnectionError):
        kasse.request("FOO", "/api/entry")
    assert kasse.status()["result"] == "OK"


def test_st41_kasse_vertraut_bestaetigung(kasse):
    """ST-41 Bestätigung ohne vorherige Freigabe (unbezahlt) wird ausgeführt – die Kasse prüft nicht nach."""
    kasse.entry("ZH-100001")
    kasse.advance(FREE_MS + 1000)
    ok(kasse.exit_check("ZH-100001"), result="DENIED", reason="UNPAID")
    ok(kasse.confirm("ZH-100001"), result="OK")


def test_st42_abbruch_unbekannt(kasse):
    """ST-42 /api/exit/abort für unbekanntes Kennzeichen → OK, kein Protokolleintrag."""
    ok(kasse.abort("LU-12345"), result="OK")
    assert "LU-12345" not in kasse.log_csv()


def test_st43_ohne_rid(kasse):
    """ST-43 Ohne rid → Aktion wird jedes Mal ausgeführt (keine Wiederholungserkennung)."""
    ok(kasse.post("/api/entry", rid=None, plate="ZH-100001"), result="GRANTED")
    ok(kasse.post("/api/entry", rid=None, plate="ZH-100001"), result="DENIED", reason="DUPLICATE")
