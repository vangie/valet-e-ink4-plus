#pragma once

// A failed query is not an empty call list. On the device, the modem stopped
// answering a few seconds into a call and then reported an empty list while the
// far end still showed the call as connected. After such a gap, keep the call on
// screen for about nine seconds of consecutive empty replies (polled every 1.5 s)
// before treating a known call as ended.
class PhonePollConfirmation {
public:
    static constexpr int kEmptyReplies = 2;
    static constexpr int kEmptyRepliesAfterGap = 6;

    bool OnQueryError() {
        empty_replies_ = 0;
        recovering_ = true;
        return ++query_errors_ >= 4;
    }

    void OnCallPresent() {
        query_errors_ = 0;
        empty_replies_ = 0;
        recovering_ = false;
        seen_call_ = true;
    }

    bool OnEmptyReply() {
        query_errors_ = 0;
        return seen_call_ && ++empty_replies_ >= (recovering_ ? kEmptyRepliesAfterGap : kEmptyReplies);
    }

    bool HasSeenCall() const { return seen_call_; }
    /** @brief The modem stopped answering since the call was last seen. */
    bool AfterGap() const { return recovering_; }

private:
    int query_errors_ = 0;
    int empty_replies_ = 0;
    bool recovering_ = false;
    bool seen_call_ = false;
};
