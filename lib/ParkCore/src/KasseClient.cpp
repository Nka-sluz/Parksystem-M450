#include "KasseClient.h"

#include <stdlib.h>
#include <string.h>

namespace park {

KasseStatus KasseClient::requestEntry(const char* plate, const char* rid, KasseReply& reply) {
    return post(proto::PATH_ENTRY, plate, false, rid, proto::ReplyKind::Entry, reply);
}

KasseStatus KasseClient::requestManualEntry(const char* rid, KasseReply& reply) {
    char form[FORM_BUF_LEN];
    proto::formManualEntryBody(form, sizeof(form), rid);
    return postForm(proto::PATH_ENTRY, form, proto::ReplyKind::Entry, reply);
}

KasseStatus KasseClient::checkExit(const char* id, bool manual, const char* rid, KasseReply& reply) {
    return post(proto::PATH_EXIT_CHECK, id, manual, rid, proto::ReplyKind::ExitCheck, reply);
}

KasseStatus KasseClient::confirmExit(const char* id, bool manual, const char* rid) {
    KasseReply reply;
    return post(proto::PATH_EXIT_CONFIRM, id, manual, rid, proto::ReplyKind::ExitConfirm, reply);
}

KasseStatus KasseClient::abortExit(const char* id, bool manual, const char* rid) {
    KasseReply reply;
    return post(proto::PATH_EXIT_ABORT, id, manual, rid, proto::ReplyKind::ExitAbort, reply);
}

KasseStatus KasseClient::post(const char* path, const char* plate, bool manual, const char* rid,
                              proto::ReplyKind kind, KasseReply& reply) {
    char form[FORM_BUF_LEN];
    proto::formBody(form, sizeof(form), plate, manual, rid);
    return postForm(path, form, kind, reply);
}

// Bis zu cfg::KASSE_HTTP_ATTEMPTS Versuche mit demselben Formular (also auch
// derselben Request-ID). Wiederholt wird nur, wenn keine oder eine
// unvollständige Antwort kam; einen HTTP-Fehlercode wiederholen hilft nicht.
KasseStatus KasseClient::postForm(const char* path, const char* form, proto::ReplyKind kind, KasseReply& reply) {
    KasseStatus status = KasseStatus::NoConnection;
    for (uint8_t i = 0; i < cfg::KASSE_HTTP_ATTEMPTS; ++i) {
        if (i > 0) http_.pause(cfg::KASSE_HTTP_RETRY_DELAY_MS);
        if (!http_.linkUp()) break;

        char resp[RESPONSE_BUF_LEN] = "";
        const int code = http_.send(HttpMethod::Post, path, form, resp, sizeof(resp));
        status = proto::evaluateReply(code, resp, kind, reply);
        if (status == KasseStatus::Ok) {
            answered(resp);
            return status;
        }
        if (code > 0 && code != 200) break;
    }
    online_ = false;
    return status;
}

void KasseClient::pollStatus() {
    if (!http_.linkUp()) {
        online_ = false;
        return;
    }
    char resp[RESPONSE_BUF_LEN] = "";
    const int code = http_.send(HttpMethod::Get, proto::PATH_STATUS, "", resp, sizeof(resp));
    char result[16];
    char capacity[12];
    if (code != 200 || !proto::getField(resp, proto::F_RESULT, result, sizeof(result)) ||
        strcmp(result, proto::R_OK) != 0) {
        online_ = false;
        return;
    }
    if (proto::getField(resp, proto::F_CAPACITY, capacity, sizeof(capacity)) &&
        proto::isUnsignedNumber(capacity)) {
        capacity_ = static_cast<unsigned>(atoi(capacity));
    }
    answered(resp);
}

// Gültige Antwort: Kasse erreichbar. Jede Antwort meldet ausserdem die freien
// Plätze (Feld "free"), ausser /api/exit/abort.
void KasseClient::answered(const char* resp) {
    online_ = true;
    lastOkMs_ = clock_.nowMs();
    char value[12];
    if (!proto::getField(resp, proto::F_FREE, value, sizeof(value)) || !proto::isUnsignedNumber(value)) return;
    freeSpaces_ = static_cast<unsigned>(atoi(value));
    freeKnown_ = true;
}

}  // namespace park
