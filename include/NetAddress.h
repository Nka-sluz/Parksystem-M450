#pragma once
// IP-Adressen aus Config.h (uint8_t[4]) für WLAN-Konfiguration und Links.

#include <Arduino.h>
#include <stdio.h>

// Reicht für "http://255.255.255.255" plus einen kurzen Pfad.
constexpr size_t URL_BUF_LEN = 64;

inline IPAddress toIp(const uint8_t (&a)[4]) { return IPAddress(a[0], a[1], a[2], a[3]); }

// "http://a.b.c.d" + path, z. B. formatUrl(url, sizeof(url), cfg::KASSE_IP, "/log").
inline void formatUrl(char* out, size_t outLen, const uint8_t (&ip)[4], const char* path) {
    snprintf(out, outLen, "http://%u.%u.%u.%u%s", ip[0], ip[1], ip[2], ip[3], path);
}
