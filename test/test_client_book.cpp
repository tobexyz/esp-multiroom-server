#include "check.h"
#include "client_book.h"
#include "curve25519.h"
#include "pairing_token.h"
#include "sp_base64.h"

namespace {
std::string idOf(int n, uint8_t* keyOut = nullptr) {
    uint8_t k[32];
    for (int i = 0; i < 32; i++) k[i] = (uint8_t)(n * 29 + i);
    if (keyOut != nullptr) memcpy(keyOut, k, 32);
    return sp::base64UrlEncode(k, 32);
}
void psk(uint8_t* out, uint8_t seed) {
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(seed * 3 + i);
}
}  // namespace

TEST(book_knows_nobody_at_first) {
    mr::ClientBook b;
    sp::ClientCredentials c = b.lookup(idOf(1));
    CHECK(!c.hasLongTerm && !c.hasPairingPsk && !c.approved);
}

TEST(book_a_token_is_kept_for_its_client_until_it_is_used) {
    mr::ClientBook b;
    uint8_t key[32], pairing[32];
    std::string id = idOf(1, key);
    psk(pairing, 9);
    std::string clientId, error;
    CHECK(b.setToken(sp::pairingToken(key, pairing), clientId, error));
    CHECK_EQ(clientId, id);
    sp::ClientCredentials c = b.lookup(id);
    CHECK(c.hasPairingPsk && memcmp(c.pairingPsk, pairing, 32) == 0);
    CHECK(!b.lookup(idOf(2)).hasPairingPsk);
    // the pairing uses it up and leaves a record
    uint8_t lt[32];
    psk(lt, 10);
    b.onPaired(id, lt, "Kitchen");
    c = b.lookup(id);
    CHECK(c.hasLongTerm && memcmp(c.longTerm, lt, 32) == 0);
    CHECK(!c.hasPairingPsk);
    CHECK(!c.approved);  // the approval is discarded by a pairing
    CHECK_EQ(b.records().find(id)->name, std::string("Kitchen"));
}

TEST(book_refuses_a_token_that_is_not_one) {
    mr::ClientBook b;
    std::string clientId, error;
    CHECK(!b.setToken("hello", clientId, error));
    CHECK(!error.empty());
    uint8_t code[24] = {1};
    CHECK(!b.setToken(sp::encodeToken('1', code, 24), clientId, error));  // a code token is not a pairing PSK token
    CHECK(!b.setToken("", clientId, error));
}

TEST(book_a_pairing_discards_the_approval_and_unpairing_removes_the_record) {
    mr::ClientBook b;
    std::string id = idOf(1);
    b.approve(id);
    CHECK(b.lookup(id).approved);
    uint8_t lt[32];
    psk(lt, 4);
    b.onPaired(id, lt, "");
    CHECK(!b.lookup(id).approved);
    CHECK(b.lookup(id).hasLongTerm);
    b.onUnpaired(id);
    CHECK(!b.lookup(id).hasLongTerm);
    CHECK(!b.lookup(id).approved);
}

TEST(book_the_operator_approves_and_revokes) {
    mr::ClientBook b;
    std::string id = idOf(1);
    CHECK(!b.approved(id));
    b.approve(id);
    CHECK(b.approved(id) && b.lookup(id).approved);
    b.revokeApproval(id);
    CHECK(!b.approved(id));
}

TEST(book_a_selected_player_approves_the_first_client_under_its_name_and_pins_it) {
    mr::ClientBook b;
    CHECK(b.lookupFor("kitchen", idOf(1)).approved);   // the operator put "kitchen" in the group: its first client is approved
    CHECK(b.approved(idOf(1)));
    CHECK(b.lookupFor("kitchen", idOf(1)).approved);   // and again
    CHECK(!b.lookupFor("kitchen", idOf(2)).approved);  // another device under the same name is not
    CHECK(!b.approved(idOf(2)));
    b.approve(idOf(2));                                // unless the operator says so
    CHECK(b.lookupFor("kitchen", idOf(2)).approved);
}

TEST(book_a_controller_is_never_approved_by_a_name) {
    mr::ClientBook b;
    CHECK(!b.lookupFor("", idOf(5)).approved);
    CHECK(!b.lookup(idOf(5)).approved);
}

TEST(book_changing_the_pin_of_a_player_lets_a_replacement_in) {
    mr::ClientBook b;
    CHECK(b.lookupFor("kitchen", idOf(1)).approved);
    b.forgetPin("kitchen");  // the operator replaced the device
    CHECK(b.lookupFor("kitchen", idOf(2)).approved);
}

TEST(book_is_stored_and_read_back) {
    mr::ClientBook b;
    uint8_t lt[32];
    psk(lt, 6);
    b.onPaired(idOf(1), lt, "Living room");
    b.approve(idOf(2));
    b.lookupFor("kitchen", idOf(3));
    mr::ClientBook::Stored s = b.stored();
    mr::ClientBook back;
    CHECK(back.restore(s));
    CHECK(back.lookup(idOf(1)).hasLongTerm);
    CHECK_EQ(back.records().find(idOf(1))->name, std::string("Living room"));
    CHECK(back.approved(idOf(2)));
    CHECK(back.approved(idOf(3)));
    CHECK(!back.lookupFor("kitchen", idOf(4)).approved);  // the pin came back
    mr::ClientBook::Stored bad = s;
    bad.approved = "not an id\n";
    CHECK(!back.restore(bad));
}

TEST(book_lists_what_the_page_shows) {
    mr::ClientBook b;
    uint8_t lt[32];
    psk(lt, 7);
    b.onPaired(idOf(1), lt, "A");
    b.onPaired(idOf(2), lt, "B");
    CHECK_EQ(b.records().size(), (size_t)2);
    b.onUnpaired(idOf(1));
    CHECK_EQ(b.records().size(), (size_t)1);
}

TEST(book_keeps_a_bounded_number_of_approvals_and_tokens) {
    mr::ClientBook b;
    for (int i = 0; i < 100; i++) b.approve(idOf(i));
    CHECK(b.approvedCount() <= 32);
    CHECK(b.approved(idOf(99)));  // the newest stay
    uint8_t key[32], pairing[32];
    psk(pairing, 1);
    for (int i = 0; i < 40; i++) {
        idOf(i, key);
        std::string c, e;
        CHECK(b.setToken(sp::pairingToken(key, pairing), c, e));
    }
    CHECK(b.tokenCount() <= 8);
}

TEST(book_says_when_something_that_is_stored_changed) {
    mr::ClientBook b;
    CHECK(!b.takeDirty());
    b.lookup(idOf(1));  // a lookup of an unknown client changes nothing
    CHECK(!b.takeDirty());
    b.lookupFor("kitchen", idOf(1));  // the pin and the approval
    CHECK(b.takeDirty());
    CHECK(!b.takeDirty());
    b.lookupFor("kitchen", idOf(1));  // the same again: nothing new
    CHECK(!b.takeDirty());
    uint8_t lt[32];
    psk(lt, 2);
    b.onPaired(idOf(1), lt, "");
    CHECK(b.takeDirty());
    b.onUnpaired(idOf(1));
    CHECK(b.takeDirty());
    b.onUnpaired(idOf(1));  // nothing to remove
    CHECK(!b.takeDirty());
}
