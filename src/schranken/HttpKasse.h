#pragma once
// Echter HTTP-Aufruf an die Kasse (Pico 1) über das WLAN. Nur der Transport:
// Anfragen bauen, Wiederholen und Auswerten der Antworten übernimmt
// park::KasseClient (lib/ParkCore), das sich so auf dem PC testen lässt.

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>

#include "Config.h"
#include "KasseClient.h"
#include "NetAddress.h"
#include "StringUtil.h"

class ArduinoHttp : public park::HttpTransport {
public:
    bool linkUp() override { return WiFi.status() == WL_CONNECTED; }

    int send(park::HttpMethod method, const char* path, const char* form, char* resp, size_t respLen) override {
        resp[0] = '\0';
        char url[URL_BUF_LEN];
        formatUrl(url, sizeof(url), cfg::KASSE_API_IP, path);

        WiFiClient client;
        HTTPClient http;
        http.setTimeout(cfg::KASSE_HTTP_TIMEOUT_MS);
        http.setReuse(false);
        if (!http.begin(client, url)) return -1;

        int code;
        if (method == park::HttpMethod::Post) {
            http.addHeader("Content-Type", "application/x-www-form-urlencoded");
            code = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(form)), strlen(form));
        } else {
            code = http.GET();
        }
        if (code > 0) park::copyString(resp, respLen, http.getString().c_str());
        http.end();
        if (code != 200) Serial.printf("[Schranken] %s: Code %d\n", path, code);
        return code;
    }

    void pause(uint32_t ms) override { delay(ms); }
};
