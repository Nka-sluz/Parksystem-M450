# Code-Review und Refactoring – Parksystem M450

Auftrag: *A04-05 Codeverbesserung anwenden*. Ziel: besser lesbarer,
verständlicher und wartbarer Code **ohne Änderung des Verhaltens**.

- **Ausgangsstand:** Commit `9fcf02b` („test doubles refactor“, Branch `testdoubles`).
  Alle Zeilennummern in den Findings beziehen sich auf diesen Stand.
- **Ergebnis:** Branch `refactoring`, 13 Refactoring-Commits (siehe Tabelle, Spalte „Commit“) plus dieses Dokument.

## Vorgehen

1. **Review** Datei für Datei: `lib/ParkCore`, `src/kasse`, `src/schranken`,
   `include/`, `test/host`. Jedes Finding mit Datei, Zeile, Problem und Vorschlag.
2. **Priorisieren:** *hoch* = Fehlerquelle oder an vielen Stellen kopiert;
   *mittel* = erschwert Lesen/Ändern deutlich; *niedrig* = Kosmetik.
3. **Refactoring in kleinen Schritten:** ein Refactoring pro Commit, mit
   aussagekräftiger Commit-Message.
4. **Regressionstest nach jedem Schritt:**
   - Komponententests auf dem PC (`test/host/run-tests.bat`): alle Testfälle
     aus dem Testkonzept, die sich ohne Hardware prüfen lassen (TC-01 … TC-42),
     plus TC-15 (Konfigurierbarkeit, zweiter Build).
     Stand vorher: 383 + 4 Prüfungen, Stand nachher: 403 + 4 Prüfungen, jeweils 0 Fehler.
   - Alle drei Firmwares bauen (`pio run -e kasse -e schranken -e schranken-failsafe`)
     ohne neue Warnungen (`-Wall -Wextra`).

**Einzelarbeit mit KI-Assistent:** Da ich keine Gruppe hatte, übernahm ein
KI-Assistent (Claude Code) die Rolle des Reviewers. Er ging den Code Datei für
Datei durch und hielt die Findings fest. Ich habe die Prioritäten und die
Reihenfolge der Schritte festgelegt und jeden Schritt freigegeben.

Das Pair Programming lief als Mensch-KI-Pair: Der Assistent schrieb den Code
(Driver), ich gab Umfang und Reihenfolge vor und entschied über Branch und
Commits (Navigator). Einen Rollenwechsel gab es nicht.

## Findings

| Nr. | Prio | Datei:Zeile (Stand `9fcf02b`) | Problem | Vorschlag | Status / Commit |
|---|---|---|---|---|---|
| F01 | hoch | `Gate.h:18,44`, `EventLog.cpp:114`, `ParkingSystem.cpp:12`, `ReplayCache.h:46`, `Plate.cpp:92`, `WebOut.h:125`, `schranken/main.cpp:62` | „`strncpy` + `'\0'` setzen“ etwa 8× von Hand kopiert. `GateController.cpp:195,209,210,238` kopiert ohne garantierten Abschluss. | Ein Helper `copyString()`, der die Puffergrösse aus dem Array-Typ nimmt | umgesetzt `3865d1f` |
| F02 | hoch | `kasse/main.cpp:243,273,398,420,439,457`, `kasse/main.cpp:266,391,414,433,451`, `GateController.h:26`, `ReplayCache.h:17` | Magic Numbers: `char plate[48]` 7×, `ReplayCache<1, 1>::ID_LEN` nur als Grössenangabe, `32` als Request-ID-Länge doppelt definiert | `cfg::INPUT_BUF_LEN`, `cfg::RID_BUF_LEN` in `Config.h` | umgesetzt `3865d1f` |
| F03 | hoch | `GateController.cpp:235,244` | „30 s“ fest im Meldungstext, der Wert steht aber in `cfg::GATE_OPEN_TIMEOUT_MS` → bei einer Konfigurationsänderung lügt die Meldung | Text aus der Konstante erzeugen | umgesetzt `3865d1f` |
| F04 | mittel | `Gate.h:42,56`, `schranken/main.cpp:51,147,159`, `kasse/main.cpp:248–256,289` | Meldungsart als String `"ok"`/`"warn"`/`"err"`: ein Tippfehler kompiliert und fällt nicht auf | `enum class Severity`, CSS-Klasse erst in der Weboberfläche (`cssClass()`) | umgesetzt `3865d1f` |
| F05 | niedrig | `PicoOutputs.h:25` | Toter Code: `ServoBarrier::pin()` wird nie aufgerufen | entfernen | umgesetzt `3865d1f` |
| F06 | hoch | `ParkingSystem.cpp:157–202, 242–290` | `queryFee`, `pay`, `requestExit`, `confirmExit`, `abortExit` beginnen alle mit „normalisieren → suchen → unbekannt/ausgefahren?“ (je 10–15 Zeilen) | `lookup(rawId, id, why)` | umgesetzt `873f52b` |
| F07 | mittel | `ParkingSystem.cpp:152,183,215` | Karenzzeit-Prüfung dreimal ausgeschrieben | `inGrace(v, now)` | umgesetzt `873f52b` |
| F08 | niedrig | `ParkingSystem.cpp:45–57` | `find()` const und non-const mit identischem Rumpf | non-const ruft const-Variante auf | umgesetzt `873f52b` |
| F09 | niedrig | `ParkingSystem.cpp:125–141` | `requestManualEntry`: zwei identische Ablehnungszweige | `denyManualEntry()` | umgesetzt `873f52b` |
| F10 | hoch | `EventLog.h:60`, Aufruf z. B. `ParkingSystem.cpp:263` | `EventLog::add` hat 7 Positionsparameter, davon 2 `bool`: `add(now, ExitDenied, id, reason, manual, reason == Unpaid, due)` ist ohne Header nicht lesbar | Optionale Angaben benannt setzen: `LogEvent(type, id).reason(…).manual(…).amount(…)` | umgesetzt `d35d07c` |
| F11 | hoch | `kasse/main.cpp:406–468`, `kasse/main.cpp:402,417,436,454` | Antworten an Pico 2 je von Hand per `snprintf` gebaut (Serverseite des Protokolls nicht testbar); `"result=ERROR\nreason=MISSING_PLATE\n"` 4× als Literal | `proto::format…Reply()` in `Protocol.cpp`, Konstanten `REPLY_OK`/`REPLY_MISSING_PLATE`, Round-Trip-Tests | umgesetzt `d55279a` |
| F12 | mittel | `test/host/TestDoubles.h:148–193` | `KasseFake` wandelt Ergebnisse mit eigenem Code in `KasseReply` um (Duplikat, Protokoll im Integrationstest nicht geprüft) | über `format…Reply` → `parseReply` gehen | umgesetzt `582fac2` |
| F13 | mittel | `kasse/main.cpp:37`, `schranken/main.cpp:58`, `kasse/main.cpp:83`, `schranken/main.cpp:267,269`, `HttpKasse.h:70` | `toIp()` doppelt, `"http://%u.%u.%u.%u…"` an 4 Stellen | `include/NetAddress.h` mit `toIp()` und `formatUrl()` | umgesetzt `36656cf` |
| F14 | hoch | `kasse/main.cpp:376–383, 266–271`, `schranken/main.cpp:112–117`, `kasse/main.cpp:390–461` | Wiederholungsprüfung (Request-ID) 3× kopiert; die vier API-Handler beginnen mit denselben 8 Zeilen | `replayIfKnown(server, cache, rid, type)`, `readPlateOrReject()` | umgesetzt `9dd60bc` |
| F15 | mittel | `kasse/main.cpp:311–348, 350–365` | `handleLog()` 38 Zeilen (Kopf, Tabelle, CSV); CSV-Schleife identisch in `handleLogCsv()` | `writeLogTable()`, `writeLogCsv(out, CsvTarget)` | umgesetzt `a5f6654` |
| F16 | niedrig | `kasse/main.cpp:75–91`, `schranken/main.cpp:257–265` | HTML-Seitenanfang (Doctype, Meta, Titel, CSS) doppelt | `htmlHead()` in `include/WebPage.h` | umgesetzt `959b1ae` (nur `<head>`, Kopfzeilen sind verschieden) |
| F17 | mittel | `schranken/main.cpp:127–149` | `if/else`-Kette mit `strcmp`, sechs fast gleiche Zweige; `handleAction()` 52 Zeilen | Tabelle `LANE_ACTIONS` (Name → Fahrspur → Aufruf) | umgesetzt `d27e746` |
| F18 | mittel | `GateController.cpp:67–114, 135–186` | `doEntry()`/`doExit()` 48/52 Zeilen, je zur Hälfte `switch`-Blöcke mit Meldungstexten → Ablauf und Formulierung vermischt | Texte in `GateMessages.cpp`, GateController enthält nur den Ablauf | umgesetzt `1150338` (Texte ausgelagert; vollständige Trennung siehe N2) |
| F19 | mittel | `Protocol.cpp:60`, `HttpKasse.h:24,42,80` | `nullptr` als verstecktes Flag: `formBody(plate = nullptr)` = manuelle Einfahrt, `call(…, formBody = nullptr)` = GET statt POST | `formManualEntryBody()`, Parameter `Method::Get / Post` | umgesetzt `659a4de` |
| F20 | niedrig | `HttpKasse.h:108–112` | Transportschleife wertet nebenbei das Feld `free` aus | `rememberFreeSpaces()` | umgesetzt `659a4de` |
| F21 | niedrig | `HttpKasse.h:68,101` | Parameter `formBody` verdeckt die gleichnamige Funktion `proto::formBody` | umbenennen in `form` | umgesetzt `659a4de` |
| F22 | niedrig | `kasse/main.cpp:43–57` | `Text16`, `hms()`, `money()` sagen nicht, was sie liefern | `ShortText`, `clockText()`, `moneyText()` | umgesetzt `c32bb1f` |
| F23 | niedrig | `schranken/main.cpp:298,321,388` | teils `millis()`, teils `picoClock` (Zeitquelle uneinheitlich) | überall `picoClock.nowMs()` | umgesetzt `c32bb1f` |
| F24 | niedrig | `GateController.cpp:135` | Parameter `plate` in `doExit()` enthält auch Ersatz-IDs | umbenennen in `id` | umgesetzt `1150338` |

### Nicht umgesetzt

| Nr. | Prio | Datei:Zeile | Problem | Warum nicht |
|---|---|---|---|---|
| N1 | mittel | `ParkingSystem.cpp:152`, `ParkingSystem.h:92` | Karenzzeit und Kapazität kommen direkt aus `cfg::`, der Tarif dagegen über den Konstruktor | Konfiguration zur Compile-Zeit ist gewollt (TC-15 prüft genau das: Konstante ändern, neu kompilieren). Der Umbau ändert den Konstruktor und alle Tests, ohne dass das System dadurch anders oder besser funktioniert. |
| N2 | mittel | `GateController.cpp` | GateController setzt immer noch deutsche Meldungen, statt ein Ergebnis-Objekt zurückzugeben | Die Testfälle prüfen die Meldungen wörtlich. Ein Ergebnis-Objekt hiesse: alle GateController-Tests umschreiben. Kompromiss: Die Texte sind in `GateMessages.cpp` ausgelagert (F18). |
| N3 | niedrig | `kasse/main.cpp:59` | `vehicleStatus()` (bezahlt / unbezahlt / Nachzahlung) ist Geschäftslogik in der Weboberfläche | Betrifft nur die Anzeige, kein Testfall hängt davon ab → niedrige Priorität, aus Zeitgründen offen |
| N4 | niedrig | `EventLog.h:72` | CSV-Formatierung im Ringpuffer | Das CSV-Format gehört zur Anforderung US7 (Protokoll). Eine Verschiebung bringt wenig. |
| N5 | niedrig | ganzes Projekt | Mischung Deutsch/Englisch in Namen (`Kasse` vs. `Barrier`, `Lamp`) | Umbenennen beträfe Code, README, Testkonzept und die Test-Double-Dokumentation (A02) → viel Aufwand, Gefahr veralteter Dokumente, kein Gewinn im Verhalten |
| N6 | niedrig | `GateController.cpp`, `kasse/main.cpp` | Rückgabewert von `snprintf` (Kürzung) wird nicht geprüft | Die Puffer reichen für alle Texte, und die Tests prüfen die Texte. Feste Grenzen sind gewollt (kein Heap). |
| N7 | niedrig | `test/host/*.cpp` | Lange Testfunktionen (z. B. `testUs3Us4`, ~80 Zeilen) | Die Tests sind bewusst nach den Testfällen (TC-xx) des Testkonzepts gegliedert. Ein Umbau würde diese Zuordnung verwischen. |
| N8 | niedrig | `kasse/main.cpp`, `schranken/main.cpp` | `"application/json"` mehrfach als Literal; lange Zeilen in eingebettetem HTML/JS | Kosmetik, kein Risiko |

### Positiv aufgefallen

- **Logik und Hardware sind bereits getrennt:** `lib/ParkCore` ruft keine
  Hardware auf. Zeit, Schranke, LED und Kasse kommen über Schnittstellen
  (`Clock`, `Barrier`, `Lamp`, `Kasse`) in den Konstruktor. Die Hardware steckt
  nur in `src/*/main.cpp`, `PicoOutputs.h`, `HttpKasse.h` und `PicoClock.h`.
- **Alle Konstanten** (Tarif, Kapazität, Timeouts, Pins, Winkel) stehen in
  `include/Config.h`. Bei den fachlichen Werten gab es keine Magic Numbers.
- **Kommentare** erklären meist das *Warum* (z. B. WLAN-Statusprüfung über
  `cyw43_wifi_link_status`). Kommentare, die nur ein `nullptr`-Flag erklärten,
  sind durch expliziten Code ersetzt (F19).

## Reflexion

### Beispiel 1 – Protokolleintrag (F10)

Vorher (`ParkingSystem.cpp:263`, `:219`):

```cpp
log_.add(nowMs, EventType::ExitDenied, r.id, r.reason, manual, r.reason == Reason::Unpaid,
         r.due);
log_.add(nowMs, EventType::Payment, v->id, Reason::NothingDue, v->manual, true, 0);
```

Was bedeuten `true`, `0` und `r.reason == Reason::Unpaid`? Das zeigt erst ein Blick in `EventLog.h`.

Nachher:

```cpp
LogEvent denied(EventType::ExitDenied, r.id);
denied.reason(r.reason).manual(manualRequest || (v != nullptr && v->manual));
if (r.reason == Reason::Unpaid) denied.amount(r.due);
log_.add(nowMs, denied);

log_.add(nowMs, LogEvent(EventType::Payment, v->id)
                    .reason(Reason::NothingDue)
                    .manual(v->manual)
                    .amount(0));
```

### Beispiel 2 – API-Handler der Kasse (F02, F11, F14)

Vorher (`kasse/main.cpp:432–448`, drei weitere Handler sahen gleich aus):

```cpp
void handleApiExitConfirm() {
    char rid[park::ReplayCache<1, 1>::ID_LEN];
    if (replayIfKnown(rid, sizeof(rid))) return;
    if (!server.hasArg(proto::P_PLATE)) {
        sendApi(400, "result=ERROR\nreason=MISSING_PLATE\n");
        return;
    }
    char plate[48];
    readArg(server, proto::P_PLATE, plate, sizeof(plate));
    const park::Reason reason = parking.confirmExit(plate, isManualRequest());

    char body[128];
    snprintf(body, sizeof(body), "%s=%s\n%s=%s\n%s=%u\n", proto::F_RESULT,
             reason == park::Reason::None ? proto::R_OK : proto::R_ERROR, proto::F_REASON,
             park::reasonToken(reason), proto::F_FREE, parking.freeSpaces());
    answerApi(rid, body);
}
```

Nachher, mit Formatierung in `Protocol.cpp` (dort auf dem PC getestet):

```cpp
void handleApiExitConfirm() {
    char rid[cfg::RID_BUF_LEN];
    char plate[cfg::INPUT_BUF_LEN];
    if (replayIfKnown(server, apiReplay, rid, API_CONTENT_TYPE)) return;
    if (!readPlateOrReject(plate)) return;

    const park::Reason reason = parking.confirmExit(plate, isManualRequest());
    char body[128];
    proto::formatExitConfirmReply(body, sizeof(body), reason, parking.freeSpaces());
    answerApi(rid, body);
}
```

### Funktionslängen vorher → nachher

| Funktion | vorher | nachher |
|---|---|---|
| `GateController::doEntry` | 48 Zeilen | 30 Zeilen |
| `GateController::doExit` | 52 Zeilen | 32 Zeilen |
| `handleAction` (Pico 2) | 52 Zeilen | 30 Zeilen |
| `handleLog` (Kasse) | 38 Zeilen | 20 Zeilen |

### Was hat das Refactoring erleichtert?

- **Hardwareunabhängige Logik mit Test Doubles:** 403 Prüfungen laufen in
  wenigen Sekunden auf dem PC. So war nach *jedem* Schritt ein vollständiger
  Regressionstest möglich, ohne die Picos neu zu flashen.
- **Die Tests prüfen Meldungen und Protokolltexte wörtlich.** Ausgelagerte
  Texte (F18) oder neu gebaute Antworten (F11) wären bei einer Abweichung sofort aufgefallen.
- **Strenge Warnungen** (MSVC `/W4`, GCC `-Wall -Wextra`) und drei Firmware-Builds
  zeigten Tippfehler und falsche Typen direkt beim Kompilieren.

### Was hat es erschwert?

- **Die HTTP-Handler und Weboberflächen** (`src/*/main.cpp`) laufen nur auf dem
  Pico. Für sie gab es nach jedem Schritt nur den Build als Prüfung. Deshalb
  wurde Logik, wo möglich, zuerst in testbaren Code verschoben (F11, F12), und
  erst danach wurden die Handler vereinfacht.
- **Embedded-Einschränkungen:** kein Heap, keine STL-Container, C++17 ohne
  Designated Initializers. Benannte Parameter mussten deshalb über eine kleine
  Builder-Klasse (`LogEvent`) gelöst werden.
- **Abwägung bei Namen und Struktur:** Grössere Umbauten (N1, N2, N5) hätten
  Tests und Dokumentation (Testkonzept, A02) mitverändert. Sie wurden bewusst nicht gemacht.

### Regressionstest auf der Hardware

- [x] Testfälle aus dem Testkonzept auf beiden Picos manuell durchgeführt
  (3.12.2026, Stand `9f8cb0a`): keine Abweichungen. Damit sind auch die
  HTTP-Handler und Weboberflächen geprüft, die nach jedem Schritt nur
  kompiliert werden konnten.
