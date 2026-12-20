// The Sendspin clients as the operator sees them: who is connected (players this server dials, controllers that dial it), whether the session is paired, what the server
// waits for (a pairing token, an approval), the pairing records, and the commands of the operator (enter a token, approve, unpair) which reach the task that owns the session.
// The records, the approvals and the pins are in the flash; the tokens are kept in RAM until the pairing happens.
#pragma once
#include <Arduino.h>

#include <string>
#include <vector>

#include "server_session.h"

namespace clients {

/// Loads the book from the flash. Call after kit::begin().
void begin();

/// The credentials of a connection for its session: {@code playerId} is the id of a player the operator selected (a connection this server made), empty for a controller.
class Provider : public sp::CredentialProvider {
public:
    explicit Provider(const std::string& playerId) : playerId_(playerId) {}
    sp::ClientCredentials lookup(const std::string& clientId) override;

private:
    std::string playerId_;
};

/// What a session tells the book. A task derives its own listener from it and keeps these callbacks.
class Listener : public sp::ServerSessionListener {
public:
    explicit Listener(const std::string& source) : source_(source) {}
    void attach(sp::ServerSession* session) { session_ = session; }
    void onPaired(const std::string& clientId, const uint8_t longTermPsk[32]) override;
    void onUnpaired(const std::string& clientId) override;
    void onHeld(sp::Hold reason) override;
    void onPairingFailed(const std::string& reason) override;

private:
    std::string source_;
    sp::ServerSession* session_ = nullptr;
};

/// One connection in the list of the page; the task that owns the session publishes it and carries out the commands of the operator.
class Live {
public:
    /// @param source for the page: "player kitchen", "controller"
    explicit Live(const std::string& source);
    ~Live();
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;
    /// Publishes what the session knows (call about twice a second).
    void update(sp::ServerSession& session);
    /// Carries out what the operator asked for this client (call in the loop of the task).
    void apply(sp::ServerSession& session);

private:
    int slot_;
};

struct Info {
    std::string source;
    std::string clientId;
    std::string name;
    std::string product;
    std::string state;  // "connecting", "active", "held"
    std::string hold;   // "pairing_required", "approval_required", "credential_mismatch", "pairing_failed" or ""
    bool paired = false;
    bool tokenKnown = false;  // the operator entered a token for this client that is not used yet
    bool offersCode = false;  // the client offers the static pairing code (and the session is not paired or running a pairing)
    std::string codeState;    // "", "wait_device", "enter_code", "running" (see mr::codeStateName)
    std::string deviceMessage;  // what the device said while it holds the attempt back, for the operator (from an unauthenticated peer: shown as the device's)
};
std::vector<Info> live();

struct Record {
    std::string id;
    std::string name;
};
std::vector<Record> records();

/// The operator enters a pairing token (of a speaker, a controller...). @return false with the reason in error; clientId is the client the token is for
bool setToken(const std::string& text, std::string& clientId, std::string& error);
/// The operator picks the static pairing code for a connected client (the device then waits for its operator's gesture, if it has no open pairing window).
bool startCode(const std::string& clientId);
/// The operator types the code of the device (8 digits). @return false if the client is not connected or the entry is not 8 digits
bool enterCode(const std::string& clientId, const std::string& typed);
/// The operator approves a client for unpaired access.
bool approve(const std::string& clientId);
/// The operator unpairs a client: a connected one is told (server/unpair); the record goes either way.
bool unpair(const std::string& clientId);

}  // namespace clients
