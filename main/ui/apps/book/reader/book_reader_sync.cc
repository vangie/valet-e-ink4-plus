#include "ui/apps/book/reader/book_reader_sync.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "assets/lang_config.h"
#include "ui/apps/book/book_nav.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/common/widgets/screen_common.h"

void BookReaderApplySyncedPosition(const std::string& path, int x10, int spine, bool from_weread) {
    auto& st = Book_State();
    if (!st.reader.session || !st.reader.session->IsOpen() || st.reader.session->Info().path != path ||
        st.reader.read_chrome != BookUiState::ReadChrome::kReading) {
        return;
    }
    bool jumped = false;
    if (spine >= 0 && spine != st.reader.session->SourceChapterIndex()) {
        jumped = RequestReaderNavigation(BookSession::NavigationKind::kToc, spine);
    } else if (x10 >= 0) {
        jumped = RequestReaderNavigation(BookSession::NavigationKind::kProgress, x10);
    }
    if (!jumped) {
        return;
    }
    const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
    char text[96];
    std::snprintf(text, sizeof(text), "%s %d%%",
                  from_weread ? (zh ? "已同步微信读书进度" : "Synced WeRead progress")
                              : (zh ? "接着别处读到的地方" : "Continued from elsewhere"),
                  (std::max(0, x10) + 5) / 10);
    ScreenShowToast(text);
}
