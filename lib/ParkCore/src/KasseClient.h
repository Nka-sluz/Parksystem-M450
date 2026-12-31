#pragma once
// Client-Seite der Schnittstelle Schranke (Pico 2) → Kasse (Pico 1),
// Spezifikation: docs/HTTP-Protokoll.md.
//
// KasseClient baut die Anfragen, wiederholt sie bei Bedarf mit derselben
// Request-ID und wertet die Antworten aus (proto::evaluateReply). Der
// eigentliche HTTP-Aufruf steckt hinter HttpTransport: auf dem Pico ArduinoHttp
// (src/schranken/HttpKasse.h), im Test ein TransportStub. So lassen sich auf
// dem PC alle Antworten der Kasse durchspielen – auch Fehlercodes, kaputte
// Antworten und Timeouts, die mit der echten Kasse kaum zu provozieren sind.

#include <stddef.h>
#include <stdint.h>

#include "Clock.h"
#include "Config.h"
#include "Kasse.h"
#include "Protocol.h"

namespace park {

enum class HttpMethod : unsigned char { Get, Post };

class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    // true, wenn das WLAN verbunden ist. Sonst wird gar nicht erst gesendet.
    virtual bool linkUp() = 0;
    // Ein einzelner HTTP-Versuch an die Kasse. Liefert den HTTP-Statuscode oder
    // einen negativen Wert, wenn keine Antwort kam (Verbindungsfehler,
    // Timeout). Den Body schreibt er gekürzt nach `resp` (mit '\0').
    virtual int send(HttpMethod method, const char* path, const char* form, char* resp, size_t respLen) = 0;
    // Wartezeit vor dem nächsten Versuch.
    virtual void pause(uint32_t ms) = 0;
};

class KasseClient : public Kasse {
public:
    // Antworten der Kasse sind kürzer; längere werden gekürzt.
    static constexpr size_t RESPONSE_BUF_LEN = 160;

    KasseClient(HttpTransport& http, const Clock& clock) : http_(http), clock_(clock) {}

    KasseStatus requestEntry(const char* plate, const char* rid, KasseReply& reply) override;
    KasseStatus requestManualEntry(const char* rid, KasseReply& reply) override;
    KasseStatus checkExit(const char* id, bool manual, const char* rid, KasseReply& reply) override;
    KasseStatus confirmExit(const char* id, bool manual, const char* rid) override;
    KasseStatus abortExit(const char* id, bool manual, const char* rid) override;

    // Belegung abfragen (nur Anzeige). Nur ein Versuch: die Abfrage
    // wiederholt sich ohnehin alle paar Sekunden.
    void pollStatus();

    bool online() const { return online_; }
    void setOffline() { online_ = false; }
    bool freeKnown() const { return freeKnown_; }
    unsigned freeSpaces() const { return freeSpaces_; }
    unsigned capacity() const { return capacity_; }
    // Zeitpunkt der letzten gültigen Antwort (für die WLAN-Überwachung).
    uint32_t lastOkMs() const { return lastOkMs_; }
    void resetLastOk(uint32_t nowMs) { lastOkMs_ = nowMs; }

private:
    static constexpr size_t FORM_BUF_LEN = 220;

    KasseStatus post(const char* path, const char* plate, bool manual, const char* rid, proto::ReplyKind kind,
                     KasseReply& reply);
    KasseStatus postForm(const char* path, const char* form, proto::ReplyKind kind, KasseReply& reply);
    void answered(const char* resp);

    HttpTransport& http_;
    const Clock& clock_;
    bool online_ = false;
    bool freeKnown_ = false;
    unsigned freeSpaces_ = 0;
    unsigned capacity_ = cfg::CAPACITY;
    uint32_t lastOkMs_ = 0;
};

}  // namespace park
