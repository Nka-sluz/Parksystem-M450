# Kasse-Simulator

Führt die **unveränderte** Firmware der Kasse (`src/kasse/main.cpp` mit
`lib/ParkCore`) auf dem PC aus, damit die HTTP-API ohne Pico getestet werden
kann (`test/api`).

| Datei | Inhalt |
|---|---|
| `arduino/Arduino.h`, `arduino/WiFi.h` | nur die Arduino-Funktionen, die die Firmware braucht |
| `arduino/WebServer.h`, `SimServer.cpp` | WebServer mit echten TCP-Sockets, bildet das Verhalten des arduino-pico-WebServers nach (Routing nach Pfad und Methode, Formularparameter, 404, unbekannte Methoden) |
| `build-sim.bat` | baut `.pio\kasse-sim\kasse-sim.exe` mit MSVC |

```powershell
.\test\sim\build-sim.bat
.\.pio\kasse-sim\kasse-sim.exe 8080             # http://127.0.0.1:8080/
curl -i -X POST -d "plate=ZH-100001&rid=t1" http://127.0.0.1:8080/api/entry
```

Die Weboberfläche der Kasse ist unter `http://127.0.0.1:8080/` ebenfalls
erreichbar.

Nur im Simulator gibt es zusätzlich:

| Endpunkt | Wirkung |
|---|---|
| `POST /sim/advance?ms=<n>` | Uhr der Kasse (`millis()`) um n ms vorstellen |
| `GET /sim/time` | aktuelle `millis()` |

Grenzen: Der Simulator führt denselben Code aus, aber nicht den WLAN-Stack und
nicht den Zeitbedarf des Pico. Messungen von Antwortzeiten gelten nur für den
PC.
