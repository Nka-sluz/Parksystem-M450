#pragma once
// Texte der Meldungen an den Fahrspuren (Weboberfläche von Pico 2).
//
// GateController entscheidet, was passiert; wie es dem Bediener gemeldet wird,
// steht hier. So lassen sich Ablauf und Formulierungen getrennt lesen und ändern.

#include <stddef.h>

#include "Gate.h"
#include "Kasse.h"

namespace park {

// Einfahrt freigegeben – automatisch bzw. per manueller Abfertigung (Ersatz-ID).
void entryGrantedMessage(const KasseReply& reply, bool manual, char* out, size_t outLen);
// Einfahrt von der Kasse abgelehnt (Grund in reply.reason).
void entryDeniedMessage(const KasseReply& reply, char* out, size_t outLen);

void exitGrantedMessage(const KasseReply& reply, char* out, size_t outLen);
// Ausfahrt von der Kasse abgelehnt (Grund in reply.reason, ggf. offener Betrag).
void exitDeniedMessage(const KasseReply& reply, char* out, size_t outLen);

// Keine gültige Antwort der Kasse (status ≠ Ok) – die Einfahrt bzw. Ausfahrt bleibt zu.
const char* kasseFailureMessage(KasseStatus status, bool exitLane);

// Die gemeinsame Schranke ist gerade für die andere Fahrspur `other` offen.
void barrierBusyMessage(const Gate& other, char* out, size_t outLen);

}  // namespace park
