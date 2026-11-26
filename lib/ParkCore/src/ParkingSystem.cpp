#include "ParkingSystem.h"

#include <stdio.h>
#include <string.h>

#include "Plate.h"
#include "StringUtil.h"

namespace park {

namespace {

// Kennzeichen fürs Protokoll: die normalisierte Form bzw. bei ungültiger
// Eingabe (normalized leer) die bereinigte Rohform.
void logIdFor(const char* raw, const char* normalized, char* out) {
    if (normalized[0] != '\0') {
        copyString(out, cfg::ID_BUF_LEN, normalized);
    } else {
        sanitizeForLog(raw, out, cfg::ID_BUF_LEN);
    }
}

}  // namespace

ParkingSystem::ParkingSystem(const Clock& clock, const Tariff& tariff) : clock_(clock), tariff_(tariff) {}

void ParkingSystem::reset() {
    memset(vehicles_, 0, sizeof(vehicles_));
    log_.clear();
    manualCounter_ = 0;
    revenue_ = 0;
}

uint16_t ParkingSystem::occupied() const {
    uint16_t n = 0;
    for (const auto& v : vehicles_) {
        if (v.used && v.state == VehicleState::Inside) ++n;
    }
    return n;
}

const Vehicle* ParkingSystem::find(const char* id) const {
    for (const auto& v : vehicles_) {
        if (v.used && strcmp(v.id, id) == 0) return &v;
    }
    return nullptr;
}

Vehicle* ParkingSystem::find(const char* id) {
    return const_cast<Vehicle*>(static_cast<const ParkingSystem&>(*this).find(id));
}

const Vehicle* ParkingSystem::lookup(const char* rawId, char (&id)[cfg::ID_BUF_LEN], Reason& why) const {
    if (normalizeId(rawId, id, sizeof(id), true) != PlateCheck::Ok) {
        why = Reason::Invalid;
        return nullptr;
    }
    const Vehicle* v = find(id);
    if (v == nullptr) {
        why = Reason::Unknown;
    } else if (v->state == VehicleState::Exited) {
        why = Reason::Exited;
    } else {
        why = Reason::None;
    }
    return v;
}

Vehicle* ParkingSystem::lookup(const char* rawId, char (&id)[cfg::ID_BUF_LEN], Reason& why) {
    return const_cast<Vehicle*>(static_cast<const ParkingSystem&>(*this).lookup(rawId, id, why));
}

Vehicle* ParkingSystem::allocate(const char* id) {
    // Ein bereits ausgefahrenes Fahrzeug mit demselben Kennzeichen wird
    // wiederverwendet – so gibt es jedes Kennzeichen höchstens einmal im Register.
    if (Vehicle* existing = find(id)) return existing;

    for (auto& v : vehicles_) {
        if (!v.used) return &v;
    }
    // Sonst den am längsten ausgefahrenen Eintrag überschreiben.
    Vehicle* oldest = nullptr;
    for (auto& v : vehicles_) {
        if (v.state == VehicleState::Exited &&
            (oldest == nullptr || static_cast<int32_t>(v.exitMs - oldest->exitMs) < 0)) {
            oldest = &v;
        }
    }
    return oldest;
}

void ParkingSystem::registerVehicle(Vehicle& v, const char* id, bool manual, uint32_t nowMs) {
    memset(&v, 0, sizeof(v));
    v.used = true;
    v.state = VehicleState::Inside;
    v.manual = manual;
    copyString(v.id, id);
    v.entryMs = nowMs;
}

EntryResult ParkingSystem::requestEntry(const char* rawPlate) {
    const uint32_t nowMs = clock_.nowMs();
    EntryResult r{};
    char plate[cfg::ID_BUF_LEN];
    const PlateCheck check = normalizeId(rawPlate, plate, sizeof(plate), false);
    logIdFor(rawPlate, plate, r.id);

    if (check != PlateCheck::Ok) {
        r.reason = Reason::Invalid;
    } else {
        const Vehicle* existing = find(plate);
        if (existing != nullptr && existing->state == VehicleState::Inside) {
            r.reason = Reason::Duplicate;
        } else if (freeSpaces() == 0) {
            r.reason = Reason::Full;
        }
    }

    if (r.reason != Reason::None) {
        log_.add(nowMs, LogEvent(EventType::EntryDenied, r.id).reason(r.reason));
        return r;
    }

    Vehicle* slot = allocate(plate);
    if (slot == nullptr) {  // kann wegen REGISTER_SIZE > CAPACITY nicht auftreten
        r.reason = Reason::Full;
        log_.add(nowMs, LogEvent(EventType::EntryDenied, r.id).reason(r.reason));
        return r;
    }
    registerVehicle(*slot, plate, false, nowMs);
    r.granted = true;
    log_.add(nowMs, LogEvent(EventType::Entry, r.id));
    return r;
}

EntryResult ParkingSystem::denyManualEntry(uint32_t nowMs) {
    EntryResult r{};
    r.reason = Reason::Full;
    copyString(r.id, "MANUAL");
    log_.add(nowMs, LogEvent(EventType::EntryDenied, r.id).reason(r.reason).manual());
    return r;
}

EntryResult ParkingSystem::requestManualEntry() {
    const uint32_t nowMs = clock_.nowMs();
    if (freeSpaces() == 0) return denyManualEntry(nowMs);

    char id[cfg::ID_BUF_LEN];
    snprintf(id, sizeof(id), "%s%lu", cfg::MANUAL_PREFIX,
             static_cast<unsigned long>(manualCounter_ + 1));
    Vehicle* slot = allocate(id);
    if (slot == nullptr) return denyManualEntry(nowMs);  // kann wegen REGISTER_SIZE > CAPACITY nicht auftreten

    ++manualCounter_;
    registerVehicle(*slot, id, true, nowMs);
    EntryResult r{};
    r.granted = true;
    copyString(r.id, id);
    log_.add(nowMs, LogEvent(EventType::Entry, r.id).manual());
    return r;
}

bool ParkingSystem::inGrace(const Vehicle& v, uint32_t nowMs) const {
    return v.hasPaid && nowMs - v.paidAtMs <= cfg::PAYMENT_GRACE_MS;
}

cfg::Money ParkingSystem::dueAt(const Vehicle& v, uint32_t nowMs) const {
    if (v.state != VehicleState::Inside) return 0;
    if (inGrace(v, nowMs)) return 0;
    const cfg::Money due = tariff_.feeFor(nowMs - v.entryMs) - v.paidTotal;
    return due > 0 ? due : 0;
}

FeeResult ParkingSystem::queryFee(const char* rawId) const {
    const uint32_t nowMs = clock_.nowMs();
    FeeResult r{};
    char id[cfg::ID_BUF_LEN];
    const Vehicle* v = lookup(rawId, id, r.reason);
    copyString(r.id, id);
    if (r.reason != Reason::None) return r;

    r.ok = true;
    r.durationMs = nowMs - v->entryMs;
    r.fee = tariff_.feeFor(r.durationMs);
    r.paid = v->paidTotal;
    r.due = dueAt(*v, nowMs);
    r.inGrace = inGrace(*v, nowMs);
    r.graceLeftMs = r.inGrace ? cfg::PAYMENT_GRACE_MS - (nowMs - v->paidAtMs) : 0;
    return r;
}

PaymentResult ParkingSystem::pay(const char* rawId, bool hasTendered, cfg::Money tendered) {
    const uint32_t nowMs = clock_.nowMs();
    PaymentResult r{};
    char id[cfg::ID_BUF_LEN];
    Vehicle* v = lookup(rawId, id, r.reason);
    copyString(r.id, id);
    if (r.reason != Reason::None) return r;

    const cfg::Money due = dueAt(*v, nowMs);
    if (due == 0) {
        r.ok = true;
        r.reason = Reason::NothingDue;
        r.change = hasTendered ? tendered : 0;
        // Erstmalig "bezahlt" setzen (Freigrenze). Eine laufende Karenzzeit
        // wird dadurch nicht verlängert.
        if (!inGrace(*v, nowMs)) {
            v->hasPaid = true;
            v->paidAtMs = nowMs;
            log_.add(nowMs, LogEvent(EventType::Payment, v->id)
                                .reason(Reason::NothingDue)
                                .manual(v->manual)
                                .amount(0));
        }
        return r;
    }

    if (hasTendered && tendered < due) {
        r.reason = Reason::Insufficient;
        r.amount = due;
        return r;
    }

    v->paidTotal += due;
    v->hasPaid = true;
    v->paidAtMs = nowMs;
    revenue_ += due;

    r.ok = true;
    r.amount = due;
    r.change = hasTendered ? tendered - due : 0;
    log_.add(nowMs, LogEvent(EventType::Payment, v->id).manual(v->manual).amount(due));
    return r;
}

ExitResult ParkingSystem::requestExit(const char* rawId, bool manualRequest) {
    const uint32_t nowMs = clock_.nowMs();
    ExitResult r{};
    char id[cfg::ID_BUF_LEN];
    const Vehicle* v = lookup(rawId, id, r.reason);
    logIdFor(rawId, id, r.id);
    if (r.reason == Reason::None) {
        r.due = dueAt(*v, nowMs);
        if (r.due > 0) r.reason = Reason::Unpaid;
    }

    if (r.reason != Reason::None) {
        LogEvent denied(EventType::ExitDenied, r.id);
        denied.reason(r.reason).manual(manualRequest || (v != nullptr && v->manual));
        if (r.reason == Reason::Unpaid) denied.amount(r.due);
        log_.add(nowMs, denied);
        return r;
    }
    r.open = true;
    return r;
}

Reason ParkingSystem::confirmExit(const char* rawId, bool manualRequest) {
    const uint32_t nowMs = clock_.nowMs();
    char id[cfg::ID_BUF_LEN];
    Reason why = Reason::None;
    Vehicle* v = lookup(rawId, id, why);
    if (why != Reason::None) return why;

    v->state = VehicleState::Exited;
    v->exitMs = nowMs;
    log_.add(nowMs, LogEvent(EventType::Exit, v->id)
                        .manual(manualRequest || v->manual)
                        .amount(v->paidTotal));
    return Reason::None;
}

void ParkingSystem::abortExit(const char* rawId, bool manualRequest) {
    const uint32_t nowMs = clock_.nowMs();
    char id[cfg::ID_BUF_LEN];
    Reason why = Reason::None;
    const Vehicle* v = lookup(rawId, id, why);
    if (why != Reason::None) return;
    log_.add(nowMs, LogEvent(EventType::ExitAborted, v->id)
                        .reason(Reason::Timeout)
                        .manual(manualRequest || v->manual));
}

}  // namespace park
