#include "client_book.h"

#include <algorithm>
#include <cstring>

#include "pairing_token.h"
#include "sp_base64.h"

namespace mr {

namespace {
const size_t kMaxApproved = 32;
const size_t kMaxTokens = 8;
const size_t kMaxPins = 16;

bool validId(const std::string& id) {
    std::vector<uint8_t> raw;
    return id.size() == 43 && sp::base64UrlDecode(id, raw) && raw.size() == 32;
}
}  // namespace

sp::ClientCredentials ClientBook::lookupFor(const std::string& playerId, const std::string& clientId) {
    sp::ClientCredentials c;
    const sp::PairingRecord* r = records_.find(clientId);
    if (r != nullptr) {
        c.hasLongTerm = true;
        memcpy(c.longTerm, r->psk, 32);
    }
    auto t = tokens_.find(clientId);
    if (t != tokens_.end()) {
        c.hasPairingPsk = true;
        memcpy(c.pairingPsk, t->second.data(), 32);
    }
    c.approved = approved(clientId);
    if (!c.approved && !playerId.empty()) {
        auto pin = pins_.find(playerId);
        if (pin == pins_.end()) {
            // the operator selected this player: the first client under its name is it
            if (pins_.size() >= kMaxPins) pins_.erase(pins_.begin());
            pins_[playerId] = clientId;
            dirty_ = true;
            approve(clientId);
            c.approved = true;
        } else if (pin->second == clientId) {
            approve(clientId);
            c.approved = true;
        }
    }
    return c;
}

bool ClientBook::setToken(const std::string& tokenText, std::string& clientId, std::string& error) {
    uint8_t key[32], psk[32];
    if (!sp::parsePairingToken(tokenText, key, psk)) {
        error = "that is not a pairing token (it starts with SP:0)";
        return false;
    }
    clientId = sp::base64UrlEncode(key, 32);
    std::array<uint8_t, 32> a;
    memcpy(a.data(), psk, 32);
    memset(psk, 0, 32);
    if (tokens_.find(clientId) == tokens_.end()) {
        tokenOrder_.push_back(clientId);
        while (tokenOrder_.size() > kMaxTokens) {
            tokens_.erase(tokenOrder_.front());
            tokenOrder_.pop_front();
        }
    }
    tokens_[clientId] = a;
    return true;
}

void ClientBook::approve(const std::string& clientId) {
    if (approved(clientId)) return;
    approved_.push_back(clientId);
    while (approved_.size() > kMaxApproved) approved_.pop_front();
    dirty_ = true;
}

void ClientBook::revokeApproval(const std::string& clientId) {
    if (approved(clientId)) dirty_ = true;
    approved_.erase(std::remove(approved_.begin(), approved_.end(), clientId), approved_.end());
}

bool ClientBook::approved(const std::string& clientId) const { return std::find(approved_.begin(), approved_.end(), clientId) != approved_.end(); }

void ClientBook::onPaired(const std::string& clientId, const uint8_t longTermPsk[32], const std::string& name) {
    records_.put(clientId, longTermPsk, {}, name);
    dirty_ = true;
    tokens_.erase(clientId);
    tokenOrder_.erase(std::remove(tokenOrder_.begin(), tokenOrder_.end(), clientId), tokenOrder_.end());
    revokeApproval(clientId);  // a pairing replaces the approval
}

void ClientBook::onUnpaired(const std::string& clientId) {
    if (records_.remove(clientId)) dirty_ = true;
    revokeApproval(clientId);
}

ClientBook::Stored ClientBook::stored() const {
    Stored s;
    s.records = records_.serialise();
    for (const std::string& id : approved_) s.approved += id + "\n";
    for (const auto& p : pins_) s.pins += p.first + " " + p.second + "\n";
    return s;
}

bool ClientBook::restore(const Stored& stored) {
    sp::PairingRecords records(16);
    if (!records.parse(stored.records)) return false;
    std::deque<std::string> approved;
    size_t pos = 0;
    while (pos < stored.approved.size()) {
        size_t end = stored.approved.find('\n', pos);
        if (end == std::string::npos) end = stored.approved.size();
        std::string line = stored.approved.substr(pos, end - pos);
        pos = end + 1;
        if (line.empty()) continue;
        if (!validId(line)) return false;
        approved.push_back(line);
    }
    std::map<std::string, std::string> pins;
    pos = 0;
    while (pos < stored.pins.size()) {
        size_t end = stored.pins.find('\n', pos);
        if (end == std::string::npos) end = stored.pins.size();
        std::string line = stored.pins.substr(pos, end - pos);
        pos = end + 1;
        if (line.empty()) continue;
        size_t space = line.find(' ');
        if (space == std::string::npos || space == 0 || !validId(line.substr(space + 1))) return false;
        pins[line.substr(0, space)] = line.substr(space + 1);
    }
    while (approved.size() > kMaxApproved) approved.pop_front();
    records_ = records;
    approved_ = approved;
    pins_ = pins;
    dirty_ = false;
    return true;
}

}  // namespace mr
