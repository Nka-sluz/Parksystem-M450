#pragma once
// Kasse-Simulator: Ersatz für <Arduino.h> auf dem PC.
//
// Nur so viel Arduino-API, wie src/kasse/main.cpp braucht. Die Firmware der
// Kasse wird damit UNVERÄNDERT für Windows kompiliert (test/sim/README.md).

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>

#ifdef _MSC_VER
// GCC-Attribut (printf-Formatprüfung in WebOut.h) – MSVC kennt es nicht.
#define __attribute__(x)
#endif

constexpr int LED_BUILTIN = 25;
constexpr int OUTPUT = 1;
constexpr int LOW = 0;
constexpr int HIGH = 1;

inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}

// Millisekunden seit Start – im Simulator mit vorstellbarer Zeit (SimServer.cpp).
uint32_t millis();

// Arduino-String, nur die benutzten Funktionen.
class String {
public:
    String() = default;
    String(const char* s) : s_(s != nullptr ? s : "") {}
    String(const std::string& s) : s_(s) {}
    const char* c_str() const { return s_.c_str(); }
    size_t length() const { return s_.size(); }
    bool operator==(const char* other) const { return s_ == (other != nullptr ? other : ""); }
    bool operator!=(const char* other) const { return !(*this == other); }

private:
    std::string s_;
};

// Serielle Ausgabe → Konsole (stderr), damit sie die Antworten nicht stört.
class SimSerial {
public:
    void begin(unsigned long) {}
    void printf(const char* fmt, ...) {
        va_list args;
        va_start(args, fmt);
        vfprintf(stderr, fmt, args);
        va_end(args);
    }
    void println(const char* s) { fprintf(stderr, "%s\n", s); }
};
extern SimSerial Serial;

class IPAddress {
public:
    IPAddress(int a = 0, int b = 0, int c = 0, int d = 0) : a_{a, b, c, d} {}
    String toString() const {
        char buf[20];
        snprintf(buf, sizeof(buf), "%d.%d.%d.%d", a_[0], a_[1], a_[2], a_[3]);
        return String(buf);
    }

private:
    int a_[4];
};
