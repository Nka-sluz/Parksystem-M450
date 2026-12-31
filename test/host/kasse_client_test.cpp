// Schnittstellentests der Client-Seite (Schranke → Kasse) auf dem PC.
//
// GateController (Pico 2) arbeitet mit dem echten KasseClient – also mit dem
// echten Aufbau der Anfragen, den Wiederholungen und der Auswertung der
// Antworten. Ersetzt ist nur der HTTP-Aufruf selbst: ein TransportStub liefert
// die Antworten, die der Test vorgibt, auch solche, die die echte Kasse nie
// senden sollte (Fehlercodes, kaputte Antworten, Timeouts).
//
// Testfälle CT-01 … CT-24, Spezifikation: docs/HTTP-Protokoll.md, Abschnitt
// "Verhalten der Schranke".

#include <string.h>

#include "GateController.h"
#include "KasseClient.h"
#include "TestDoubles.h"
#include "TestFramework.h"

namespace {

using park::GateController;
using park::KasseStatus;

bool contains(const char* text, const char* part) { return strstr(text, part) != nullptr; }

constexpr const char* NO_CONNECTION_ENTRY = "Keine Verbindung zur Kasse – Schranke bleibt geschlossen";
constexpr const char* BAD_REPLY_ENTRY = "Ungültige Antwort der Kasse – Schranke bleibt geschlossen";
constexpr const char* BAD_REPLY_EXIT = "Ungültige Antwort der Kasse – Ausfahrt bleibt geschlossen";

// Pico 2 mit echtem KasseClient; nur HTTP, Servo, LED und Zeit sind ersetzt.
struct Client {
    FakeClock clock;
    TransportStub http;
    park::KasseClient kasse{http, clock};
    BarrierMock entryBarrier;
    BarrierMock exitBarrier;
    LampSpy lamp;
    GateController gates{entryBarrier, exitBarrier, lamp, kasse, clock};

    Client() { gates.setBootId(0x2a); }

    // Schranke an der Einfahrt ist zu geblieben und hat sich nie bewegt.
    bool entryStayedClosed() const {
        return !gates.entryGate().isOpen() && entryBarrier.calls()[0] == '\0' && !lamp.isOn();
    }
    bool exitStayedClosed() const {
        return !gates.exitGate().isOpen() && exitBarrier.calls()[0] == '\0' && !lamp.isOn();
    }
    // Alle Versuche trugen dasselbe Formular, also auch dieselbe Request-ID.
    bool sameRequestEachTime() const {
        for (int i = 1; i < http.calls(); ++i) {
            if (strcmp(http.form(i), http.form(0)) != 0) return false;
        }
        return true;
    }
};

// ----------------------------------------------------------------------------
//  Gültige Antworten
// ----------------------------------------------------------------------------

void testEntryGranted() {
    puts("CT-01 Einfahrt GRANTED → Schranke öffnet, Anfrage gemäss Spezifikation");
    Client c;
    c.http.reply(200, "result=GRANTED\nreason=NONE\nid=ZH-100001\nfree=2\n");
    c.gates.onEntryPlate("zh-100001");
    CHECK(c.gates.entryGate().isOpen() && c.lamp.isOn());
    CHECK_STR(c.gates.entryGate().id(), "ZH-100001");  // Kennzeichen aus der Antwort
    CHECK_STR(c.http.path(0), "/api/entry");
    CHECK(!c.http.wasGet(0));
    CHECK_STR(c.http.form(0), "plate=zh-100001&rid=p2-0000002a-1");
    CHECK(c.http.calls() == 1);
    CHECK(c.kasse.online() && c.kasse.freeKnown() && c.kasse.freeSpaces() == 2);
}

void testEntryDenied() {
    puts("CT-02 Einfahrt DENIED → Schranke bleibt zu, Meldung nach Grund, keine Wiederholung");
    Client c;
    c.http.reply(200, "result=DENIED\nreason=FULL\nid=ZH-100004\nfree=0\n");
    c.gates.onEntryPlate("ZH-100004");
    CHECK(c.entryStayedClosed());
    CHECK_STR(c.gates.entryGate().message(), "Parkhaus voll – Schranke bleibt geschlossen");
    CHECK(c.http.calls() == 1 && c.kasse.online() && c.kasse.freeSpaces() == 0);

    Client d;
    d.http.reply(200, "result=DENIED\nreason=DUPLICATE\nid=ZH-100001\nfree=1\n");
    d.gates.onEntryPlate("ZH-100001");
    CHECK(d.entryStayedClosed());
    CHECK_STR(d.gates.entryGate().message(), "ZH-100001: bereits eingefahren – Schranke bleibt geschlossen");

    Client e;
    e.http.reply(200, "result=DENIED\nreason=INVALID\nid=(leer)\nfree=3\n");
    e.gates.onEntryPlate("");
    CHECK(e.entryStayedClosed());
    CHECK(contains(e.gates.entryGate().message(), "Kennzeichen ungültig"));
}

void testManualEntry() {
    puts("CT-03 Manuelle Einfahrt: manual=1 ohne plate, Ersatz-ID aus der Antwort");
    Client c;
    c.http.reply(200, "result=GRANTED\nreason=NONE\nid=MANUAL-1\nfree=2\n");
    c.gates.onEntryManual();
    CHECK_STR(c.http.form(0), "manual=1&rid=p2-0000002a-1");
    CHECK(c.gates.entryGate().isOpen() && c.gates.entryGate().manual());
    CHECK(contains(c.gates.entryGate().message(), "Ersatz-ID MANUAL-1"));
}

void testExitOpenAndUnpaid() {
    puts("CT-04 Ausfahrt OPEN → öffnet; DENIED UNPAID → zu, Betrag aus due");
    Client c;
    c.http.reply(200, "result=OPEN\nreason=NONE\nid=ZH-100001\ndue=0\nfree=2\n");
    c.gates.onExitPlate("ZH-100001");
    CHECK_STR(c.http.path(0), "/api/exit/check");
    CHECK(c.gates.exitGate().isOpen());

    Client d;
    d.http.reply(200, "result=DENIED\nreason=UNPAID\nid=ZH-100002\ndue=350\nfree=1\n");
    d.gates.onExitPlate("ZH-100002");
    CHECK(d.exitStayedClosed());
    CHECK_STR(d.gates.exitGate().message(), "Bitte zuerst bezahlen – offener Betrag CHF 3.50 (ZH-100002)");
}

void testRequestEncoding() {
    puts("CT-05 Anfrage: manual=1 an der Ausfahrt, Sonderzeichen URL-kodiert");
    Client c;
    c.http.reply(200, "result=DENIED\nreason=UNKNOWN\nid=MANUAL-1\ndue=0\nfree=3\n");
    c.gates.onExitManual("MANUAL-1");
    CHECK_STR(c.http.form(0), "plate=MANUAL-1&manual=1&rid=p2-0000002a-1");

    c.gates.onExitPlate("ZH 1/ä&x=1");
    CHECK_STR(c.http.form(1), "plate=ZH%201%2F%C3%A4%26x%3D1&rid=p2-0000002a-2");
}

// ----------------------------------------------------------------------------
//  Fehlercodes und ungültige Antworten
// ----------------------------------------------------------------------------

void testHttpErrorCodes() {
    puts("CT-06..CT-08 HTTP 400 / 404 / 500 → Schranke bleibt zu, keine Wiederholung");
    const int codes[] = {400, 404, 500};
    const char* bodies[] = {"result=ERROR\nreason=MISSING_PLATE\n", "Nicht gefunden\n", "result=GRANTED\nid=X1\n"};
    for (int i = 0; i < 3; ++i) {
        Client c;
        c.http.reply(codes[i], bodies[i]);  // 500 sogar mit GRANTED im Body
        c.gates.onEntryPlate("ZH-100001");
        CHECK(c.entryStayedClosed());
        CHECK(contains(c.gates.entryGate().message(), BAD_REPLY_ENTRY));
        CHECK(c.http.calls() == 1 && c.http.pauses() == 0);
        CHECK(!c.kasse.online());
    }
}

void testIncompleteReplyRetried() {
    puts("CT-09 HTTP 200 ohne result (abgebrochen) → 3 Versuche mit derselben rid, dann zu");
    Client c;
    c.http.reply(200, "reason=NONE\nid=ZH-100001\n");
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.entryStayedClosed());
    CHECK(contains(c.gates.entryGate().message(), BAD_REPLY_ENTRY));
    CHECK(c.http.calls() == 3 && c.sameRequestEachTime());
    CHECK(c.http.pauses() == 2 && c.http.pausedMs() == 2 * cfg::KASSE_HTTP_RETRY_DELAY_MS);
}

void testUnknownResult() {
    puts("CT-10 unbekannter Wert in result (MAYBE, granted) → zu");
    const char* bodies[] = {"result=MAYBE\nreason=NONE\nid=ZH-100001\nfree=2\n",
                            "result=granted\nreason=NONE\nid=ZH-100001\nfree=2\n"};
    for (const char* body : bodies) {
        Client c;
        c.http.reply(200, body);
        c.gates.onEntryPlate("ZH-100001");
        CHECK(c.entryStayedClosed());
        CHECK(contains(c.gates.entryGate().message(), BAD_REPLY_ENTRY));
    }
}

void testResultOfOtherEndpoint() {
    puts("CT-11 result passt nicht zur Anfrage (OPEN/OK auf /api/entry, GRANTED auf /api/exit/check) → zu");
    Client c;
    c.http.reply(200, "result=OPEN\nreason=NONE\nid=ZH-100001\ndue=0\nfree=2\n");
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.entryStayedClosed());

    Client d;
    d.http.reply(200, "result=OK\nfree=2\n");
    d.gates.onEntryPlate("ZH-100001");
    CHECK(d.entryStayedClosed());

    Client e;
    e.http.reply(200, "result=GRANTED\nreason=NONE\nid=ZH-100001\nfree=2\n");
    e.gates.onExitPlate("ZH-100001");
    CHECK(e.exitStayedClosed());
    CHECK(contains(e.gates.exitGate().message(), BAD_REPLY_EXIT));
}

void testGrantedWithoutId() {
    puts("CT-12 GRANTED/OPEN ohne id → zu (sonst später Ausfahrt ohne Kennzeichen gemeldet)");
    Client c;
    c.http.reply(200, "result=GRANTED\nreason=NONE\nfree=2\n");
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.entryStayedClosed());

    Client d;
    d.http.reply(200, "result=OPEN\nreason=NONE\nid=\ndue=0\nfree=2\n");
    d.gates.onExitPlate("ZH-100001");
    CHECK(d.exitStayedClosed());
    CHECK(contains(d.gates.exitGate().message(), BAD_REPLY_EXIT));
}

void testExitDueMissingOrInvalid() {
    puts("CT-13 /api/exit/check ohne due bzw. due keine ganze Zahl ≥ 0 → zu");
    const char* bodies[] = {"result=OPEN\nreason=NONE\nid=ZH-100001\nfree=2\n",
                            "result=OPEN\nreason=NONE\nid=ZH-100001\ndue=abc\nfree=2\n",
                            "result=DENIED\nreason=UNPAID\nid=ZH-100001\ndue=-350\nfree=2\n",
                            "result=DENIED\nreason=UNPAID\nid=ZH-100001\ndue=3.50\nfree=2\n"};
    for (const char* body : bodies) {
        Client c;
        c.http.reply(200, body);
        c.gates.onExitPlate("ZH-100001");
        CHECK(c.exitStayedClosed());
        CHECK(contains(c.gates.exitGate().message(), BAD_REPLY_EXIT));
    }
}

void testOtherFormats() {
    puts("CT-14 Antwort in anderem Format (JSON, HTML, leer) → zu");
    const char* bodies[] = {"{\"result\":\"GRANTED\",\"id\":\"ZH-100001\"}", "<html>result=GRANTED</html>", ""};
    for (const char* body : bodies) {
        Client c;
        c.http.reply(200, body);
        c.gates.onEntryPlate("ZH-100001");
        CHECK(c.entryStayedClosed());
        CHECK(contains(c.gates.entryGate().message(), BAD_REPLY_ENTRY));
    }
}

// ----------------------------------------------------------------------------
//  Keine Antwort (Timeout, WLAN weg)
// ----------------------------------------------------------------------------

void testTimeout() {
    puts("CT-15 Timeout bei allen Versuchen → 3 Versuche mit derselben rid, Schranke zu");
    Client c;
    c.http.reply(TransportStub::TIMEOUT);
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.entryStayedClosed());
    CHECK(contains(c.gates.entryGate().message(), NO_CONNECTION_ENTRY));
    CHECK(c.http.calls() == cfg::KASSE_HTTP_ATTEMPTS && c.sameRequestEachTime());
    CHECK(c.http.pauses() == 2);
    CHECK(!c.kasse.online());

    Client d;  // Verbindung abgelehnt (Kasse aus)
    d.http.reply(TransportStub::REFUSED);
    d.gates.onExitPlate("ZH-100001");
    CHECK(d.exitStayedClosed());
    CHECK(contains(d.gates.exitGate().message(), "Keine Verbindung zur Kasse – Ausfahrt bleibt geschlossen"));
}

void testTimeoutThenAnswer() {
    puts("CT-16 2× Timeout, dann GRANTED → Schranke öffnet, alle Versuche mit derselben rid");
    Client c;
    c.http.reply(TransportStub::TIMEOUT);
    c.http.reply(TransportStub::TIMEOUT);
    c.http.reply(200, "result=GRANTED\nreason=NONE\nid=ZH-100001\nfree=2\n");
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.gates.entryGate().isOpen());
    CHECK(c.http.calls() == 3 && c.sameRequestEachTime());
    CHECK(contains(c.http.form(2), "rid=p2-0000002a-1"));

    Client d;  // Timeout, dann Fehlercode → kein dritter Versuch
    d.http.reply(TransportStub::TIMEOUT);
    d.http.reply(500, "");
    d.gates.onEntryPlate("ZH-100001");
    CHECK(d.entryStayedClosed());
    CHECK(d.http.calls() == 2);
    CHECK(contains(d.gates.entryGate().message(), BAD_REPLY_ENTRY));
}

void testWifiDown() {
    puts("CT-17 WLAN getrennt → keine Anfrage, Schranke zu, 'Keine Verbindung'");
    Client c;
    c.http.link = false;
    c.http.reply(200, "result=GRANTED\nreason=NONE\nid=ZH-100001\nfree=2\n");
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.entryStayedClosed());
    CHECK(c.http.calls() == 0);
    CHECK(contains(c.gates.entryGate().message(), NO_CONNECTION_ENTRY));
}

// ----------------------------------------------------------------------------
//  Tolerantes Lesen
// ----------------------------------------------------------------------------

void testTolerantParsing() {
    puts("CT-18 zusätzliche Felder, andere Reihenfolge, CRLF → wird akzeptiert");
    Client c;
    c.http.reply(200, "free=2\r\nversion=2\r\nid=ZH-100001\r\nreason=NONE\r\nresult=GRANTED\r\n");
    c.gates.onEntryPlate("ZH-100001");
    CHECK(c.gates.entryGate().isOpen());
    CHECK_STR(c.gates.entryGate().id(), "ZH-100001");
    CHECK(c.kasse.freeSpaces() == 2);
}

void testUnknownReason() {
    puts("CT-19 DENIED mit unbekanntem bzw. fehlendem reason → zu, allgemeine Meldung");
    const char* bodies[] = {"result=DENIED\nreason=BLOCKED\nid=ZH-100001\nfree=2\n",
                            "result=DENIED\nid=ZH-100001\nfree=2\n"};
    for (const char* body : bodies) {
        Client c;
        c.http.reply(200, body);
        c.gates.onEntryPlate("ZH-100001");
        CHECK(c.entryStayedClosed());
        CHECK(contains(c.gates.entryGate().message(), "Einfahrt verweigert"));
    }
}

// ----------------------------------------------------------------------------
//  Durchfahrt melden, Abbruch, Belegung
// ----------------------------------------------------------------------------

// Ausfahrt öffnen (OPEN) und danach die Antworten für die Bestätigung vorgeben.
void openExit(Client& c) {
    c.http.reply(200, "result=OPEN\nreason=NONE\nid=ZH-100001\ndue=0\nfree=2\n");
    c.gates.onExitPlate("ZH-100001");
}

void testConfirmBadReplyRetried() {
    puts("CT-20 Bestätigung: HTTP 500 → Meldung wird später mit derselben rid wiederholt");
    Client c;
    openExit(c);
    CHECK(c.gates.exitGate().isOpen());

    TransportStub& http = c.http;
    http = TransportStub{};
    http.reply(500, "");
    c.gates.onExitPassed();
    CHECK(!c.gates.exitGate().isOpen());  // Fahrzeug ist durch, Schranke zu
    CHECK_STR(c.gates.pendingExit(), "ZH-100001");
    CHECK(contains(c.gates.exitGate().message(), "Ungültige Antwort der Kasse, Meldung wird wiederholt"));
    CHECK_STR(http.path(0), "/api/exit/confirm");
    char firstForm[224];
    snprintf(firstForm, sizeof(firstForm), "%s", http.form(0));

    http = TransportStub{};
    http.reply(200, "result=OK\nreason=NONE\nfree=3\n");
    CHECK(c.gates.retryPendingExit());
    CHECK_STR(http.form(0), firstForm);  // dieselbe rid → keine Doppelbuchung
    CHECK_STR(c.gates.pendingExit(), "");
}

void testConfirmErrorCountsAsAcknowledged() {
    puts("CT-21 Bestätigung: result=ERROR reason=EXITED gilt als quittiert");
    Client c;
    openExit(c);
    c.http = TransportStub{};
    c.http.reply(200, "result=ERROR\nreason=EXITED\nfree=3\n");
    c.gates.onExitPassed();
    CHECK_STR(c.gates.pendingExit(), "");
    CHECK_STR(c.gates.exitGate().message(), "Durchfahrt ZH-100001 bestätigt – Ausfahrt zu");
}

void testConfirmTimeout() {
    puts("CT-22 Bestätigung: Timeout → nachmelden, Meldung 'Kasse nicht erreichbar'");
    Client c;
    openExit(c);
    c.http = TransportStub{};
    c.http.reply(TransportStub::TIMEOUT);
    c.gates.onExitPassed();
    CHECK_STR(c.gates.pendingExit(), "ZH-100001");
    CHECK(contains(c.gates.exitGate().message(), "Kasse nicht erreichbar, Meldung wird wiederholt"));
    CHECK(c.http.calls() == 3 && c.sameRequestEachTime());
}

void testAbortAfterTimeout() {
    puts("CT-23 Ausfahrt ohne Durchfahrt → /api/exit/abort; Fehler dabei ändert nichts");
    Client c;
    openExit(c);
    c.http = TransportStub{};
    c.http.reply(500, "");
    c.clock.advance(cfg::GATE_OPEN_TIMEOUT_MS);
    c.gates.checkTimeouts();
    CHECK(!c.gates.exitGate().isOpen());
    CHECK_STR(c.http.path(0), "/api/exit/abort");
    CHECK(contains(c.http.form(0), "plate=ZH-100001&rid=p2-0000002a-"));
    CHECK_STR(c.gates.pendingExit(), "");  // Abbruch wird nicht nachgemeldet
}

void testStatusPoll() {
    puts("CT-24 Belegung (GET /api/status): gültig → übernommen; Fehler/ungültig → 'getrennt'");
    Client c;
    c.http.reply(200, "result=OK\ncapacity=3\noccupied=1\nfree=2\n");
    c.kasse.pollStatus();
    CHECK(c.http.wasGet(0));
    CHECK_STR(c.http.path(0), "/api/status");
    CHECK(c.kasse.online() && c.kasse.capacity() == 3 && c.kasse.freeSpaces() == 2);

    c.http = TransportStub{};
    c.http.reply(500, "result=OK\ncapacity=99\nfree=99\n");
    c.kasse.pollStatus();
    CHECK(!c.kasse.online() && c.kasse.capacity() == 3 && c.kasse.freeSpaces() == 2);
    CHECK(c.http.calls() == 1);  // nur ein Versuch

    c.http = TransportStub{};
    c.http.reply(200, "Nicht gefunden\n");
    c.kasse.pollStatus();
    CHECK(!c.kasse.online());

    c.http = TransportStub{};
    c.http.reply(TransportStub::TIMEOUT);
    c.kasse.pollStatus();
    CHECK(!c.kasse.online() && c.kasse.freeSpaces() == 2);
}

}  // namespace

void runKasseClientTests() {
    testEntryGranted();
    testEntryDenied();
    testManualEntry();
    testExitOpenAndUnpaid();
    testRequestEncoding();
    testHttpErrorCodes();
    testIncompleteReplyRetried();
    testUnknownResult();
    testResultOfOtherEndpoint();
    testGrantedWithoutId();
    testExitDueMissingOrInvalid();
    testOtherFormats();
    testTimeout();
    testTimeoutThenAnswer();
    testWifiDown();
    testTolerantParsing();
    testUnknownReason();
    testConfirmBadReplyRetried();
    testConfirmErrorCountsAsAcknowledged();
    testConfirmTimeout();
    testAbortAfterTimeout();
    testStatusPoll();
}
