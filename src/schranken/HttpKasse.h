#pragma once
// Echte Verbindung zur Kasse: HTTP-Anfragen über das WLAN an Pico 1
// (Protokoll: docs/HTTP-Protokoll.md). Fehlgeschlagene Anfragen werden bis zu
// cfg::KASSE_HTTP_ATTEMPTS-mal mit derselben Request-ID wiederholt.
//
// Merkt sich zusätzlich für die Anzeige, ob die Kasse erreichbar ist und
// wie viele Plätze sie zuletzt als frei gemeldet hat.

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <stdlib.h>

#include "Config.h"
#include "Kasse.h"
#include "NetAddress.h"
#include "Protocol.h"
#include "StringUtil.h"

class HttpKasse : public park::Kasse {
public:
    bool requestEntry(const char* plate, const char* rid, park::KasseReply& reply) override {
        return post(proto::PATH_ENTRY, plate, false, rid, reply);
    }
    bool requestManualEntry(const char* rid, park::KasseReply& reply) override {
        char form[FORM_BUF_LEN];
        proto::formManualEntryBody(form, sizeof(form), rid);
        return postForm(proto::PATH_ENTRY, form, reply);
    }
    bool checkExit(const char* id, bool manual, const char* rid, park::KasseReply& reply) override {
        return post(proto::PATH_EXIT_CHECK, id, manual, rid, reply);
    }
    bool confirmExit(const char* id, bool manual, const char* rid) override {
        park::KasseReply reply;
        return post(proto::PATH_EXIT_CONFIRM, id, manual, rid, reply);
    }
    bool abortExit(const char* id, bool manual, const char* rid) override {
        park::KasseReply reply;
        return post(proto::PATH_EXIT_ABORT, id, manual, rid, reply);
    }

    // Belegung abfragen (nur Anzeige). Nur ein Versuch: die Abfrage
    // wiederholt sich ohnehin alle paar Sekunden.
    void pollStatus() {
        char resp[RESPONSE_BUF_LEN];
        if (!call(Method::Get, proto::PATH_STATUS, "", resp, sizeof(resp), 1)) return;
        char value[12];
        if (proto::getField(resp, proto::F_CAPACITY, value, sizeof(value))) {
            capacity_ = static_cast<unsigned>(atoi(value));
        }
    }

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
    static constexpr size_t RESPONSE_BUF_LEN = 160;

    enum class Method : unsigned char { Get, Post };

    bool post(const char* path, const char* plate, bool manual, const char* rid, park::KasseReply& reply) {
        char form[FORM_BUF_LEN];
        proto::formBody(form, sizeof(form), plate, manual, rid);
        return postForm(path, form, reply);
    }

    bool postForm(const char* path, const char* form, park::KasseReply& reply) {
        char resp[RESPONSE_BUF_LEN];
        if (!call(Method::Post, path, form, resp, sizeof(resp), cfg::KASSE_HTTP_ATTEMPTS)) return false;
        return proto::parseReply(resp, reply);
    }

    // Ein einzelner HTTP-Versuch. `code` < 0 = Verbindungsfehler/Timeout.
    bool callOnce(Method method, const char* path, const char* form, char* resp, size_t respLen,
                  int& code) {
        char url[URL_BUF_LEN];
        formatUrl(url, sizeof(url), cfg::KASSE_API_IP, path);

        WiFiClient client;
        HTTPClient http;
        http.setTimeout(cfg::KASSE_HTTP_TIMEOUT_MS);
        http.setReuse(false);
        code = -1;
        if (!http.begin(client, url)) return false;

        if (method == Method::Post) {
            http.addHeader("Content-Type", "application/x-www-form-urlencoded");
            code = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(form)), strlen(form));
        } else {
            code = http.GET();
        }

        bool ok = false;
        if (code == 200) {
            park::copyString(resp, respLen, http.getString().c_str());
            // Eine Antwort ohne result-Feld gilt als abgebrochen.
            char result[16];
            ok = proto::getField(resp, proto::F_RESULT, result, sizeof(result));
        }
        http.end();
        return ok;
    }

    // Liefert false, wenn keine gültige Antwort kam – die Schranke bleibt dann zu.
    bool call(Method method, const char* path, const char* form, char* resp, size_t respLen,
              uint8_t attempts) {
        resp[0] = '\0';
        int code = -1;
        for (uint8_t i = 0; i < attempts; ++i) {
            if (WiFi.status() != WL_CONNECTED) break;
            if (callOnce(method, path, form, resp, respLen, code)) {
                online_ = true;
                lastOkMs_ = millis();
                rememberFreeSpaces(resp);
                if (i > 0) Serial.printf("[Schranken] %s: Erfolg im %u. Versuch\n", path, i + 1);
                return true;
            }
            Serial.printf("[Schranken] %s: Versuch %u fehlgeschlagen (Code %d)\n", path, i + 1, code);
            if (code >= 400) break;  // fachlich/formal abgelehnt – Wiederholen hilft nicht
            if (i + 1 < attempts) delay(cfg::KASSE_HTTP_RETRY_DELAY_MS);
        }
        online_ = false;
        return false;
    }

    // Jede Antwort der Kasse meldet die freien Plätze (Feld "free").
    void rememberFreeSpaces(const char* resp) {
        char value[12];
        if (!proto::getField(resp, proto::F_FREE, value, sizeof(value))) return;
        freeSpaces_ = static_cast<unsigned>(atoi(value));
        freeKnown_ = true;
    }

    bool online_ = false;
    bool freeKnown_ = false;
    unsigned freeSpaces_ = 0;
    unsigned capacity_ = cfg::CAPACITY;
    uint32_t lastOkMs_ = 0;
};
