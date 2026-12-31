#include "GateMessages.h"

#include <stdio.h>

#include "Format.h"

namespace park {

void entryGrantedMessage(const KasseReply& reply, bool manual, char* out, size_t outLen) {
    if (manual) {
        snprintf(out, outLen, "Manuelle Abfertigung: Ersatz-ID %s (bitte notieren) – Einfahrt offen",
                 reply.id);
    } else {
        snprintf(out, outLen, "Willkommen %s – Einfahrt offen", reply.id);
    }
}

void entryDeniedMessage(const KasseReply& reply, char* out, size_t outLen) {
    switch (reply.reason) {
        case Reason::Invalid:
            snprintf(out, outLen,
                     "Kennzeichen ungültig – Schranke bleibt geschlossen. Manuelle Abfertigung möglich.");
            break;
        case Reason::Duplicate:
            snprintf(out, outLen, "%s: bereits eingefahren – Schranke bleibt geschlossen", reply.id);
            break;
        case Reason::Full:
            snprintf(out, outLen, "Parkhaus voll – Schranke bleibt geschlossen");
            break;
        default:
            snprintf(out, outLen, "Einfahrt verweigert: %s", reasonMessage(reply.reason));
    }
}

void exitGrantedMessage(const KasseReply& reply, char* out, size_t outLen) {
    snprintf(out, outLen, "Gute Fahrt %s – Ausfahrt offen", reply.id);
}

void exitDeniedMessage(const KasseReply& reply, char* out, size_t outLen) {
    switch (reply.reason) {
        case Reason::Unpaid: {
            char due[16];
            formatMoney(reply.due, due, sizeof(due));
            snprintf(out, outLen, "Bitte zuerst bezahlen – offener Betrag CHF %s (%s)", due, reply.id);
            break;
        }
        case Reason::Unknown:
            snprintf(out, outLen,
                     "%s ist nicht im Register – bitte manuelle Abfertigung "
                     "(Ersatz-ID eingeben oder Personal rufen)",
                     reply.id);
            break;
        case Reason::Exited:
            snprintf(out, outLen, "%s ist bereits ausgefahren – bitte manuelle Abfertigung", reply.id);
            break;
        case Reason::Invalid:
            snprintf(out, outLen, "Kennzeichen ungültig – bitte manuelle Abfertigung");
            break;
        default:
            snprintf(out, outLen, "Ausfahrt verweigert: %s", reasonMessage(reply.reason));
    }
}

const char* kasseFailureMessage(KasseStatus status, bool exitLane) {
    if (status == KasseStatus::NoConnection) {
        return exitLane ? "Keine Verbindung zur Kasse – Ausfahrt bleibt geschlossen (Fail-safe). "
                        "Bitte erneut versuchen."
                      : "Keine Verbindung zur Kasse – Schranke bleibt geschlossen. Bitte erneut versuchen.";
    }
    return exitLane ? "Ungültige Antwort der Kasse – Ausfahrt bleibt geschlossen (Fail-safe). "
                    "Bitte erneut versuchen."
                  : "Ungültige Antwort der Kasse – Schranke bleibt geschlossen. Bitte erneut versuchen.";
}

void barrierBusyMessage(const Gate& other, char* out, size_t outLen) {
    snprintf(out, outLen,
             "Schranke gerade für die %s von %s offen – bitte warten, bis dort die Durchfahrt "
             "bestätigt ist",
             other.name(), other.id());
}

}  // namespace park
