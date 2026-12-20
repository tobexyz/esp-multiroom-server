#include <cstring>

#include "check.h"
#include "pairing_view.h"

using PS = sp::ServerSession::PairState;

TEST(pairing_view_names_the_states_of_a_code_attempt) {
    CHECK_STR(mr::codeStateName(PS::None), "");
    CHECK_STR(mr::codeStateName(PS::WaitInit), "");  // the Pairing PSK flow has no code
    CHECK_STR(mr::codeStateName(PS::Rehandshake), "");
    CHECK_STR(mr::codeStateName(PS::CodeWaitInit), "wait_device");
    CHECK_STR(mr::codeStateName(PS::CodeWaitCode), "enter_code");
    CHECK_STR(mr::codeStateName(PS::CodeWaitAuth), "running");
    CHECK_STR(mr::codeStateName(PS::CodeWaitConfirm), "running");
    CHECK_STR(mr::codeStateName(PS::CodeWaitFinalize), "running");
}
