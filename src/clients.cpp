#include "clients.h"

#include <array>

#include "client_book.h"
#include "event_log.h"
#include "kit_guard.h"
#include "sp_base64.h"
#include "store.h"

namespace clients {

namespace {

const char kRecordsKey[] = "srvrec";
const char kApprovedKey[] = "srvappr";
const char kPinsKey[] = "srvpin";
const int kMaxLive = 12;

SemaphoreHandle_t gMutex = nullptr;
mr::ClientBook gBook;

struct Slot {
    bool used = false;
    Info info;
    bool cmdApprove = false;
    bool cmdUnpair = false;
    bool cmdToken = false;
    uint8_t token[32] = {0};
};
Slot gSlots[kMaxLive];

// call with the lock held
void persist() {
    if (!gBook.takeDirty()) return;
    mr::ClientBook::Stored s = gBook.stored();
    store::putString(kRecordsKey, String(s.records.c_str()));
    store::putString(kApprovedKey, String(s.approved.c_str()));
    store::putString(kPinsKey, String(s.pins.c_str()));
}

std::string shortId(const std::string& id) { return id.substr(0, 8); }
}  // namespace

void begin() {
    if (gMutex != nullptr) return;
    gMutex = xSemaphoreCreateMutex();
    mr::ClientBook::Stored s;
    s.records = store::getString(kRecordsKey, "").c_str();
    s.approved = store::getString(kApprovedKey, "").c_str();
    s.pins = store::getString(kPinsKey, "").c_str();
    kit::Guard g(gMutex);
    if (!gBook.restore(s)) event_log::add("the stored pairings are damaged: the clients have to pair again");
}

sp::ClientCredentials Provider::lookup(const std::string& clientId) {
    if (gMutex == nullptr) return sp::ClientCredentials();
    kit::Guard g(gMutex);
    sp::ClientCredentials c = gBook.lookupFor(playerId_, clientId);
    persist();
    return c;
}

void Listener::onPaired(const std::string& clientId, const uint8_t longTermPsk[32]) {
    std::string name = session_ != nullptr ? session_->client().name : std::string();
    {
        kit::Guard g(gMutex);
        gBook.onPaired(clientId, longTermPsk, name);
        persist();
    }
    event_log::add("%s: paired with %s (%s)", source_.c_str(), name.c_str(), shortId(clientId).c_str());
}

void Listener::onUnpaired(const std::string& clientId) {
    {
        kit::Guard g(gMutex);
        gBook.onUnpaired(clientId);
        persist();
    }
    event_log::add("%s: unpaired %s", source_.c_str(), shortId(clientId).c_str());
}

void Listener::onHeld(sp::Hold reason) {
    const char* text = reason == sp::Hold::PairingRequired ? "needs pairing (it does not take unpaired servers)"
                       : reason == sp::Hold::ApprovalRequired ? "waits for your approval"
                       : reason == sp::Hold::CredentialMismatch ? "has lost its pairing: pair it again"
                                                                : "pairing did not finish";
    event_log::add("%s: %s", source_.c_str(), text);
}

void Listener::onPairingFailed(const std::string& reason) { event_log::add("%s: pairing ended (%s)", source_.c_str(), reason.c_str()); }

Live::Live(const std::string& source) : slot_(-1) {
    if (gMutex == nullptr) return;
    kit::Guard g(gMutex);
    for (int i = 0; i < kMaxLive; i++) {
        if (gSlots[i].used) continue;
        gSlots[i] = Slot();
        gSlots[i].used = true;
        gSlots[i].info.source = source;
        gSlots[i].info.state = "connecting";
        slot_ = i;
        return;
    }
}

Live::~Live() {
    if (slot_ < 0) return;
    kit::Guard g(gMutex);
    gSlots[slot_] = Slot();
}

void Live::update(sp::ServerSession& session) {
    if (slot_ < 0) return;
    kit::Guard g(gMutex);
    Info& i = gSlots[slot_].info;
    i.clientId = session.client().clientId;
    i.name = session.client().name;
    i.product = session.client().productName;
    i.paired = session.paired();
    i.state = session.active() ? "active" : session.phase() == sp::ServerSession::Held ? "held" : "connecting";
    sp::Hold h = session.hold();
    i.hold = h == sp::Hold::PairingRequired ? "pairing_required"
             : h == sp::Hold::ApprovalRequired ? "approval_required"
             : h == sp::Hold::CredentialMismatch ? "credential_mismatch"
             : h == sp::Hold::PairingFailed ? "pairing_failed"
                                            : "";
    i.tokenKnown = !i.clientId.empty() && gBook.hasToken(i.clientId);
}

void Live::apply(sp::ServerSession& session) {
    if (slot_ < 0) return;
    bool approve = false, unpair = false, token = false;
    uint8_t psk[32];
    {
        kit::Guard g(gMutex);
        Slot& s = gSlots[slot_];
        approve = s.cmdApprove;
        unpair = s.cmdUnpair;
        token = s.cmdToken;
        if (token) memcpy(psk, s.token, 32);
        s.cmdApprove = s.cmdUnpair = s.cmdToken = false;
        memset(s.token, 0, 32);
    }
    if (approve) session.approve();
    if (unpair) session.unpair();
    if (token) {
        std::vector<uint8_t> key;
        if (sp::base64UrlDecode(session.client().clientId, key) && key.size() == 32) {
            if (!session.pairWithToken(key.data(), psk)) event_log::add("%s: cannot pair now", shortId(session.client().clientId).c_str());
        }
        memset(psk, 0, 32);
    }
}

std::vector<Info> live() {
    std::vector<Info> out;
    if (gMutex == nullptr) return out;
    kit::Guard g(gMutex);
    for (const Slot& s : gSlots) {
        if (s.used) out.push_back(s.info);
    }
    return out;
}

std::vector<Record> records() {
    std::vector<Record> out;
    if (gMutex == nullptr) return out;
    kit::Guard g(gMutex);
    for (const sp::PairingRecord& r : gBook.records().all()) out.push_back({r.peerId, r.name});
    return out;
}

bool setToken(const std::string& text, std::string& clientId, std::string& error) {
    if (gMutex == nullptr) {
        error = "not ready";
        return false;
    }
    kit::Guard g(gMutex);
    if (!gBook.setToken(text, clientId, error)) return false;
    sp::ClientCredentials c = gBook.lookup(clientId);
    for (Slot& s : gSlots) {
        if (s.used && s.info.clientId == clientId) {
            s.cmdToken = true;
            memcpy(s.token, c.pairingPsk, 32);
        }
    }
    return true;
}

bool approve(const std::string& clientId) {
    if (gMutex == nullptr) return false;
    kit::Guard g(gMutex);
    gBook.approve(clientId);
    for (Slot& s : gSlots) {
        if (s.used && s.info.clientId == clientId) s.cmdApprove = true;
    }
    persist();
    return true;
}

bool unpair(const std::string& clientId) {
    if (gMutex == nullptr) return false;
    kit::Guard g(gMutex);
    bool connected = false;
    for (Slot& s : gSlots) {
        if (s.used && s.info.clientId == clientId && s.info.paired) {
            s.cmdUnpair = true;  // the session tells the client; the listener removes the record
            connected = true;
        }
    }
    if (!connected) {
        gBook.onUnpaired(clientId);
        persist();
    }
    return true;
}

}  // namespace clients
