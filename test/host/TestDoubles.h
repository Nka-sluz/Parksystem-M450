#pragma once
// Test Doubles für die Abhängigkeiten der Logik (Begründung: README.md,
// Abschnitt "Test Doubles").

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "Barrier.h"
#include "Clock.h"
#include "Kasse.h"
#include "KasseClient.h"
#include "Lamp.h"
#include "ParkingSystem.h"
#include "Protocol.h"

// ----------------------------------------------------------------------------
//  Zeit → Fake
// ----------------------------------------------------------------------------

// Funktionierende Uhr, die nur weiterläuft, wenn der Test sie vorstellt.
class FakeClock : public park::Clock {
public:
    uint32_t nowMs() const override { return now_; }
    void set(uint32_t ms) { now_ = ms; }
    void advance(uint32_t ms) { now_ += ms; }

private:
    uint32_t now_ = 0;
};

// ----------------------------------------------------------------------------
//  Schranke (Servo) → Mock
// ----------------------------------------------------------------------------

// Der Test legt mit expect() vorher fest, welche Aufrufe in welcher
// Reihenfolge erwartet werden (z. B. "open,close"); verify() vergleicht sie mit
// den tatsächlichen Aufrufen.
class BarrierMock : public park::Barrier {
public:
    void open() override {
        record("open");
        open_ = true;
    }
    void close() override {
        record("close");
        open_ = false;
    }

    void expect(const char* calls) { snprintf(expected_, sizeof(expected_), "%s", calls); }
    bool verify() const { return strcmp(expected_, actual_) == 0; }
    const char* calls() const { return actual_; }
    const char* expected() const { return expected_; }
    bool isOpen() const { return open_; }

private:
    void record(const char* call) {
        const size_t len = strlen(actual_);
        snprintf(actual_ + len, sizeof(actual_) - len, "%s%s", len > 0 ? "," : "", call);
    }

    char expected_[128] = "";
    char actual_[128] = "";
    bool open_ = false;
};

// ----------------------------------------------------------------------------
//  LED → Spy bzw. Dummy
// ----------------------------------------------------------------------------

// Zeichnet auf, wie die LED geschaltet wurde; der Test fragt es danach ab.
class LampSpy : public park::Lamp {
public:
    void set(bool on) override {
        on_ = on;
        ++switches_;
    }
    bool isOn() const { return on_; }
    int switches() const { return switches_; }

private:
    bool on_ = false;
    int switches_ = 0;
};

// Wird nur übergeben, weil der Konstruktor eine LED verlangt; die Tests, die
// ihn verwenden, prüfen die LED nicht.
class LampDummy : public park::Lamp {
public:
    void set(bool) override {}
};

// ----------------------------------------------------------------------------
//  Kasse (WLAN/HTTP zu Pico 1) → Stub bzw. Fake
// ----------------------------------------------------------------------------

// Liefert die vom Test vorgegebene Antwort der Kasse, ohne Netzwerk.
// reachable = false simuliert einen Verbindungsausfall (keine Antwort).
// Merkt sich ausserdem Anzahl und Request-ID der Ausfahrtsmeldungen, damit
// Tests prüfen können, ob eine Meldung (mit derselben ID) wiederholt wird.
class KasseStub : public park::Kasse {
public:
    static park::KasseReply accept(const char* id) {
        park::KasseReply r{};
        r.accepted = true;
        snprintf(r.id, sizeof(r.id), "%s", id);
        return r;
    }
    static park::KasseReply deny(park::Reason reason, const char* id, cfg::Money due = 0) {
        park::KasseReply r{};
        r.reason = reason;
        r.due = due;
        snprintf(r.id, sizeof(r.id), "%s", id);
        return r;
    }

    bool reachable = true;
    park::KasseReply reply{};  // Antwort auf Einfahrts- und Ausfahrtsanfragen

    int requests = 0;
    int confirms = 0;
    int aborts = 0;
    char lastConfirmRid[cfg::RID_BUF_LEN] = "";

    park::KasseStatus requestEntry(const char*, const char*, park::KasseReply& r) override { return answer(r); }
    park::KasseStatus requestManualEntry(const char*, park::KasseReply& r) override { return answer(r); }
    park::KasseStatus checkExit(const char*, bool, const char*, park::KasseReply& r) override { return answer(r); }
    park::KasseStatus confirmExit(const char*, bool, const char* rid) override {
        ++confirms;
        snprintf(lastConfirmRid, sizeof(lastConfirmRid), "%s", rid);
        return status();
    }
    park::KasseStatus abortExit(const char*, bool, const char*) override {
        ++aborts;
        return status();
    }

private:
    park::KasseStatus status() const {
        return reachable ? park::KasseStatus::Ok : park::KasseStatus::NoConnection;
    }
    park::KasseStatus answer(park::KasseReply& r) {
        ++requests;
        if (status() == park::KasseStatus::Ok) r = reply;
        return status();
    }
};

// Funktionierende Kasse ohne Netzwerk: ruft direkt die echte Logik von Pico 1
// (park::ParkingSystem) auf und reicht die Antwort im selben Textformat weiter
// wie Pico 1 über HTTP (proto::format…Reply → proto::evaluateReply).
// Damit laufen Pico 2, das Protokoll und Pico 1 zusammen in einem Test.
class KasseFake : public park::Kasse {
public:
    explicit KasseFake(park::ParkingSystem& parking) : parking_(parking) {}

    bool reachable = true;

    park::KasseStatus requestEntry(const char* plate, const char*, park::KasseReply& reply) override {
        if (!reachable) return park::KasseStatus::NoConnection;
        const park::EntryResult r = parking_.requestEntry(plate);
        proto::formatEntryReply(body_, sizeof(body_), r, parking_.freeSpaces());
        return proto::evaluateReply(200, body_, proto::ReplyKind::Entry, reply);
    }
    park::KasseStatus requestManualEntry(const char*, park::KasseReply& reply) override {
        if (!reachable) return park::KasseStatus::NoConnection;
        const park::EntryResult r = parking_.requestManualEntry();
        proto::formatEntryReply(body_, sizeof(body_), r, parking_.freeSpaces());
        return proto::evaluateReply(200, body_, proto::ReplyKind::Entry, reply);
    }
    park::KasseStatus checkExit(const char* id, bool manual, const char*, park::KasseReply& reply) override {
        if (!reachable) return park::KasseStatus::NoConnection;
        const park::ExitResult r = parking_.requestExit(id, manual);
        proto::formatExitCheckReply(body_, sizeof(body_), r, parking_.freeSpaces());
        return proto::evaluateReply(200, body_, proto::ReplyKind::ExitCheck, reply);
    }
    park::KasseStatus confirmExit(const char* id, bool manual, const char*) override {
        if (!reachable) return park::KasseStatus::NoConnection;
        const park::Reason reason = parking_.confirmExit(id, manual);
        proto::formatExitConfirmReply(body_, sizeof(body_), reason, parking_.freeSpaces());
        park::KasseReply reply;
        return proto::evaluateReply(200, body_, proto::ReplyKind::ExitConfirm, reply);
    }
    park::KasseStatus abortExit(const char* id, bool manual, const char*) override {
        if (!reachable) return park::KasseStatus::NoConnection;
        parking_.abortExit(id, manual);
        park::KasseReply reply;
        return proto::evaluateReply(200, proto::REPLY_OK, proto::ReplyKind::ExitAbort, reply);
    }

private:
    park::ParkingSystem& parking_;
    char body_[160] = "";
};

// ----------------------------------------------------------------------------
//  HTTP-Verbindung zur Kasse → Stub + Spy (Client-Seite der Schnittstelle)
// ----------------------------------------------------------------------------

// Ersetzt den echten HTTP-Aufruf (ArduinoHttp) unter park::KasseClient.
// Stub: Der Test gibt die Antworten der Kasse der Reihe nach vor (Statuscode +
// Body, oder TIMEOUT/REFUSED für "keine Antwort"); ist die Liste aufgebraucht,
// gilt die letzte Antwort für alle weiteren Versuche.
// Spy: Er zeichnet jede Anfrage (Methode, Pfad, Formular) und die Pausen
// zwischen den Versuchen auf.
class TransportStub : public park::HttpTransport {
public:
    static constexpr int TIMEOUT = -11;  // wie HTTPC_ERROR_READ_TIMEOUT
    static constexpr int REFUSED = -1;   // wie HTTPC_ERROR_CONNECTION_REFUSED

    bool link = true;  // false = WLAN getrennt

    void reply(int code, const char* body = "") {
        if (replies_ == MAX) return;
        codes_[replies_] = code;
        snprintf(bodies_[replies_], sizeof(bodies_[replies_]), "%s", body);
        ++replies_;
    }

    int calls() const { return calls_; }
    int pauses() const { return pauses_; }
    uint32_t pausedMs() const { return pausedMs_; }
    // Aufgezeichnete Anfrage Nr. i (0 = erste).
    const char* path(int i) const { return paths_[i < MAX ? i : MAX - 1]; }
    const char* form(int i) const { return forms_[i < MAX ? i : MAX - 1]; }
    bool wasGet(int i) const { return gets_[i < MAX ? i : MAX - 1]; }

    bool linkUp() override { return link; }

    int send(park::HttpMethod method, const char* path, const char* form, char* resp, size_t respLen) override {
        const int slot = calls_ < MAX ? calls_ : MAX - 1;
        gets_[slot] = method == park::HttpMethod::Get;
        snprintf(paths_[slot], sizeof(paths_[slot]), "%s", path);
        snprintf(forms_[slot], sizeof(forms_[slot]), "%s", form);
        ++calls_;

        const int r = replies_ == 0 ? TIMEOUT : (calls_ - 1 < replies_ ? calls_ - 1 : replies_ - 1);
        const int code = replies_ == 0 ? TIMEOUT : codes_[r];
        // Wie ArduinoHttp: Body (gekürzt) nur, wenn überhaupt eine Antwort kam.
        snprintf(resp, respLen, "%s", code > 0 ? bodies_[r] : "");
        return code;
    }

    void pause(uint32_t ms) override {
        ++pauses_;
        pausedMs_ += ms;
    }

private:
    static constexpr int MAX = 8;
    int codes_[MAX] = {};
    char bodies_[MAX][256] = {};
    int replies_ = 0;

    int calls_ = 0;
    int pauses_ = 0;
    uint32_t pausedMs_ = 0;
    bool gets_[MAX] = {};
    char paths_[MAX][32] = {};
    char forms_[MAX][224] = {};
};
