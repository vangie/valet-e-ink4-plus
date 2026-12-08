#include <cassert>
#include "business/telephony/phone_poll_confirmation.h"

int main() {
    // The 19:03 trace from the device: dialling, one timeout, then empty replies.
    // The far end still showed the call, so a gap must not end it after three replies.
    PhonePollConfirmation interrupted;
    interrupted.OnCallPresent();
    assert(!interrupted.OnQueryError());
    assert(interrupted.AfterGap());
    for (int i = 0; i < PhonePollConfirmation::kEmptyRepliesAfterGap - 1; ++i) assert(!interrupted.OnEmptyReply());
    assert(interrupted.OnEmptyReply());

    // If a valid call arrives during confirmation, keep it alive and go back to the short rule.
    PhonePollConfirmation recovered;
    recovered.OnCallPresent();
    assert(!recovered.OnQueryError());
    assert(!recovered.OnQueryError());
    assert(!recovered.OnEmptyReply());
    recovered.OnCallPresent();
    assert(!recovered.AfterGap());
    assert(!recovered.OnEmptyReply());
    assert(recovered.OnEmptyReply());

    // A timeout between empty replies restarts the longer count.
    PhonePollConfirmation absent_after_timeout;
    absent_after_timeout.OnCallPresent();
    assert(!absent_after_timeout.OnEmptyReply());
    assert(!absent_after_timeout.OnQueryError());
    for (int i = 0; i < PhonePollConfirmation::kEmptyRepliesAfterGap - 1; ++i) {
        assert(!absent_after_timeout.OnEmptyReply());
    }
    assert(absent_after_timeout.OnEmptyReply());

    // Without a gap, two empty replies end a call that was seen.
    PhonePollConfirmation normal;
    normal.OnCallPresent();
    assert(!normal.OnEmptyReply());
    assert(normal.OnEmptyReply());

    PhonePollConfirmation no_call;
    assert(!no_call.HasSeenCall());
    for (int i = 0; i < 8; ++i) assert(!no_call.OnEmptyReply());
    for (int i = 0; i < 3; ++i) assert(!no_call.OnQueryError());
    assert(no_call.OnQueryError());
}
