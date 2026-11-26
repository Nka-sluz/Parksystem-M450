#pragma once
// Logischer Zustand einer Fahrspur (Einfahrt oder Ausfahrt): offen/zu,
// Kennzeichen, Timeout und letzte Meldung. Die physische Schranke dazu bewegt
// der GateController (siehe Barrier.h).

#include <stddef.h>
#include <stdint.h>

#include "Config.h"
#include "Severity.h"
#include "StringUtil.h"

namespace park {

class Gate {
public:
    // Speichergrösse einer Meldung inkl. '\0'; längere Texte werden gekürzt.
    static constexpr size_t MESSAGE_LEN = 160;

    explicit Gate(const char* name) : name_(name) {}

    void open(const char* id, bool manual, uint32_t nowMs) {
        copyString(id_, id);
        manual_ = manual;
        openedAtMs_ = nowMs;
        open_ = true;
    }

    void close() { open_ = false; }

    bool isOpen() const { return open_; }
    bool timedOut(uint32_t nowMs) const {
        return open_ && nowMs - openedAtMs_ >= cfg::GATE_OPEN_TIMEOUT_MS;
    }
    uint32_t remainingMs(uint32_t nowMs) const {
        if (!open_) return 0;
        const uint32_t elapsed = nowMs - openedAtMs_;
        return elapsed >= cfg::GATE_OPEN_TIMEOUT_MS ? 0 : cfg::GATE_OPEN_TIMEOUT_MS - elapsed;
    }

    const char* name() const { return name_; }
    const char* id() const { return id_; }
    bool manual() const { return manual_; }

    // Letzte Meldung für die Weboberfläche.
    void setMessage(Severity severity, const char* text) {
        severity_ = severity;
        copyString(message_, text);
    }
    Severity severity() const { return severity_; }
    const char* message() const { return message_; }

private:
    const char* name_;
    bool open_ = false;
    bool manual_ = false;
    uint32_t openedAtMs_ = 0;
    char id_[cfg::ID_BUF_LEN] = "";
    Severity severity_ = Severity::Ok;
    char message_[MESSAGE_LEN] = "";
};

}  // namespace park
