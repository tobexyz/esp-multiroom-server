// How the page shows a pairing with the static code: a name for each state of the session's attempt.
#pragma once
#include "server_session.h"

namespace mr {

/// "" (no attempt), "wait_device" (the attempt is started; the device waits for its operator's gesture, or starts), "enter_code" (the device started: the operator types its code),
/// "running" (the code is in; the keys are being checked).
inline const char* codeStateName(sp::ServerSession::PairState s) {
    using PS = sp::ServerSession::PairState;
    switch (s) {
        case PS::CodeWaitInit: return "wait_device";
        case PS::CodeWaitCode: return "enter_code";
        case PS::CodeWaitAuth:
        case PS::CodeWaitConfirm:
        case PS::CodeWaitFinalize: return "running";
        default: return "";
    }
}

}  // namespace mr
