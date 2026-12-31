# Schnittstellentests Server-Seite (Kasse als Black Box)

Testet die HTTP-API der Kasse (Pico 1) von aussen, nur über HTTP, mit
Python, pytest und requests. Testfälle ST-01 … ST-43 (60 Ausführungen),
Spezifikation: [docs/HTTP-Protokoll.md](../../docs/HTTP-Protokoll.md).

| Datei | Inhalt |
|---|---|
| `conftest.py` | Testumgebung: startet pro Testfall einen frischen Kasse-Simulator bzw. nutzt den echten Pico (`KASSE_URL`) |
| `test_kasse_api.py` | Testfälle, gegliedert nach Positiv, Negativ, Grenzwerte, Format, Robustheit |
| `run-api-tests.bat` | baut den Simulator, legt `.pio\api-venv` an, startet pytest |

## Ausführen

Voraussetzung: Python 3 und „Visual Studio Build Tools" mit
„Desktopentwicklung mit C++" (für den Simulator).

```powershell
.\test\api\run-api-tests.bat                    # gegen den Kasse-Simulator
.\test\api\run-api-tests.bat -k st17            # einzelne Testfälle
.\test\api\run-api-tests.bat --junitxml=ergebnis.xml
```

Erwartete Ausgabe: `60 passed`.

## Gegen den echten Pico 1

Notebook mit dem WLAN `Parkhaus-M450` verbinden, die Kasse neu starten
(leeres Parkhaus), dann:

```powershell
$env:KASSE_URL = "http://192.168.42.1"; .\test\api\run-api-tests.bat
```

Statt die Uhr vorzustellen, wird gewartet (der ganze Lauf dauert dann einige
Minuten). Jeder Test meldet seine Fahrzeuge am Ende als ausgefahren, damit
der nächste Test wieder freie Plätze hat.

## Wiederholbarkeit

Im Simulator beginnt jeder Testfall mit leerem Parkhaus, leerem Protokoll und
Uhr bei 0. Parkdauern stellt der Test über `POST /sim/advance?ms=…` vor –
diesen Endpunkt gibt es nur im Simulator (siehe [test/sim](../sim/README.md)).
