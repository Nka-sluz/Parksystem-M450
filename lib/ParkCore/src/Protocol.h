#pragma once
// HTTP-Protokoll zwischen Pico 2 (Schranken) und Pico 1 (Kasse).
// Vollständige Beschreibung: docs/HTTP-Protokoll.md
//
// Anfragen: HTTP POST (bzw. GET für /api/status) mit Formularparametern
//           (application/x-www-form-urlencoded).
// Antworten: text/plain, eine Zeile pro Feld im Format "key=value\n".
//           Fachliche Ergebnisse (auch Ablehnungen) → HTTP 200.
//           Fehlende Parameter → HTTP 400 mit result=ERROR.

#include <stddef.h>

#include "Kasse.h"

namespace park {
struct EntryResult;
struct ExitResult;
}  // namespace park

namespace proto {

// Endpunkte auf Pico 1
constexpr const char* PATH_ENTRY = "/api/entry";               // POST plate=… | manual=1
constexpr const char* PATH_EXIT_CHECK = "/api/exit/check";     // POST plate=… [manual=1]
constexpr const char* PATH_EXIT_CONFIRM = "/api/exit/confirm"; // POST plate=… [manual=1]
constexpr const char* PATH_EXIT_ABORT = "/api/exit/abort";     // POST plate=… [manual=1]
constexpr const char* PATH_STATUS = "/api/status";             // GET

// Parameter
constexpr const char* P_PLATE = "plate";
constexpr const char* P_MANUAL = "manual";
// Request-ID: Wiederholungen derselben Anfrage tragen dieselbe ID und
// bekommen die gespeicherte Antwort (siehe ReplayCache.h).
constexpr const char* P_RID = "rid";

// Antwortfelder
constexpr const char* F_RESULT = "result";    // GRANTED | DENIED | OPEN | OK | ERROR
constexpr const char* F_REASON = "reason";    // siehe park::reasonToken()
constexpr const char* F_ID = "id";            // normalisiertes Kennzeichen / MANUAL-<n>
constexpr const char* F_DUE = "due";          // offener Betrag in Rappen
constexpr const char* F_CAPACITY = "capacity";
constexpr const char* F_OCCUPIED = "occupied";
constexpr const char* F_FREE = "free";

constexpr const char* R_GRANTED = "GRANTED";
constexpr const char* R_DENIED = "DENIED";
constexpr const char* R_OPEN = "OPEN";
constexpr const char* R_OK = "OK";
constexpr const char* R_ERROR = "ERROR";

// Antworten ohne variable Felder.
constexpr const char* REPLY_OK = "result=OK\n";
constexpr const char* REPLY_MISSING_PLATE = "result=ERROR\nreason=MISSING_PLATE\n";
// Bekannter Pfad, falsche HTTP-Methode (HTTP 405, Header Allow).
constexpr const char* REPLY_METHOD_NOT_ALLOWED = "result=ERROR\nreason=METHOD_NOT_ALLOWED\n";

// Antworten der Kasse (Pico 1) auf die Anfragen von Pico 2 – Gegenstück zu
// parseReply(). `freeSpaces` = freie Plätze nach der Aktion.
void formatEntryReply(char* out, size_t outLen, const park::EntryResult& r, unsigned freeSpaces);
void formatExitCheckReply(char* out, size_t outLen, const park::ExitResult& r, unsigned freeSpaces);
// reason == Reason::None → result=OK, sonst result=ERROR.
void formatExitConfirmReply(char* out, size_t outLen, park::Reason reason, unsigned freeSpaces);
void formatStatusReply(char* out, size_t outLen, unsigned capacity, unsigned occupied,
                       unsigned freeSpaces);

// Liest das Feld `key` aus einer "key=value"-Antwort. Liefert false, wenn das
// Feld fehlt. Der Wert wird bei Bedarf auf outLen-1 Zeichen gekürzt.
bool getField(const char* body, const char* key, char* out, size_t outLen);

// Formularparameter einer Anfrage von Pico 2: "plate=…[&manual=1]&rid=…".
// Das Kennzeichen wird URL-kodiert.
void formBody(char* out, size_t outLen, const char* plate, bool manual, const char* rid);
// Manuelle Einfahrt ohne Kennzeichen: "manual=1&rid=…".
void formManualEntryBody(char* out, size_t outLen, const char* rid);

// Liest die fachlichen Felder einer Antwort der Kasse (result, reason, id, due).
// Liefert false, wenn das Feld result fehlt (abgebrochene Antwort).
bool parseReply(const char* body, park::KasseReply& out);

// Auf welche Anfrage eine Antwort gehört – bestimmt die erlaubten Werte von
// result und die Pflichtfelder.
enum class ReplyKind : unsigned char { Entry, ExitCheck, ExitConfirm, ExitAbort };

// Wertet eine HTTP-Antwort der Kasse aus, getrennt vom eigentlichen HTTP-Aufruf
// (damit auf dem PC ohne WLAN testbar). `httpCode` < 0 = keine Antwort.
//   Ok           HTTP 200, result erlaubt, Pflichtfelder vorhanden → `out` gefüllt
//   NoConnection keine Antwort (Verbindungsfehler, Timeout)
//   BadReply     alles andere: HTTP ≠ 200, result fehlt oder unbekannt, bei
//                GRANTED/OPEN fehlt id, bei /api/exit/check fehlt due bzw. ist
//                keine ganze Zahl ≥ 0
park::KasseStatus evaluateReply(int httpCode, const char* body, ReplyKind kind, park::KasseReply& out);

// true, wenn `s` nur aus 1–9 Ziffern besteht.
bool isUnsignedNumber(const char* s);

}  // namespace proto
