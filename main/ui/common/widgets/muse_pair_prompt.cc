#include "ui/common/widgets/muse_pair_prompt.h"

#include <cstring>

#include <lvgl.h>

#include "assets/lang_config.h"
#include "business/muse/muse_ble.h"
#include "ui/common/widgets/screen_common.h"

namespace {
unsigned s_shown_prompt = 0;   // the prompt id already put on screen (a cancelled one is not shown again)
lv_obj_t* s_dialog = nullptr;  // our dialog, to close it when the prompt goes away

const char* Text(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
}  // namespace

void MusePairPromptPoll() {
    const unsigned prompt = valet::muse::GetPairPromptId();
    if (prompt == 0) {
        if (s_dialog != nullptr) {
            if (lv_obj_is_valid(s_dialog)) ScreenDismissChoiceDialog();
            s_dialog = nullptr;
        }
        s_shown_prompt = 0;
        return;
    }
    if (prompt == s_shown_prompt) return;
    ScreenDialogAction actions[] = {
        {Text("确认绑定", "Confirm"), [prompt]() { (void)valet::muse::ConfirmPairing(prompt); }},
        {Text("取消", "Cancel"), {}},
    };
    lv_obj_t* dialog = ScreenShowChoiceDialog(
        lv_layer_top(), Text("手机正在配对 Muse，是否确认绑定？", "A phone is pairing Muse. Confirm?"), actions, 2);
    if (dialog != nullptr) {  // null when another dialog is open: try again on the next tick
        s_dialog = dialog;
        s_shown_prompt = prompt;
    }
}
