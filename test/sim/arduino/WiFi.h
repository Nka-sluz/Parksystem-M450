#pragma once
// Kasse-Simulator: Ersatz für <WiFi.h>. Kein Access Point – der Simulator
// lauscht auf 127.0.0.1 (Port siehe SimServer.cpp).

#include "Arduino.h"

constexpr int WIFI_AP = 2;

class SimWiFi {
public:
    void mode(int) {}
    bool softAPConfig(const IPAddress&, const IPAddress&, const IPAddress&) { return true; }
    bool softAP(const char*, const char*) { return true; }
    IPAddress softAPIP() const { return IPAddress(127, 0, 0, 1); }
};
extern SimWiFi WiFi;
