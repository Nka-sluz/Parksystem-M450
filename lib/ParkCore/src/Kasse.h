#pragma once
// Verbindung von Pico 2 (Schranken) zur Kasse (Pico 1), die jede Entscheidung
// trifft. Auf dem Pico: KasseClient (KasseClient.h) mit HTTP über WLAN, siehe
// docs/HTTP-Protokoll.md; im Test: KasseStub bzw. KasseFake.

#include "Config.h"
#include "EventLog.h"

namespace park {

struct KasseReply {
    bool accepted;             // Einfahrt freigegeben (GRANTED) bzw. Ausfahrt offen (OPEN)
    Reason reason;             // Grund einer Ablehnung
    char id[cfg::ID_BUF_LEN];  // normalisiertes Kennzeichen bzw. MANUAL-<n>
    cfg::Money due;            // offener Betrag (Ausfahrt)
};

// Ergebnis einer Anfrage an die Kasse (docs/HTTP-Protokoll.md, Abschnitt
// "Verhalten der Schranke").
enum class KasseStatus : unsigned char {
    Ok,            // gültige Antwort (auch eine fachliche Ablehnung wie DENIED)
    NoConnection,  // keine Antwort: WLAN getrennt, Verbindungsfehler, Timeout
    BadReply,      // Kasse hat geantwortet, aber nicht gemäss Spezifikation:
                   // HTTP-Status ≠ 200, Pflichtfeld fehlt, unbekannter Wert
};

class Kasse {
public:
    virtual ~Kasse() = default;

    // Liefert eine Methode etwas anderes als KasseStatus::Ok, bleibt die
    // Schranke zu (Fail-safe); `reply` ist dann nicht gültig.
    // `rid` = Request-ID: Wiederholungen derselben Anfrage tragen dieselbe ID,
    // die Kasse führt die Aktion dann nur einmal aus.
    virtual KasseStatus requestEntry(const char* plate, const char* rid, KasseReply& reply) = 0;
    virtual KasseStatus requestManualEntry(const char* rid, KasseReply& reply) = 0;
    virtual KasseStatus checkExit(const char* id, bool manual, const char* rid, KasseReply& reply) = 0;
    // Durchfahrt an der Ausfahrt melden. Auch eine fachliche Ablehnung
    // (z. B. bereits ausgefahren) gilt als quittiert (KasseStatus::Ok).
    virtual KasseStatus confirmExit(const char* id, bool manual, const char* rid) = 0;
    // Freigegebene Ausfahrt ohne Durchfahrt (Timeout), nur fürs Protokoll.
    virtual KasseStatus abortExit(const char* id, bool manual, const char* rid) = 0;
};

}  // namespace park
