#include "Protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ParkingSystem.h"

namespace proto {

bool getField(const char* body, const char* key, char* out, size_t outLen) {
    if (outLen == 0) return false;
    out[0] = '\0';
    if (body == nullptr) return false;

    const size_t keyLen = strlen(key);
    const char* line = body;
    while (*line != '\0') {
        const char* end = strchr(line, '\n');
        if (end == nullptr) end = line + strlen(line);

        if (static_cast<size_t>(end - line) > keyLen && strncmp(line, key, keyLen) == 0 &&
            line[keyLen] == '=') {
            const char* value = line + keyLen + 1;
            size_t n = static_cast<size_t>(end - value);
            if (n > 0 && value[n - 1] == '\r') --n;
            if (n >= outLen) n = outLen - 1;
            memcpy(out, value, n);
            out[n] = '\0';
            return true;
        }
        line = *end == '\n' ? end + 1 : end;
    }
    return false;
}

namespace {

void urlEncode(const char* in, char* out, size_t outLen) {
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *in != '\0'; ++in) {
        const unsigned char c = static_cast<unsigned char>(*in);
        const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                           c == '-' || c == '_' || c == '.';
        if (plain) {
            if (o + 1 >= outLen) break;
            out[o++] = static_cast<char>(c);
        } else {
            if (o + 3 >= outLen) break;
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 0x0F];
        }
    }
    out[o] = '\0';
}

}  // namespace

void formManualEntryBody(char* out, size_t outLen, const char* rid) {
    snprintf(out, outLen, "%s=1&%s=%s", P_MANUAL, P_RID, rid);
}

void formBody(char* out, size_t outLen, const char* plate, bool manual, const char* rid) {
    char encoded[160];
    urlEncode(plate, encoded, sizeof(encoded));
    snprintf(out, outLen, "%s=%s%s&%s=%s", P_PLATE, encoded, manual ? "&manual=1" : "", P_RID, rid);
}

void formatEntryReply(char* out, size_t outLen, const park::EntryResult& r, unsigned freeSpaces) {
    snprintf(out, outLen, "%s=%s\n%s=%s\n%s=%s\n%s=%u\n", F_RESULT, r.granted ? R_GRANTED : R_DENIED,
             F_REASON, park::reasonToken(r.reason), F_ID, r.id, F_FREE, freeSpaces);
}

void formatExitCheckReply(char* out, size_t outLen, const park::ExitResult& r, unsigned freeSpaces) {
    snprintf(out, outLen, "%s=%s\n%s=%s\n%s=%s\n%s=%ld\n%s=%u\n", F_RESULT, r.open ? R_OPEN : R_DENIED,
             F_REASON, park::reasonToken(r.reason), F_ID, r.id, F_DUE, static_cast<long>(r.due), F_FREE,
             freeSpaces);
}

void formatExitConfirmReply(char* out, size_t outLen, park::Reason reason, unsigned freeSpaces) {
    snprintf(out, outLen, "%s=%s\n%s=%s\n%s=%u\n", F_RESULT,
             reason == park::Reason::None ? R_OK : R_ERROR, F_REASON, park::reasonToken(reason), F_FREE,
             freeSpaces);
}

void formatStatusReply(char* out, size_t outLen, unsigned capacity, unsigned occupied,
                       unsigned freeSpaces) {
    snprintf(out, outLen, "%s=%s\n%s=%u\n%s=%u\n%s=%u\n", F_RESULT, R_OK, F_CAPACITY, capacity,
             F_OCCUPIED, occupied, F_FREE, freeSpaces);
}

bool parseReply(const char* body, park::KasseReply& out) {
    out = park::KasseReply{};
    char result[16];
    if (!getField(body, F_RESULT, result, sizeof(result))) return false;
    out.accepted = strcmp(result, R_GRANTED) == 0 || strcmp(result, R_OPEN) == 0 ||
                   strcmp(result, R_OK) == 0;

    char token[24];
    getField(body, F_REASON, token, sizeof(token));
    out.reason = park::reasonFromToken(token);
    getField(body, F_ID, out.id, sizeof(out.id));
    char due[16];
    if (getField(body, F_DUE, due, sizeof(due))) out.due = static_cast<cfg::Money>(atol(due));
    return true;
}

bool isUnsignedNumber(const char* s) {
    const size_t n = strlen(s);
    if (n == 0 || n > 9) return false;  // 9 Ziffern passen sicher in cfg::Money
    for (size_t i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

namespace {

// Erlaubte Werte von result je Anfrage (Spezifikation, Abschnitt Endpunkte).
bool resultAllowed(ReplyKind kind, const char* result) {
    const auto is = [result](const char* token) { return strcmp(result, token) == 0; };
    switch (kind) {
        case ReplyKind::Entry: return is(R_GRANTED) || is(R_DENIED);
        case ReplyKind::ExitCheck: return is(R_OPEN) || is(R_DENIED);
        case ReplyKind::ExitConfirm: return is(R_OK) || is(R_ERROR);
        case ReplyKind::ExitAbort: return is(R_OK);
    }
    return false;
}

}  // namespace

park::KasseStatus evaluateReply(int httpCode, const char* body, ReplyKind kind, park::KasseReply& out) {
    out = park::KasseReply{};
    if (httpCode < 0) return park::KasseStatus::NoConnection;
    if (httpCode != 200) return park::KasseStatus::BadReply;

    char result[16];
    if (!getField(body, F_RESULT, result, sizeof(result)) || !resultAllowed(kind, result)) {
        return park::KasseStatus::BadReply;
    }
    parseReply(body, out);

    // Ohne Kennzeichen könnte die Schranke die Durchfahrt später nicht melden.
    if (out.accepted && (kind == ReplyKind::Entry || kind == ReplyKind::ExitCheck) && out.id[0] == '\0') {
        return park::KasseStatus::BadReply;
    }
    if (kind == ReplyKind::ExitCheck) {
        char due[16];
        if (!getField(body, F_DUE, due, sizeof(due)) || !isUnsignedNumber(due)) {
            return park::KasseStatus::BadReply;
        }
    }
    return park::KasseStatus::Ok;
}

}  // namespace proto
