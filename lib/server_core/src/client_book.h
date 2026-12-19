// What the server knows about the clients that connect to it: the pairing records (a long-term PSK per client), the pairing tokens the operator entered (kept in RAM
// until the pairing happens), the clients the operator approved for unpaired access, and which client a selected player is (so that another device under the same name is
// not taken for it). It answers the session's lookup when a client connects (sp::CredentialProvider) and changes when the session reports a pairing or an unpairing.
// Plain C++ without locking: the owner serialises the calls.
#pragma once
#include <array>
#include <deque>
#include <map>
#include <string>

#include "pairing_records.h"
#include "server_session.h"

namespace mr {

class ClientBook : public sp::CredentialProvider {
public:
    ClientBook() : records_(16) {}

    /// The credentials of a client for a connection that is not a selected player (a controller that dialled in): approved only if the operator approved it.
    sp::ClientCredentials lookup(const std::string& clientId) override { return lookupFor(std::string(), clientId); }

    /// The credentials for a connection to the player {@code playerId} that the operator selected (the name it announced): the first client that connects under that
    /// name is approved and remembered as that player; another client under the same name is not approved. An empty {@code playerId}: not a selected player.
    sp::ClientCredentials lookupFor(const std::string& playerId, const std::string& clientId);

    /// Reads the pairing token of a client (version 0) and keeps its pairing PSK for that client. @return false with the reason in error
    bool setToken(const std::string& tokenText, std::string& clientId, std::string& error);
    bool hasToken(const std::string& clientId) const { return tokens_.count(clientId) != 0; }
    size_t tokenCount() const { return tokens_.size(); }

    void approve(const std::string& clientId);
    void revokeApproval(const std::string& clientId);
    bool approved(const std::string& clientId) const;
    size_t approvedCount() const { return approved_.size(); }
    /// The operator replaced the device behind a player name: the next client under it is the player.
    void forgetPin(const std::string& playerId) {
        if (pins_.erase(playerId) > 0) dirty_ = true;
    }

    /// A pairing finished (the session reports it): keeps the record, uses up the token and discards the approval.
    void onPaired(const std::string& clientId, const uint8_t longTermPsk[32], const std::string& name);
    /// The client is unpaired (by the operator or the server): the record and the approval go.
    void onUnpaired(const std::string& clientId);

    const sp::PairingRecords& records() const { return records_; }

    /// Whether something that is stored changed since the last call (the owner then writes {@link #stored()} to the flash).
    bool takeDirty() {
        bool d = dirty_;
        dirty_ = false;
        return d;
    }

    /// What goes to the flash, as three texts.
    struct Stored {
        std::string records;   // sp::PairingRecords::serialise
        std::string approved;  // one client id per line
        std::string pins;      // "playerId clientId" per line
    };
    Stored stored() const;
    /// @return false (nothing changed) if a text is damaged
    bool restore(const Stored& stored);

private:
    sp::PairingRecords records_;
    std::deque<std::string> approved_;  // oldest first
    std::map<std::string, std::string> pins_;  // player id -> client id
    std::map<std::string, std::array<uint8_t, 32>> tokens_;
    std::deque<std::string> tokenOrder_;
    bool dirty_ = false;
};

}  // namespace mr
