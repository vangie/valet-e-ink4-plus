#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include "ui/common/runtime/input/screen_gesture.h"
#include <string_view>
#include <vector>
#include <esp_log.h>
#include "assets/lang_config.h"
#include "boards/common/storage/sd_access.h"
#include "business/ime/dictionary_download.h"
#include "infra/storage/sd_paths.h"
#include "infra/ime/zh_CN/pinyin_composition.h"
#include "ui/common/widgets/screen_keyboard.h"
#include "ui/common/widgets/screen_pinyin_dict.h"
#include "ui/common/widgets/ime/zh_CN/screen_pinyin_input.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/common/drawing/adapter/epd_refresh.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/drawing/ui_scale.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/modal.h"
#include "ui/common/drawing/adapter/epd_refresh.h"

struct ScreenKeyboardSession {
    lv_obj_t* root = nullptr; // 会话所属的键盘卡片
    lv_obj_t* input = nullptr; // 输入框删除时解除绑定
    lv_obj_t* field = nullptr; // 允许继续编辑的输入区域
    lv_obj_t* content = nullptr; // 随键盘收缩的内容视口，输入栏始终由页面持有
    lv_coord_t content_height = 0; // 键盘收起时恢复的原始高度样式
    lv_coord_t content_limit = 0; // 展开前的实际视口高度
    std::string hint; // 编辑期间暂存的占位提示
    std::function<void()> dismiss; // 可选的业务布局或容器清理
    UiModal modal; // 返回及离页事件的所有权
    ScreenKeyboardSession* next = nullptr; // UI 任务内维护的会话链表
    bool active = false; // 当前是否处于编辑状态
};

static ScreenKeyboardSession* s_keyboard_sessions = nullptr;

static bool KeyboardContains(lv_obj_t* parent, lv_obj_t* object) {
    for (; object; object = lv_obj_get_parent(object)) {
        if (object == parent) {
            return true;
        }
    }
    return false;
}

static ScreenKeyboardSession* KeyboardSession(lv_obj_t* root) {
    for (auto* session = s_keyboard_sessions; session; session = session->next) {
        if (session->root == root) {
            return session;
        }
    }
    return nullptr;
}

static void KeyboardFitContent(ScreenKeyboardSession* session) {
    if (!session->content) {
        return;
    }
    lv_coord_t height = session->content_height;
    if (session->active) {
        lv_area_t parent, content;
        lv_obj_get_content_coords(lv_obj_get_parent(session->root), &parent);
        lv_obj_get_coords(session->content, &content);
        height = std::min<lv_coord_t>(session->content_limit,
            parent.y2 + 1 - lv_obj_get_style_height(session->root, LV_PART_MAIN) - content.y1 - UiSy(8));
    }
    lv_obj_set_height(session->content, session->active ? std::max<lv_coord_t>(1, height) : height);
    if (!session->active) {
        lv_obj_update_layout(session->content);
    }
}

static void KeyboardSetActive(ScreenKeyboardSession* session, bool active) {
    session->active = active;
    KeyboardFitContent(session);
    if (!session->input) {
        return;
    }
    auto* input = session->input;
    lv_textarea_set_placeholder_text(input, active ? "" : session->hint.c_str());
    lv_obj_set_state(input, LV_STATE_FOCUSED, active);
    // 显式指定光标边框透明度，避免清除主题后只设置宽度仍不可见。
    lv_obj_set_style_anim_duration(input, 0, LV_PART_CURSOR);
    lv_obj_set_style_bg_opa(input, LV_OPA_TRANSP, LV_PART_CURSOR);
    lv_obj_set_style_border_color(input, UiColorForeground(), LV_PART_CURSOR);
    lv_obj_set_style_border_opa(input, LV_OPA_COVER, LV_PART_CURSOR);
    lv_obj_set_style_border_width(input, UiSx(2), LV_PART_CURSOR);
    lv_obj_set_style_border_side(input, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
    lv_obj_set_style_pad_all(input, 0, LV_PART_CURSOR);
    lv_obj_set_style_pad_left(input, -UiSx(2), LV_PART_CURSOR);
    lv_obj_set_style_opa(input, active ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_CURSOR);
    if (active) {
        lv_obj_send_event(input, LV_EVENT_FOCUSED, nullptr);
    }
}

static void KeyboardHide(ScreenKeyboardSession* session) {
    KeyboardSetActive(session, false);
    lv_obj_add_flag(session->root, LV_OBJ_FLAG_HIDDEN);
    lv_display_send_event(lv_obj_get_display(session->root), LV_EVENT_INDEV_RESET, nullptr);
    EpdRequestScreenChange();
    // 回调可以销毁会话及其父页面，调用后不再访问会话。
    auto dismiss = session->dismiss;
    if (dismiss) {
        dismiss();
    }
}

static void KeyboardPointerEvent(lv_event_t* event) {
    auto* session = static_cast<ScreenKeyboardSession*>(lv_event_get_user_data(event));
    if (!session->active || !UiModal::IsTop(session->root)) {
        return;
    }
    auto* target = static_cast<lv_obj_t*>(lv_event_get_param(event));
    if (KeyboardContains(session->root, target) || KeyboardContains(session->input, target) ||
        KeyboardContains(session->field, target)) {
        return;
    }
    auto* indev = static_cast<lv_indev_t*>(lv_event_get_target(event));
    lv_indev_reset(indev, nullptr);
    lv_indev_wait_release(indev);
    KeyboardHide(session);
}

static void KeyboardInputEvent(lv_event_t* event) {
    auto* session = static_cast<ScreenKeyboardSession*>(lv_event_get_user_data(event));
    if (lv_event_get_target_obj(event) == session->content && lv_event_get_code(event) == LV_EVENT_DELETE) {
        KeyboardSetActive(session, false);
        lv_obj_add_flag(session->root, LV_OBJ_FLAG_HIDDEN);
        session->content = nullptr;
        session->field = nullptr;
        return;
    }
    if (lv_event_get_target_obj(event) != session->input) {
        return;
    }
    if (lv_event_get_code(event) == LV_EVENT_DELETE) {
        session->input = nullptr;
        session->field = nullptr;
        KeyboardSetActive(session, false);
        lv_obj_add_flag(session->root, LV_OBJ_FLAG_HIDDEN);
    } else if (lv_event_get_code(event) == LV_EVENT_CLICKED) {
        ScreenKeyboardShow(session->root);
    }
}

static void KeyboardCardEvent(lv_event_t* event) {
    auto* session = static_cast<ScreenKeyboardSession*>(lv_event_get_user_data(event));
    if (lv_event_get_target_obj(event) != session->root) {
        return;
    }
    if (lv_event_get_code(event) == LV_EVENT_SIZE_CHANGED) {
        KeyboardFitContent(session);
        return;
    }
    if (lv_event_get_code(event) != LV_EVENT_DELETE) {
        return;
    }
    KeyboardSetActive(session, false);
    EpdRequestScreenChange();
    if (session->input) {
        lv_obj_remove_event_cb_with_user_data(session->input, KeyboardInputEvent, session);
    }
    if (session->content) {
        lv_obj_remove_event_cb_with_user_data(session->content, KeyboardInputEvent, session);
    }
    for (auto* indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) {
        lv_indev_remove_event_cb_with_user_data(indev, KeyboardPointerEvent, session);
    }
    auto** link = &s_keyboard_sessions;
    while (*link && *link != session) {
        link = &(*link)->next;
    }
    if (*link) {
        *link = session->next;
    }
    delete session;
}

void ScreenKeyboardPrepareInput(lv_obj_t* input) {
    lv_obj_remove_state(input, LV_STATE_FOCUSED);
    lv_obj_set_style_anim_duration(input, 0, LV_PART_CURSOR);
    lv_obj_set_style_opa(input, LV_OPA_TRANSP, LV_PART_CURSOR);
}

void ScreenKeyboardBindInput(lv_obj_t* keyboard, lv_obj_t* input, std::function<void()> dismiss,
                             lv_obj_t* field, lv_obj_t* content) {
    auto* session = KeyboardSession(keyboard);
    if (!session) {
        return;
    }
    if (session->input != input) {
        std::string hint = input ? lv_textarea_get_placeholder_text(input) : "";
        KeyboardSetActive(session, false);
        if (session->input) {
            lv_obj_remove_event_cb_with_user_data(session->input, KeyboardInputEvent, session);
        }
        session->input = input;
        session->hint = std::move(hint);
        if (input) {
            lv_obj_add_event_cb(input, KeyboardInputEvent, LV_EVENT_ALL, session);
        }
    }
    if (session->content != content) {
        if (session->content) {
            KeyboardSetActive(session, false);
            lv_obj_remove_event_cb_with_user_data(session->content, KeyboardInputEvent, session);
        }
        session->content = nullptr;
        if (content) {
            lv_obj_update_layout(content);
            session->content_height = lv_obj_get_style_height(content, LV_PART_MAIN);
            session->content_limit = lv_obj_get_height(content);
            lv_obj_add_event_cb(content, KeyboardInputEvent, LV_EVENT_DELETE, session);
        }
        session->content = content;
    }
    session->field = field ? field : input;
    session->dismiss = std::move(dismiss);
    KeyboardFitContent(session);
    ScreenKeyboardShow(keyboard);
}

void ScreenKeyboardShow(lv_obj_t* keyboard) {
    if (auto* session = KeyboardSession(keyboard)) {
        if (session->active && !lv_obj_has_flag(keyboard, LV_OBJ_FLAG_HIDDEN)) {
            return;
        }
        // 切换输入目标时由公共层结束旧会话，避免两个输入框同时持有焦点。
        while (true) {
            ScreenKeyboardSession* previous = nullptr;
            for (auto* current = s_keyboard_sessions; current; current = current->next) {
                if (current != session && current->active && lv_obj_is_visible(current->root)) {
                    previous = current;
                    break;
                }
            }
            if (!previous) {
                break;
            }
            KeyboardHide(previous);
            session = KeyboardSession(keyboard);
            if (!session) {
                return;
            }
        }
        lv_obj_remove_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
        KeyboardSetActive(session, true);
        lv_obj_move_foreground(keyboard);
        EpdRequestScreenChange();
    }
}

bool ScreenKeyboardDismiss() {
    for (auto* session = s_keyboard_sessions; session; session = session->next) {
        if (session->active && UiModal::IsTop(session->root)) {
            KeyboardHide(session);
            return true;
        }
    }
    return false;
}

static constexpr const char* kKbTag = "ScreenKeyboard";

enum class ScreenKeyboardKbMode : uint8_t { kEn = 0, kSym = 1, kMore = 2 };  // 字母、数字符号、扩展符号
static constexpr int kKbCols = 10;                                           // 每行键位上限
static constexpr int kKbRows = 4;                                            // 固定四行
static constexpr int kKbKeysCap = kKbCols * kKbRows;                         // 键位容量
static constexpr lv_coord_t kKbGap = UiSx(7);                                // 按键间距
static constexpr int kCandSlots = 7;                                         // 中文每页最多候选
static constexpr int kCandSlotsEn = 4;                                       // 英文提示每页最多候选
static constexpr lv_coord_t kCandBarH = UiSy(54);                            // 候选词栏高度
static constexpr lv_coord_t kCandLabelZhW = UiSx(96);                        // 拼音字母显示宽度
static constexpr lv_coord_t kCandLabelEnW = UiSx(72);                        // 「提示」显示宽度
static constexpr lv_coord_t kCandPageW = UiSx(40);                           // 翻页键宽度
static constexpr lv_coord_t kCandGap = UiSx(6);                              // 候选栏列间距
static constexpr size_t kEnglishSdWords = 24;                                // 英文补全从词库最多取词数

enum class ScreenKeyboardKbAction : uint8_t {
    kChar = 0,    // 输入字符
    kBackspace,   // 删除末尾字符
    kLanguage,    // 调用方提供的输入语言键
    kShift,       // 切换大小写
    kModeEn,      // 切换字母
    kModeSym,     // 切换数字与常用符号
    kModeMore,    // 切换扩展符号
    kToggleLang,  // 切换中/英文
    kConfirm,     // 确认当前输入
    kSpace,       // 输入空格
    kReturn,      // 输入回车（2.0.90；Valet 键盘底排放中/英键，暂不摆回车）
    kEmpty,       // 不创建按键
};

// SD 词库（fonts_ime/zh-CN/pinyin-dictionary.bin）状态；不可用时本次挂载内改用内置字表
enum class ScreenKeyboardDict : uint8_t { kUnknown, kReady, kUnavailable };
// 最近一次后台查询的用途
enum class ScreenKeyboardLookup : uint8_t { kNone, kPinyin, kEnglish, kProbe };  // kProbe：打开时探一下有没有词库

struct ScreenKeyboardKbKeyDesc {
    const char* label = nullptr;                                    // 显示
    ScreenKeyboardKbAction action = ScreenKeyboardKbAction::kChar;  // 按键动作
};

struct ScreenKeyboardKeyFeedback {
    uint32_t tick = 0;      // 按下时间。
    uint32_t sequence = 0;  // 按下时的落墨序号。
};

static void Strip(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

// 将 UTF-8 字符串拆分为单字列表
static void SplitUtf8Chars(const char* s, std::vector<std::string>& out) {
    if (!s) {
        return;
    }
    while (*s) {
        const unsigned char c = static_cast<unsigned char>(*s);
        size_t len = 1;
        if ((c & 0x80) == 0) {
            len = 1;
        } else if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        }
        out.emplace_back(s, len);
        s += len;
    }
}

// 词库不可用时的英文补全（偏书籍 / OPDS 场景）
static const char* const kEnWords[] = {
    "books", "book", "library", "calibre", "gutenberg", "opds", "feed", "catalog",
    "reader", "shelf", "admin", "user", "pass", "token", "auth", "api", "www.",
    "pride", "prejudice", "moby", "dick", "art", "war", "analects", "history",
    "science", "fiction", "philosophy", "classic", "novel", "poetry", "english",
    "world", "time", "life", "story", "love", "human", "nature", "future",
};


lv_obj_t* ScreenKeyboardCreateInputBar(lv_obj_t* parent, lv_obj_t* input, lv_coord_t height, lv_event_cb_t send) {
    auto* bar = lv_obj_create(parent);
    Strip(bar);
    const lv_coord_t line_height = lv_obj_get_style_text_font(input, LV_PART_MAIN)->line_height;
    lv_obj_set_size(bar, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, UiSx(8), 0);
    lv_obj_set_parent(input, bar);
    lv_obj_set_width(input, 0);
    lv_obj_set_flex_grow(input, 1);
    lv_textarea_set_one_line(input, false);
    lv_obj_set_height(input, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(input, height, 0);
    lv_obj_set_style_max_height(input, height + 3 * line_height, 0);
    lv_obj_set_style_border_width(input, 1, 0);
    lv_obj_set_style_border_color(input, UiColorForeground(), 0);
    lv_obj_set_style_radius(input, UiSx(8), 0);
    lv_obj_set_style_pad_left(input, UiSx(8), 0);
    lv_obj_set_style_pad_ver(input, std::max<lv_coord_t>(0, (height - line_height - 2) / 2), 0);
    lv_obj_set_scroll_dir(input, LV_DIR_VER);
    lv_obj_clear_flag(input, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_set_scrollbar_mode(input, LV_SCROLLBAR_MODE_OFF);
    auto* button = lv_obj_create(bar);
    Strip(button);
    lv_obj_set_size(button, UiSx(40), height);
    lv_obj_set_style_radius(button, UiSx(8), 0);
    lv_obj_set_style_bg_color(button, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    HapticAttachClick(button);
    lv_obj_add_event_cb(button, send, LV_EVENT_CLICKED, nullptr);
    static const lv_point_precise_t arrow[] = {{0, UiSy(8)}, {UiSx(8), 0}, {UiSx(16), UiSy(8)},
                                              {UiSx(8), 0}, {UiSx(8), UiSy(20)}};
    auto* glyph = lv_line_create(button);
    lv_line_set_points(glyph, arrow, 5);
    lv_obj_set_style_line_color(glyph, lv_color_white(), 0);
    lv_obj_set_style_line_width(glyph, UiSx(2), 0);
    lv_obj_clear_flag(glyph, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(glyph);
    return bar;
}

struct ScreenKeyboardKeyboard {
    lv_obj_t* root = nullptr;                               // 键盘容器。
    lv_obj_t* keys[kKbKeysCap] = {};                        // 按键对象。
    ScreenKeyboardKbMode mode = ScreenKeyboardKbMode::kEn;  // 当前字符布局。
    const char* language_label = nullptr;  // 可选语言键文案，由语言资源或静态字符串持有
    void (*switch_language)(void*) = nullptr;  // 使用原调用方上下文
    bool upper = false;          // 大写状态。
    bool allow_zh = false;       // 是否显示中/英切换及顶部提示候选栏。
    bool zh_mode = false;        // 当前是否为中文拼音模式。
    bool url_hint_mode = false;  // 英文模式下是否启用 URL 前缀/后缀连续补全。
    bool is_assoc = false;       // 当前候选栏展示的是否为选字后的联想字。
    std::string py_buf;          // 当前正在输入的拼音串（不进输入框，显示在候选栏左侧）。
    std::string ctx_text;        // 当前外部输入框的文本（用于英文单词/URL 连续补全）。

    // 候选来源：内置字表 / 英文提示用 list；SD 词库结果用 composition 按字节游标逐个读取，不展开成列表
    std::vector<std::string> list;     // 内置字表、联想字、英文提示候选。
    bool sd_cands = false;             // 当前中文候选来自 SD 词库。
    PinyinComposition composition;     // SD 词库候选块及对应拼音。
    std::shared_ptr<char> dict_data;   // 持有 composition 引用的候选块。
    std::vector<size_t> pages;         // 每页起始游标，返回上一页时保持边界。
    size_t page_next = 0;              // 下一页起始游标。
    std::vector<std::string> shown;    // 当前页已显示的候选。
    uint32_t cands_changed_at = 0;     // 候选变化时的提交序号，未落墨前不接受点选。

    // SD 词库后台查询（与搜书键盘共用上游的查询路径）
    std::shared_ptr<PinyinLookupSession> lookup;  // 键盘删除时撤销。
    unsigned lookup_mount = 0;                    // 会话绑定的 SD 挂载代次。
    unsigned lookup_received = 0;                 // 已取走的查询代次。
    lv_timer_t* lookup_poll = nullptr;            // 仅在有请求时轮询结果。
    ScreenKeyboardLookup lookup_for = ScreenKeyboardLookup::kNone;  // 最近请求的用途。
    std::string lookup_key;                       // 最近请求的查询键。
    bool lookup_pending = false;                  // 等待当前拼音 / 前缀的结果。
    ScreenKeyboardKbAction pending_commit = ScreenKeyboardKbAction::kEmpty;  // 结果到达前按下的空格 / 确认。
    ScreenKeyboardDict dict = ScreenKeyboardDict::kUnknown;  // SD 词库状态。
    unsigned dict_mount = 0;                      // 判定不可用时的挂载代次。
    bool dict_missing = false;                    // SD 上没有词库（或损坏）：候选栏位置给出「下载」。
    lv_obj_t* notice = nullptr;                   // 盖在候选栏上的词库提示，同样大小。
    lv_obj_t* notice_label = nullptr;
    lv_obj_t* notice_btn_label = nullptr;
    lv_timer_t* download_poll = nullptr;          // 下载进行中时刷新进度。

    lv_obj_t* cand_bar = nullptr;              // 顶部拼音与候选词栏。
    lv_obj_t* py_label = nullptr;              // 拼音字母显示。
    lv_obj_t* cand_btns[kCandSlots] = {};      // 候选字按钮。
    lv_obj_t* prev_btn = nullptr;              // 上一页候选。
    lv_obj_t* next_btn = nullptr;              // 下一页候选。
    lv_coord_t bar_w = 0;                      // 候选栏宽度（布局后得到）。
    const lv_font_t* font = nullptr;           // 按键及中文候选字体。
    const lv_font_t* small_font = nullptr;     // 拼音、英文提示等小字。

    lv_timer_t* timer = nullptr;                                             // 按下反馈计时器。
    ScreenKeyboardKeyFeedback key_feedback[kKbKeysCap];                      // 各键落墨状态。
    ScreenKeyboardKbAction pending_action = ScreenKeyboardKbAction::kEmpty;  // 待反馈完成的操作。
    ScreenKeyboardCallback callback = nullptr;                               // 输入事件回调。
    void* context = nullptr;                                                 // 调用方上下文。
    void Stop();
    void Tick();
    void Feedback(lv_event_t* e);
    static const lv_image_dsc_t* PressedImage();
    void Fill(ScreenKeyboardKbKeyDesc out[kKbKeysCap]);
    void Pressed(lv_event_t* e);
    void Clicked(lv_event_t* e);
    void Apply(ScreenKeyboardKbAction action);
    static void AddIcon(lv_obj_t* btn, ScreenKeyboardKbAction action);
    bool StartLookup(ScreenKeyboardLookup kind, const std::string& key);
    void PollLookup();
    void CloseLookup();
    bool Pending();
    std::string EnglishPrefix() const;
    void UpdatePinyinCandidates();
    void BuiltinPinyinCandidates();
    void UpdateAssocCandidates(const std::string& last_utf8_word);
    void UpdateEnglishCandidates();
    void BuiltinEnglishCandidates(const std::string& prefix);
    std::string_view NextCandidate(size_t& cursor) const;
    void ResetPages();
    bool CandidatesInked() const;
    void RefreshCandBar();
    void PickCandidate(int slot, bool touch);
    void CommitPinyin();
    void ClearPinyin();
    void RefreshNotice();
    void NoticeClicked();
    void Layout();
    void Rebuild();
};

void ScreenKeyboardKeyboard::Stop() {
    if (timer != nullptr) {
        lv_timer_delete(timer);
        timer = nullptr;
    }
    pending_action = ScreenKeyboardKbAction::kEmpty;
}

void ScreenKeyboardKeyboard::Tick() {
    if (root == nullptr || !lv_obj_is_visible(root)) {
        Stop();
        return;
    }
    const auto stats = EpdGetStats();
    bool pending = false;
    for (int i = 0; i < kKbKeysCap; ++i) {
        lv_obj_t* key = keys[i];
        if (key == nullptr || !lv_obj_has_state(key, LV_STATE_USER_1)) {
            continue;
        }
        const auto& feedback = key_feedback[i];
        // 每个键独立等待自身灰底落墨，不受后续按键计时或刷新忙状态影响。
        if (lv_obj_has_state(key, LV_STATE_PRESSED) || lv_tick_elaps(feedback.tick) < 30 ||
            static_cast<int32_t>(stats.completed - feedback.sequence) <= 0) {
            pending = true;
        } else {
            lv_obj_remove_state(key, LV_STATE_USER_1);
        }
    }
    if (!pending) {
        const ScreenKeyboardKbAction action = pending_action;
        Stop();
        Apply(action);
    }
}

void ScreenKeyboardKeyboard::Feedback(lv_event_t* e) {
    auto* key = static_cast<lv_obj_t*>(lv_event_get_target(e));
    for (int i = 0; i < kKbKeysCap; ++i) {
        if (keys[i] == key) {
            key_feedback[i] = {lv_tick_get(), EpdGetStats().submitted};
            break;
        }
    }
    lv_obj_add_state(key, LV_STATE_USER_1);
    lv_obj_invalidate(key);
    if (timer == nullptr) {
        timer = lv_timer_create(
            [](lv_timer_t* t) { static_cast<ScreenKeyboardKeyboard*>(lv_timer_get_user_data(t))->Tick(); }, 30, this);
    }
}

const lv_image_dsc_t* ScreenKeyboardKeyboard::PressedImage() {
    // 仅使用黑白像素合成 25% 灰度，保持 DU 刷新，不引入原生灰阶。
    static const uint8_t pixels[] = {
        0x00, 0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    };
    static const lv_image_dsc_t image = [] {
        lv_image_dsc_t dsc = {};
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_L8;
        dsc.header.w = 4;
        dsc.header.h = 4;
        dsc.header.stride = 4;
        dsc.data_size = sizeof(pixels);
        dsc.data = pixels;
        return dsc;
    }();
    return &image;
}

// ── SD 词库查询 ─────────────────────────────────────────────

bool ScreenKeyboardKeyboard::StartLookup(ScreenKeyboardLookup kind, const std::string& key) {
    const unsigned mount = SdAccessMountGeneration();
    if (dict == ScreenKeyboardDict::kUnavailable) {
        if (dict_mount == mount) {
            return false;
        }
        dict = ScreenKeyboardDict::kUnknown;  // 换卡或重新挂载后再试
    }
    if ((key.empty() && kind != ScreenKeyboardLookup::kProbe) || key.size() > PinyinDictionary::kMaxKeyBytes) {
        return false;
    }
    if (lookup_pending && lookup_for == kind && lookup_key == key) {
        return true;  // 同一键已在查询
    }
    if (lookup && lookup_mount != mount) {
        CloseLookup();
    }
    if (!lookup) {
        lookup = ScreenPinyinLookupOpen();
        if (!lookup) {
            return false;
        }
        lookup_mount = mount;
        lookup_received = 0;
    }
    if (!lookup_poll) {
        lookup_poll = lv_timer_create(
            [](lv_timer_t* t) { static_cast<ScreenKeyboardKeyboard*>(lv_timer_get_user_data(t))->PollLookup(); }, 50,
            this);
        if (!lookup_poll) {
            return false;
        }
    }
    try {
        lookup_key = key;
    } catch (const std::bad_alloc&) {
        return false;
    }
    lookup_for = kind;
    if (!ScreenPinyinLookupRequest(lookup, key.c_str())) {
        lookup_pending = false;
        return false;
    }
    lookup_pending = true;
    lv_timer_resume(lookup_poll);
    return true;
}

void ScreenKeyboardKeyboard::CloseLookup() {
    if (lookup) {
        ScreenPinyinLookupClose(*lookup);
        lookup.reset();
    }
    if (lookup_poll) {
        lv_timer_delete(lookup_poll);
        lookup_poll = nullptr;
    }
    lookup_pending = false;
    pending_commit = ScreenKeyboardKbAction::kEmpty;
}

// 结果仍对应当前拼音 / 英文前缀时才算等待中；状态已变（切换、清空、选词）则放弃这次查询。
bool ScreenKeyboardKeyboard::Pending() {
    if (!lookup_pending) {
        return false;
    }
    const bool still = allow_zh && mode == ScreenKeyboardKbMode::kEn &&
                       (lookup_for == ScreenKeyboardLookup::kProbe ||
                        (lookup_for == ScreenKeyboardLookup::kPinyin && zh_mode && py_buf == lookup_key) ||
                        (lookup_for == ScreenKeyboardLookup::kEnglish && !zh_mode && !url_hint_mode &&
                         EnglishPrefix() == lookup_key));
    if (!still) {
        lookup_pending = false;
        pending_commit = ScreenKeyboardKbAction::kEmpty;
    }
    return still;
}

void ScreenKeyboardKeyboard::PollLookup() {
    std::shared_ptr<char> data;
    size_t bytes = 0;
    auto status = PinyinDictionary::Result::IoError;
    if (!lookup || !ScreenPinyinLookupTake(*lookup, lookup_received, data, bytes, status)) {
        return;
    }
    lv_timer_pause(lookup_poll);
    if (!Pending()) {
        return;
    }
    lookup_pending = false;
    if (lookup_for == ScreenKeyboardLookup::kProbe) {
        if (status == PinyinDictionary::Result::Missing || status == PinyinDictionary::Result::Invalid) {
            dict = ScreenKeyboardDict::kUnavailable;
            dict_mount = lookup_mount;
            dict_missing = true;
        } else if (status == PinyinDictionary::Result::Ready) {
            dict = ScreenKeyboardDict::kReady;
            dict_missing = false;
        }
        RefreshNotice();
        return;
    }
    PinyinComposition parsed;
    bool ok = status == PinyinDictionary::Result::Ready;
    if (ok) {
        for (char c : lookup_key) {
            parsed.TypeLetter(c);
        }
        ok = parsed.SetCandidates({data ? data.get() : "", bytes});
    }
    if (ok) {
        if (dict != ScreenKeyboardDict::kReady) {
            ESP_LOGI(kKbTag, "operation=lookup_dictionary result=sd_dictionary");
        }
        dict = ScreenKeyboardDict::kReady;
    } else if (status == PinyinDictionary::Result::Missing || status == PinyinDictionary::Result::Invalid ||
               status == PinyinDictionary::Result::Ready) {
        // 缺失或损坏：本次挂载内直接用内置字表，不再每个字母读卡
        dict = ScreenKeyboardDict::kUnavailable;
        dict_mount = lookup_mount;
        dict_missing = true;
        ESP_LOGI(kKbTag, "operation=lookup_dictionary result=%s; built-in table used",
                 status == PinyinDictionary::Result::Missing ? "missing" : "invalid");
    }
    // IoError / Cancelled：这一次用内置字表，下一个字母再试 SD
    if (lookup_for == ScreenKeyboardLookup::kPinyin) {
        list.clear();
        is_assoc = false;
        if (ok) {
            composition = parsed;
            dict_data = std::move(data);
            sd_cands = true;
        } else {
            BuiltinPinyinCandidates();
        }
        ResetPages();
        RefreshCandBar();
        const auto commit = pending_commit;
        pending_commit = ScreenKeyboardKbAction::kEmpty;
        if (commit == ScreenKeyboardKbAction::kSpace || commit == ScreenKeyboardKbAction::kConfirm) {
            CommitPinyin();
        }
        if (commit == ScreenKeyboardKbAction::kConfirm) {
            callback(ScreenKeyboardEvent::kConfirm, "", context);
        }
    } else if (lookup_for == ScreenKeyboardLookup::kEnglish) {
        list.clear();
        sd_cands = false;
        is_assoc = false;
        if (ok) {
            size_t cursor = 0;
            while (list.size() < kEnglishSdWords) {
                const auto word = parsed.NextCandidate(cursor, false);
                if (word.empty()) {
                    break;
                }
                if (word != lookup_key) {
                    list.emplace_back(word);
                }
            }
            // 再补上内置的书籍 / OPDS 常用词
            for (const char* w : kEnWords) {
                if (std::strncmp(w, lookup_key.c_str(), lookup_key.size()) == 0 && lookup_key != w &&
                    std::find(list.begin(), list.end(), w) == list.end()) {
                    list.emplace_back(w);
                }
            }
        } else {
            BuiltinEnglishCandidates(lookup_key);
        }
        ResetPages();
        RefreshCandBar();
    }
}

// ── 候选 ─────────────────────────────────────────────────────

void ScreenKeyboardKeyboard::UpdatePinyinCandidates() {
    list.clear();
    sd_cands = false;
    dict_data.reset();
    composition.Clear();
    is_assoc = false;
    pending_commit = ScreenKeyboardKbAction::kEmpty;
    ResetPages();
    if (py_buf.empty()) {
        lookup_pending = false;
        return;
    }
    if (StartLookup(ScreenKeyboardLookup::kPinyin, py_buf)) {
        return;  // 结果到达后刷新候选栏
    }
    BuiltinPinyinCandidates();
}

void ScreenKeyboardKeyboard::BuiltinPinyinCandidates() {
    list.clear();
    if (py_buf.empty()) {
        return;
    }
    constexpr size_t kPhraseCount = sizeof(kPinyinPhrases) / sizeof(kPinyinPhrases[0]);
    constexpr size_t kDictCount = sizeof(kPinyinDict) / sizeof(kPinyinDict[0]);

    // 1. 多字词全拼精确匹配（如 "santi" -> "三体"、"luxun" -> "鲁迅"）放在最前面
    for (size_t i = 0; i < kPhraseCount; ++i) {
        if (py_buf == kPinyinPhrases[i].py) {
            list.emplace_back(kPinyinPhrases[i].word);
        }
    }
    // 2. 多字词前缀匹配（输入 ≥ 4 个字母时，如 "honglou" -> "红楼梦"）
    if (py_buf.size() >= 4) {
        for (size_t i = 0; i < kPhraseCount && list.size() < 3; ++i) {
            if (std::strncmp(kPinyinPhrases[i].py, py_buf.c_str(), py_buf.size()) == 0 &&
                py_buf != kPinyinPhrases[i].py) {
                if (std::find(list.begin(), list.end(), kPinyinPhrases[i].word) == list.end()) {
                    list.emplace_back(kPinyinPhrases[i].word);
                }
            }
        }
    }
    // 3. 单字精确匹配完整音节
    for (size_t i = 0; i < kDictCount; ++i) {
        if (py_buf == kPinyinDict[i].py) {
            SplitUtf8Chars(kPinyinDict[i].chars, list);
            break;
        }
    }
    // 4. 若当前是连拼且无完整单字音节（如 "sant"），取最长合法首音节的单字兜底，并支持前缀匹配
    for (size_t i = 0; i < kDictCount && list.size() < 42; ++i) {
        if (std::strncmp(kPinyinDict[i].py, py_buf.c_str(), py_buf.size()) == 0 && py_buf != kPinyinDict[i].py) {
            std::vector<std::string> sub;
            SplitUtf8Chars(kPinyinDict[i].chars, sub);
            const size_t take = std::min<size_t>(sub.size(), 4);
            for (size_t j = 0; j < take; ++j) {
                if (std::find(list.begin(), list.end(), sub[j]) == list.end()) {
                    list.push_back(sub[j]);
                }
            }
        }
    }
}

void ScreenKeyboardKeyboard::UpdateAssocCandidates(const std::string& last_utf8_word) {
    list.clear();
    sd_cands = false;
    dict_data.reset();
    composition.Clear();
    ResetPages();
    is_assoc = false;
    if (last_utf8_word.empty()) {
        return;
    }
    // 取刚上屏的最后一个 UTF-8 汉字查找下一字联想
    std::vector<std::string> chars;
    SplitUtf8Chars(last_utf8_word.c_str(), chars);
    if (chars.empty()) {
        return;
    }
    const std::string& tail_ch = chars.back();
    constexpr size_t kAssocCount = sizeof(kPinyinAssoc) / sizeof(kPinyinAssoc[0]);
    for (size_t i = 0; i < kAssocCount; ++i) {
        if (tail_ch == kPinyinAssoc[i].ch) {
            SplitUtf8Chars(kPinyinAssoc[i].nexts, list);
            is_assoc = !list.empty();
            break;
        }
    }
}

// 输入框末尾连续字母（小写），用于英文补全
std::string ScreenKeyboardKeyboard::EnglishPrefix() const {
    size_t pos = ctx_text.size();
    while (pos > 0) {
        const char c = ctx_text[pos - 1];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            --pos;
        } else {
            break;
        }
    }
    std::string prefix = ctx_text.substr(pos);
    for (char& c : prefix) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return prefix;
}

void ScreenKeyboardKeyboard::UpdateEnglishCandidates() {
    if (!url_hint_mode) {
        const std::string prefix = EnglishPrefix();
        if (!prefix.empty() && Pending() && lookup_for == ScreenKeyboardLookup::kEnglish && lookup_key == prefix) {
            return;  // 同一前缀已在查询，保留当前候选
        }
    }
    list.clear();
    sd_cands = false;
    dict_data.reset();
    composition.Clear();
    is_assoc = false;
    ResetPages();
    if (url_hint_mode) {
        if (ctx_text.empty()) {
            list = {"https://", "http://", "books.", "opds.", "/opds", ".com", ".org", ".cn"};
            return;
        }
        if (ctx_text == "https://" || ctx_text == "http://") {
            list = {"books.", "opds.", "library.", "www.", "gutenberg.org", "/opds", ".com", ".org"};
            return;
        }
        // 提取末尾连续的字母/数字/点/横线片段
        size_t pos = ctx_text.size();
        while (pos > 0) {
            const char c = ctx_text[pos - 1];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                c == '_') {
                --pos;
            } else {
                break;
            }
        }
        std::string tail = ctx_text.substr(pos);
        for (char& c : tail) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        if (!tail.empty() && tail.find('.') == std::string::npos) {
            for (const char* w : kEnWords) {
                if (std::strncmp(w, tail.c_str(), tail.size()) == 0 && tail != w) {
                    list.emplace_back(w);
                }
            }
            static const char* const kSfx[] = {".com", ".org", ".cn", ".local", "/opds", ":"};
            for (const char* s : kSfx) {
                if (std::find(list.begin(), list.end(), s) == list.end()) {
                    list.emplace_back(s);
                }
            }
        } else {
            static const char* const kUrlSfx[] = {"/opds", ".com", ".org", ".cn", ".net", "/feed", ":"};
            for (const char* s : kUrlSfx) {
                const size_t slen = std::strlen(s);
                if (ctx_text.size() < slen || ctx_text.compare(ctx_text.size() - slen, slen, s) != 0) {
                    list.emplace_back(s);
                }
            }
        }
        return;
    }

    // 普通英文单词前缀连打补全：优先 SD 词库，没有词库时用内置词表
    const std::string prefix = EnglishPrefix();
    if (prefix.empty()) {
        lookup_pending = false;
        list = {"the", "book", "art", "history", "science", "world", "story", "novel"};
        return;
    }
    if (StartLookup(ScreenKeyboardLookup::kEnglish, prefix)) {
        return;
    }
    BuiltinEnglishCandidates(prefix);
}

void ScreenKeyboardKeyboard::BuiltinEnglishCandidates(const std::string& prefix) {
    list.clear();
    for (const char* w : kEnWords) {
        if (std::strncmp(w, prefix.c_str(), prefix.size()) == 0 && prefix != w) {
            list.emplace_back(w);
        }
    }
}

std::string_view ScreenKeyboardKeyboard::NextCandidate(size_t& cursor) const {
    if (sd_cands) {
        return composition.NextCandidate(cursor, true);
    }
    if (cursor < list.size()) {
        return list[cursor++];
    }
    return {};
}

void ScreenKeyboardKeyboard::ResetPages() {
    pages.clear();  // 保留容量，push_back 不再分配
    pages.push_back(0);
    page_next = 0;
}

bool ScreenKeyboardKeyboard::CandidatesInked() const {
    return !lookup_pending && static_cast<int32_t>(EpdGetStats().completed - cands_changed_at) > 0;
}

// ── 中文词库：SD 上没有就在候选栏的位置给出「下载」（和官方 2.0.89 的拼音键盘同一个下载接口）
// 下载由后台任务做完，键盘关掉也不停；下一次打开键盘时接着显示进度或结果。
static std::shared_ptr<DictionaryDownloadRequest> s_dict_download;

static const char* KbText(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}

static bool DictionaryFileValid(FILE* file) {
    size_t bytes = 0;
    char empty = 0;
    return PinyinDictionary::Lookup(file, "", &empty, bytes) == PinyinDictionary::Result::Ready;
}

// 下载结束：成功就让键盘重新查词库，失败把原因告诉用户。返回 true 表示刚刚结束。
static bool TakeDictionaryDownloadResult(bool& saved) {
    if (!s_dict_download || !s_dict_download->completed.load(std::memory_order_acquire)) {
        return false;
    }
    saved = s_dict_download->saved;
    if (saved) {
        ScreenShowToast(KbText("中文词库已装好", "Chinese dictionary installed"));
    } else if (s_dict_download->error[0] && !s_dict_download->gate.IsCancelled()) {
        ScreenShowToast(s_dict_download->error);
    }
    ESP_LOGI(kKbTag, "operation=dictionary_download result=%s", saved ? "saved" : "failed");
    s_dict_download.reset();
    return true;
}

void ScreenKeyboardKeyboard::RefreshNotice() {
    if (!notice) {
        return;
    }
    bool saved = false;
    if (TakeDictionaryDownloadResult(saved) && saved) {
        dict_missing = false;
        dict = ScreenKeyboardDict::kUnknown;
    }
    const bool downloading = s_dict_download != nullptr;
    const bool show = cand_bar && allow_zh && zh_mode && mode == ScreenKeyboardKbMode::kEn && py_buf.empty() &&
                      list.empty() && !sd_cands && (dict_missing || downloading);
    if (!show) {
        lv_obj_add_flag(notice, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(notice, LV_OBJ_FLAG_HIDDEN);
        char text[64];
        if (downloading) {
            std::snprintf(text, sizeof(text), KbText("正在下载中文词库 %d%%", "Downloading Chinese dictionary %d%%"),
                          s_dict_download->percent.load());
        } else {
            std::snprintf(text, sizeof(text), "%s", KbText("中文词库没装，只能打常用字", "No Chinese dictionary: common characters only"));
        }
        if (std::strcmp(lv_label_get_text(notice_label), text) != 0) lv_label_set_text(notice_label, text);
        const char* button = downloading ? KbText("取消", "Cancel") : KbText("下载", "Download");
        if (std::strcmp(lv_label_get_text(notice_btn_label), button) != 0) lv_label_set_text(notice_btn_label, button);
    }
    // 进度每秒刷一次（墨水屏，刷太勤没必要），下载停了就停
    if (downloading && !download_poll) {
        download_poll = lv_timer_create(
            [](lv_timer_t* t) { static_cast<ScreenKeyboardKeyboard*>(lv_timer_get_user_data(t))->RefreshNotice(); }, 1000,
            this);
    } else if (!downloading && download_poll) {
        lv_timer_delete(download_poll);
        download_poll = nullptr;
    }
}

void ScreenKeyboardKeyboard::NoticeClicked() {
    if (s_dict_download) {
        CancelDictionaryDownload(s_dict_download);
        RefreshNotice();
        return;
    }
    const char* error = nullptr;
    s_dict_download = StartDictionaryDownload("pinyin-dictionary.bin", SD_PATH_PINYIN_DICT, DictionaryFileValid, error);
    if (!s_dict_download && error) {
        ScreenShowToast(error);
    }
    RefreshNotice();
}

void ScreenKeyboardKeyboard::RefreshCandBar() {
    if (!cand_bar) {
        return;
    }
    if (!allow_zh || mode != ScreenKeyboardKbMode::kEn) {
        lv_obj_add_flag(cand_bar, LV_OBJ_FLAG_HIDDEN);
        RefreshNotice();
        return;
    }
    lv_obj_clear_flag(cand_bar, LV_OBJ_FLAG_HIDDEN);
    RefreshNotice();
    const bool waiting = Pending();
    if (py_label) {
        if (!zh_mode) {
            lv_label_set_text(py_label, "提示");
        } else if (!py_buf.empty()) {
            if (py_buf.size() > 9) {
                lv_label_set_text_fmt(py_label, "..%s", py_buf.c_str() + py_buf.size() - 7);
            } else {
                lv_label_set_text(py_label, py_buf.c_str());
            }
        } else if (is_assoc && !list.empty()) {
            lv_label_set_text(py_label, "联想");
        } else {
            lv_label_set_text(py_label, "拼音");
        }
    }
    if (waiting) {
        return;  // 词库结果到达前保留当前候选，避免墨水屏闪一次空栏
    }
    if (pages.empty()) {
        ResetPages();
    }

    // 每页按最长词决定能放几个等宽候选（长词组少放几个），保持原候选栏等分样式
    const int max_slots = zh_mode ? kCandSlots : kCandSlotsEn;
    const lv_font_t* item_font = zh_mode ? font : small_font;
    lv_coord_t budget = 0;
    if (bar_w > 0) {
        budget = bar_w - UiSx(10) * 2 - 2 - (zh_mode ? kCandLabelZhW : kCandLabelEnW) - kCandPageW * 2 -
                 kCandGap * 3;
    }
    bool changed = false;
    shown.clear();
    size_t cursor = pages.back();
    lv_coord_t widest = 0;
    for (int n = 0; n < max_slots; ++n) {
        const size_t start = cursor;
        const auto word = NextCandidate(cursor);
        if (word.empty()) {
            break;
        }
        char text[257];
        const size_t length = std::min(word.size(), sizeof(text) - 1);
        std::memcpy(text, word.data(), length);
        text[length] = '\0';
        const lv_coord_t width = std::max(widest, static_cast<lv_coord_t>(
            (item_font ? ScreenMeasureTextWidth(item_font, text) : 0) + UiSx(8)));
        if (n > 0 && budget > 0 && width * (n + 1) + kCandGap * n > budget) {
            cursor = start;
            break;
        }
        widest = width;
        shown.emplace_back(text);
    }
    page_next = cursor;
    for (int i = 0; i < kCandSlots; ++i) {
        if (!cand_btns[i]) {
            continue;
        }
        auto* lbl = lv_obj_get_child(cand_btns[i], 0);
        const bool visible = i < static_cast<int>(shown.size());
        const char* text = visible ? shown[static_cast<size_t>(i)].c_str() : "";
        if (lbl && std::strcmp(lv_label_get_text(lbl), text) != 0) {
            lv_label_set_text(lbl, text);
            changed = true;
        }
        if (visible == lv_obj_has_flag(cand_btns[i], LV_OBJ_FLAG_HIDDEN)) {
            changed = true;
        }
        if (visible) {
            lv_obj_clear_flag(cand_btns[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(cand_btns[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    size_t test = cursor;
    const bool show_prev = pages.size() > 1;
    const bool show_next = !NextCandidate(test).empty();
    if (prev_btn) {
        changed |= show_prev == lv_obj_has_flag(prev_btn, LV_OBJ_FLAG_HIDDEN);
        if (show_prev) {
            lv_obj_clear_flag(prev_btn, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(prev_btn, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (next_btn) {
        changed |= show_next == lv_obj_has_flag(next_btn, LV_OBJ_FLAG_HIDDEN);
        if (show_next) {
            lv_obj_clear_flag(next_btn, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(next_btn, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (changed) {
        cands_changed_at = EpdGetStats().submitted;
    }
}

void ScreenKeyboardKeyboard::PickCandidate(int slot, bool touch) {
    if (slot < 0 || slot >= static_cast<int>(shown.size())) {
        return;
    }
    if (touch && !CandidatesInked()) {
        return;  // 新候选尚未落墨，不让旧画面上的位置选中新词
    }
    const std::string chosen = shown[static_cast<size_t>(slot)];
    if (!zh_mode) {
        // 英文提示补全：若 chosen 是以当前末尾字母前缀开头的完整单词，则只补全剩余后缀；若是 http:// 或 .com /opds 则直接追加
        std::string to_insert = chosen;
        if (!chosen.empty() && chosen[0] != '.' && chosen[0] != '/' && chosen[0] != ':' &&
            chosen.rfind("http", 0) != 0) {
            const std::string lower_prefix = EnglishPrefix();
            if (!lower_prefix.empty() && chosen.size() >= lower_prefix.size() &&
                std::strncmp(chosen.c_str(), lower_prefix.c_str(), lower_prefix.size()) == 0) {
                to_insert = chosen.substr(lower_prefix.size());
            }
        }
        ctx_text += to_insert;
        UpdateEnglishCandidates();
        RefreshCandBar();
        if (!to_insert.empty()) {
            callback(ScreenKeyboardEvent::kInsert, to_insert.c_str(), context);
        }
        return;
    }
    py_buf.clear();
    ctx_text += chosen;
    UpdateAssocCandidates(chosen);
    RefreshCandBar();
    callback(ScreenKeyboardEvent::kInsert, chosen.c_str(), context);
}

// 空格 / 确认：上屏当前页首个候选；没有候选时把拼音字母原样上屏
void ScreenKeyboardKeyboard::CommitPinyin() {
    if (py_buf.empty()) {
        return;
    }
    if (!shown.empty()) {
        PickCandidate(0, false);
        return;
    }
    const std::string raw = py_buf;
    ClearPinyin();
    ctx_text += raw;
    callback(ScreenKeyboardEvent::kInsert, raw.c_str(), context);
}

void ScreenKeyboardKeyboard::ClearPinyin() {
    py_buf.clear();
    list.clear();
    sd_cands = false;
    dict_data.reset();
    composition.Clear();
    ResetPages();
    is_assoc = false;
    RefreshCandBar();
}

// ── 按键 ─────────────────────────────────────────────────────

void ScreenKeyboardKeyboard::Fill(ScreenKeyboardKbKeyDesc out[kKbKeysCap]) {
    for (int i = 0; i < kKbKeysCap; ++i) {
        out[i] = {"", ScreenKeyboardKbAction::kEmpty};
    }
    auto put = [&](int index, const char* label, ScreenKeyboardKbAction action) { out[index] = {label, action}; };
    auto chars = [&](int row, const char* text) {
        static char labels[kKbKeysCap][2];
        for (int c = 0; text[c] != '\0' && c < kKbCols; ++c) {
            const int index = row * kKbCols + c;
            labels[index][0] = text[c];
            labels[index][1] = '\0';
            put(index, labels[index], ScreenKeyboardKbAction::kChar);
        }
    };
    if (mode == ScreenKeyboardKbMode::kEn) {
        const bool show_upper = !zh_mode && upper;
        chars(0, show_upper ? "QWERTYUIOP" : "qwertyuiop");
        chars(1, show_upper ? "ASDFGHJKL" : "asdfghjkl");
        chars(2, show_upper ? " ZXCVBNM" : " zxcvbnm");
        if (language_label && !allow_zh) {
            put(20, language_label, ScreenKeyboardKbAction::kLanguage);
        } else {
            put(20, "", ScreenKeyboardKbAction::kShift);
        }
        put(28, "", ScreenKeyboardKbAction::kBackspace);
        put(30, "?123", ScreenKeyboardKbAction::kModeSym);
        if (allow_zh) {
            put(31, "", ScreenKeyboardKbAction::kToggleLang);
            put(32, zh_mode ? "空格" : "Space", ScreenKeyboardKbAction::kSpace);
            put(33, "", ScreenKeyboardKbAction::kConfirm);
        } else {
            put(31, "Space", ScreenKeyboardKbAction::kSpace);
            put(32, "", ScreenKeyboardKbAction::kConfirm);
        }
    } else {
        const bool more = mode == ScreenKeyboardKbMode::kMore;
        chars(0, more ? "[]{}<>^*+=" : "1234567890");
        chars(1, more ? "_\\|~\x60%" : "-/:;()$&@");
        chars(2, ".,?!'\"#");
        put(27, "", ScreenKeyboardKbAction::kBackspace);
        put(30, "abc", ScreenKeyboardKbAction::kModeEn);
        put(31, more ? "123" : "#+=", more ? ScreenKeyboardKbAction::kModeSym : ScreenKeyboardKbAction::kModeMore);
        put(32, "Space", ScreenKeyboardKbAction::kSpace);
        put(33, "", ScreenKeyboardKbAction::kConfirm);
    }
}

void ScreenKeyboardKeyboard::Pressed(lv_event_t* e) {
    const auto action = static_cast<ScreenKeyboardKbAction>(
        reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
    lv_obj_t* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_obj_t* lbl = (btn != nullptr) ? lv_obj_get_child(btn, 0) : nullptr;
    const char* label = (lbl != nullptr) ? lv_label_get_text(lbl) : nullptr;

    switch (action) {
        case ScreenKeyboardKbAction::kBackspace:
            if (allow_zh && zh_mode && !py_buf.empty()) {
                py_buf.pop_back();
                UpdatePinyinCandidates();
                RefreshCandBar();
            } else {
                if (is_assoc) {
                    ClearPinyin();
                }
                while (!ctx_text.empty()) {
                    const unsigned char c = static_cast<unsigned char>(ctx_text.back());
                    ctx_text.pop_back();
                    if ((c & 0xC0) != 0x80) {
                        break;
                    }
                }
                if (allow_zh && !zh_mode) {
                    UpdateEnglishCandidates();
                    RefreshCandBar();
                }
                callback(ScreenKeyboardEvent::kBackspace, "", context);
            }
            break;
        case ScreenKeyboardKbAction::kSpace:
            if (allow_zh && zh_mode && !py_buf.empty()) {
                if (Pending()) {
                    pending_commit = ScreenKeyboardKbAction::kSpace;  // 词库结果到达后上屏首选
                } else {
                    CommitPinyin();
                }
            } else {
                ctx_text += " ";
                if (allow_zh && !zh_mode) {
                    UpdateEnglishCandidates();
                    RefreshCandBar();
                }
                callback(ScreenKeyboardEvent::kInsert, " ", context);
            }
            break;
        case ScreenKeyboardKbAction::kReturn:
            callback(ScreenKeyboardEvent::kInsert, "\n", context);
            break;
        case ScreenKeyboardKbAction::kChar:
            if (label != nullptr) {
                if (allow_zh && zh_mode && mode == ScreenKeyboardKbMode::kEn && label[0] >= 'a' && label[0] <= 'z') {
                    if (py_buf.size() < PinyinComposition::kMaxLetters) {
                        py_buf.push_back(label[0]);
                        UpdatePinyinCandidates();
                        RefreshCandBar();
                    } else {
                        ScreenShowToast(LangString_PINYIN_TOO_LONG);
                    }
                } else {
                    ctx_text += label;
                    if (allow_zh && !zh_mode) {
                        UpdateEnglishCandidates();
                        RefreshCandBar();
                    }
                    callback(ScreenKeyboardEvent::kInsert, label, context);
                }
            }
            break;
        default:
            break;
    }
}

void ScreenKeyboardKeyboard::Clicked(lv_event_t* e) {
    const auto action = static_cast<ScreenKeyboardKbAction>(
        reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
    if (timer != nullptr) {
        pending_action = action;
        return;
    }
    Apply(action);
}

void ScreenKeyboardKeyboard::Apply(ScreenKeyboardKbAction action) {
    switch (action) {
        case ScreenKeyboardKbAction::kLanguage:
            if (switch_language) {
                switch_language(context);
            }
            break;
        case ScreenKeyboardKbAction::kShift:
            if (allow_zh && zh_mode) {
                // 在中文模式下按 Shift：若当前有拼音串，直接把原始英文串上屏；否则切换到英文大写
                if (!py_buf.empty()) {
                    const std::string raw = py_buf;
                    ClearPinyin();
                    ctx_text += raw;
                    callback(ScreenKeyboardEvent::kInsert, raw.c_str(), context);
                    return;
                }
                zh_mode = false;
                upper = true;
                UpdateEnglishCandidates();
            } else {
                upper = !upper;
            }
            Rebuild();
            break;
        case ScreenKeyboardKbAction::kToggleLang:
            if (!py_buf.empty()) {
                const std::string raw = py_buf;
                ClearPinyin();
                ctx_text += raw;
                callback(ScreenKeyboardEvent::kInsert, raw.c_str(), context);
            }
            zh_mode = !zh_mode;
            upper = false;
            if (!zh_mode) {
                UpdateEnglishCandidates();
            } else {
                ClearPinyin();
            }
            Rebuild();
            break;
        case ScreenKeyboardKbAction::kModeEn:
            mode = ScreenKeyboardKbMode::kEn;
            Rebuild();
            break;
        case ScreenKeyboardKbAction::kModeSym:
            ClearPinyin();
            mode = ScreenKeyboardKbMode::kSym;
            Rebuild();
            break;
        case ScreenKeyboardKbAction::kModeMore:
            ClearPinyin();
            mode = ScreenKeyboardKbMode::kMore;
            Rebuild();
            break;
        case ScreenKeyboardKbAction::kConfirm:
            if (allow_zh && zh_mode && !py_buf.empty()) {
                if (Pending()) {
                    pending_commit = ScreenKeyboardKbAction::kConfirm;  // 词库结果到达后上屏首选再确认
                    return;
                }
                CommitPinyin();
            }
            callback(ScreenKeyboardEvent::kConfirm, "", context);
            break;
        default:
            break;
    }
}

void ScreenKeyboardKeyboard::AddIcon(lv_obj_t* btn, ScreenKeyboardKbAction action) {
    static const lv_point_precise_t check[] = {{0, UiSx(11)}, {UiSx(8), UiSx(19)}, {UiSx(25), 0}};
    static const lv_point_precise_t ret[] = {{UiSx(8), UiSx(1)}, {UiSx(22), UiSx(1)}, {UiSx(22), UiSx(13)},
                                             {UiSx(3), UiSx(13)}, {UiSx(10), UiSx(20)}};
    static const lv_point_precise_t ret_head[] = {{UiSx(3), UiSx(13)}, {UiSx(10), UiSx(6)}};
    static const lv_point_precise_t shift[] = {{0, UiSx(12)},        {UiSx(12), 0},        {UiSx(24), UiSx(12)},
                                               {UiSx(17), UiSx(12)}, {UiSx(17), UiSx(24)}, {UiSx(7), UiSx(24)},
                                               {UiSx(7), UiSx(12)},  {0, UiSx(12)}};
    static const lv_point_precise_t erase[] = {{0, UiSx(10)},        {UiSx(9), 0},        {UiSx(29), 0},
                                               {UiSx(29), UiSx(20)}, {UiSx(9), UiSx(20)}, {0, UiSx(10)}};
    static const lv_point_precise_t cross_a[] = {{UiSx(14), UiSx(5)}, {UiSx(23), UiSx(15)}};
    static const lv_point_precise_t cross_b[] = {{UiSx(23), UiSx(5)}, {UiSx(14), UiSx(15)}};
    auto line = [&](lv_obj_t* parent, const lv_point_precise_t* points, int count) {
        lv_obj_t* obj = lv_line_create(parent);
        lv_line_set_points(obj, points, count);
        lv_obj_set_style_line_color(obj, UiColorForeground(), 0);
        lv_obj_set_style_line_width(obj, UiSx(2), 0);
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        return obj;
    };
    lv_obj_t* icon = nullptr;
    if (action == ScreenKeyboardKbAction::kConfirm) {
        icon = line(btn, check, 3);
    } else if (action == ScreenKeyboardKbAction::kReturn) {
        icon = line(btn, ret, 5);
        lv_obj_t* head = line(icon, ret_head, 2);
        lv_obj_set_pos(head, 0, 0);
    } else if (action == ScreenKeyboardKbAction::kShift) {
        icon = line(btn, shift, 8);
    } else if (action == ScreenKeyboardKbAction::kBackspace) {
        icon = line(btn, erase, 6);
        lv_obj_t* a = line(icon, cross_a, 2);
        lv_obj_t* b = line(icon, cross_b, 2);
        lv_obj_set_pos(a, 0, 0);
        lv_obj_set_pos(b, 0, 0);
    }
    if (icon != nullptr) {
        lv_obj_center(icon);
    }
}

void ScreenKeyboardKeyboard::Layout() {
    if (root == nullptr) {
        return;
    }
    const int w = lv_obj_get_content_width(root);
    const int h = lv_obj_get_content_height(root);
    const bool has_bar = allow_zh && mode == ScreenKeyboardKbMode::kEn;
    const int top_off = has_bar ? (kCandBarH + kKbGap) : 0;
    // 4 行按键始终保持恒定高度（不因候选栏显隐而挤压按键），仅在有候选栏时整体把弹窗往上顶
    const int avail_h = h - top_off;
    const int key_h = (avail_h - kKbGap * (kKbRows - 1)) / kKbRows;
    if (w <= 0 || key_h <= 0) {
        return;
    }
    if (cand_bar) {
        lv_obj_set_size(cand_bar, w, kCandBarH);
        lv_obj_set_pos(cand_bar, 0, 0);
    }
    if (notice) {
        lv_obj_set_size(notice, w, kCandBarH);
        lv_obj_set_pos(notice, 0, 0);
    }
    for (int r = 0; r < kKbRows; ++r) {
        int count = 0;
        int weights[kKbCols] = {};
        int total = 0;
        for (int c = 0; c < kKbCols; ++c) {
            if (keys[r * kKbCols + c] == nullptr) {
                break;
            }
            int weight = 100;
            if (r == 2 && mode == ScreenKeyboardKbMode::kEn && (c == 0 || c == 8)) {
                weight = 148;
            } else if (r == 2 && c == 7 && mode != ScreenKeyboardKbMode::kEn) {
                weight = 148;
            } else if (r == 3) {
                const int space = (mode == ScreenKeyboardKbMode::kEn && !allow_zh) ? 1 : 2;
                weight = c < space ? 165 : c == space ? 420 : 190;
            }
            weights[count++] = weight;
            total += weight;
        }
        if (count == 0) {
            continue;
        }
        const bool inset = r == 1 || (r == 2 && mode != ScreenKeyboardKbMode::kEn);
        const int row_w = inset ? w * 905 / 1000 : w;
        const int usable = row_w - kKbGap * (count - 1);
        if (usable <= 0) {
            continue;
        }
        int sum = 0;
        for (int c = 0; c < count; ++c) {
            const int left = usable * sum / total;
            sum += weights[c];
            lv_obj_t* key = keys[r * kKbCols + c];
            lv_obj_set_size(key, usable * sum / total - left, key_h);
            lv_obj_set_pos(key, (w - row_w) / 2 + left + c * kKbGap, top_off + r * (key_h + kKbGap));
        }
    }
    if (cand_bar && bar_w != w) {
        bar_w = w;
        RefreshCandBar();  // 宽度确定后按词长重新分页
    }
    callback(ScreenKeyboardEvent::kLayout, "", context);
}

void ScreenKeyboardKeyboard::Rebuild() {
    if (root == nullptr) {
        return;
    }
    Stop();
    lv_obj_clean(root);
    cand_bar = nullptr;
    notice = nullptr;
    notice_label = nullptr;
    notice_btn_label = nullptr;
    py_label = nullptr;
    prev_btn = nullptr;
    next_btn = nullptr;
    for (int i = 0; i < kCandSlots; ++i) {
        cand_btns[i] = nullptr;
    }
    for (int i = 0; i < kKbKeysCap; ++i) {
        keys[i] = nullptr;
    }

    font = UiFont(UiFontRole::Large);
    small_font = UiFont(UiFontRole::Caption);
    if (small_font == nullptr) {
        small_font = font;
    }

    // 拼音 / 英文连续提示候选词栏
    if (allow_zh && mode == ScreenKeyboardKbMode::kEn) {
        if (!zh_mode && list.empty() && !Pending()) {
            UpdateEnglishCandidates();
        }
        cand_bar = lv_obj_create(root);
        Strip(cand_bar);
        lv_obj_set_style_bg_color(cand_bar, UiColorBackground(), 0);
        lv_obj_set_style_bg_opa(cand_bar, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(cand_bar, UiColorForeground(), 0);
        lv_obj_set_style_border_width(cand_bar, 1, 0);
        lv_obj_set_style_radius(cand_bar, UiSx(7), 0);
        lv_obj_set_style_pad_hor(cand_bar, UiSx(10), 0);
        lv_obj_set_flex_flow(cand_bar, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(cand_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(cand_bar, kCandGap, 0);

        py_label = lv_label_create(cand_bar);
        lv_obj_set_style_text_font(py_label, small_font, 0);
        lv_obj_set_style_text_color(py_label, UiColorForeground(), 0);
        lv_obj_set_width(py_label, zh_mode ? kCandLabelZhW : kCandLabelEnW);
        lv_label_set_long_mode(py_label, LV_LABEL_LONG_CLIP);

        for (int i = 0; i < kCandSlots; ++i) {
            auto* cbtn = lv_obj_create(cand_bar);
            Strip(cbtn);
            cand_btns[i] = cbtn;
            lv_obj_set_height(cbtn, kCandBarH - UiSy(8));
            lv_obj_set_flex_grow(cbtn, 1);
            lv_obj_set_style_radius(cbtn, UiSx(5), 0);
            lv_obj_add_flag(cbtn, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(cbtn, LV_OBJ_FLAG_HIDDEN);
            HapticAttachClick(cbtn);
            lv_obj_set_user_data(cbtn, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
            lv_obj_add_event_cb(
                cbtn,
                [](lv_event_t* e) {
                    auto* kb = static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e));
                    const int slot =
                        static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
                    kb->PickCandidate(slot, true);
                },
                LV_EVENT_CLICKED, this);
            auto* clbl = lv_label_create(cbtn);
            lv_label_set_text(clbl, "");
            lv_obj_set_style_text_font(clbl, zh_mode ? font : small_font, 0);
            lv_obj_set_style_text_color(clbl, UiColorForeground(), 0);
            lv_obj_center(clbl);
            lv_obj_clear_flag(clbl, LV_OBJ_FLAG_CLICKABLE);
        }

        auto make_page_btn = [&](const char* txt, int delta) {
            auto* pbtn = lv_obj_create(cand_bar);
            Strip(pbtn);
            lv_obj_set_size(pbtn, kCandPageW, kCandBarH - UiSy(10));
            lv_obj_set_style_border_color(pbtn, UiColorForeground(), 0);
            lv_obj_set_style_border_width(pbtn, 1, 0);
            lv_obj_set_style_radius(pbtn, UiSx(5), 0);
            lv_obj_add_flag(pbtn, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(pbtn, LV_OBJ_FLAG_HIDDEN);
            HapticAttachClick(pbtn);
            lv_obj_set_user_data(pbtn, reinterpret_cast<void*>(static_cast<intptr_t>(delta)));
            lv_obj_add_event_cb(
                pbtn,
                [](lv_event_t* e) {
                    auto* kb = static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e));
                    const int d =
                        static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
                    if (!kb->CandidatesInked()) {
                        return;
                    }
                    if (d < 0) {
                        if (kb->pages.size() > 1) {
                            kb->pages.pop_back();
                        }
                    } else {
                        size_t test = kb->page_next;
                        if (kb->NextCandidate(test).empty()) {
                            return;
                        }
                        try {
                            kb->pages.push_back(kb->page_next);
                        } catch (const std::bad_alloc&) {
                            ESP_LOGW(kKbTag, "operation=candidate_page stage=allocate result=no_memory");
                            return;
                        }
                    }
                    kb->RefreshCandBar();
                },
                LV_EVENT_CLICKED, this);
            auto* plbl = lv_label_create(pbtn);
            lv_label_set_text(plbl, txt);
            lv_obj_set_style_text_font(plbl, small_font, 0);
            lv_obj_set_style_text_color(plbl, UiColorForeground(), 0);
            lv_obj_center(plbl);
            lv_obj_clear_flag(plbl, LV_OBJ_FLAG_CLICKABLE);
            return pbtn;
        };
        prev_btn = make_page_btn("<", -1);
        next_btn = make_page_btn(">", 1);

        // 词库提示：和候选栏一样大、一样的框，盖在它上面；只在中文、还没打字、没有词库（或正在下载）时出现
        notice = lv_obj_create(root);
        Strip(notice);
        lv_obj_set_style_bg_color(notice, UiColorBackground(), 0);
        lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(notice, UiColorForeground(), 0);
        lv_obj_set_style_border_width(notice, 1, 0);
        lv_obj_set_style_radius(notice, UiSx(7), 0);
        lv_obj_set_style_pad_left(notice, UiSx(10), 0);
        lv_obj_set_style_pad_right(notice, UiSx(6), 0);
        lv_obj_set_flex_flow(notice, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(notice, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(notice, kCandGap, 0);
        lv_obj_add_flag(notice, LV_OBJ_FLAG_CLICKABLE);   // 盖住下面的候选，点空白处不落到它们身上
        notice_label = lv_label_create(notice);
        lv_label_set_text(notice_label, "");
        lv_obj_set_style_text_font(notice_label, small_font, 0);
        lv_obj_set_style_text_color(notice_label, UiColorForeground(), 0);
        lv_label_set_long_mode(notice_label, LV_LABEL_LONG_DOT);
        lv_obj_set_width(notice_label, 0);
        lv_obj_set_flex_grow(notice_label, 1);
        lv_obj_clear_flag(notice_label, LV_OBJ_FLAG_CLICKABLE);
        auto* nbtn = lv_obj_create(notice);
        Strip(nbtn);
        lv_obj_set_size(nbtn, UiSx(80), kCandBarH - UiSy(10));
        lv_obj_set_style_border_color(nbtn, UiColorForeground(), 0);
        lv_obj_set_style_border_width(nbtn, 1, 0);
        lv_obj_set_style_radius(nbtn, UiSx(5), 0);
        lv_obj_add_flag(nbtn, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(nbtn);
        lv_obj_add_event_cb(
            nbtn, [](lv_event_t* e) { static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e))->NoticeClicked(); },
            LV_EVENT_CLICKED, this);
        notice_btn_label = lv_label_create(nbtn);
        lv_label_set_text(notice_btn_label, "");
        lv_obj_set_style_text_font(notice_btn_label, small_font, 0);
        lv_obj_set_style_text_color(notice_btn_label, UiColorForeground(), 0);
        lv_obj_center(notice_btn_label);
        lv_obj_clear_flag(notice_btn_label, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(notice, LV_OBJ_FLAG_HIDDEN);
        RefreshCandBar();
    }

    const int nkeys = kKbKeysCap;
    ScreenKeyboardKbKeyDesc layout[kKbKeysCap];
    Fill(layout);

    // 4 行按键区域固定为首选高度；当候选栏显示时，root 高度向上扩展 (kCandBarH + kKbGap)，
    // 使 4 行按键的宽高与间距在中/英切换时完全不变。
    const bool has_bar = allow_zh && mode == ScreenKeyboardKbMode::kEn;
    lv_obj_set_height(root, ScreenKeyboardPreferredHeight() + (has_bar ? (kCandBarH + kKbGap) : 0));

    for (int i = 0; i < nkeys; ++i) {
        const ScreenKeyboardKbKeyDesc& d = layout[i];
        if (d.action == ScreenKeyboardKbAction::kEmpty) {
            continue;
        }
        lv_obj_t* btn = lv_obj_create(root);
        Strip(btn);
        keys[i] = btn;
        lv_obj_set_style_bg_color(btn, UiColorBackground(), 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(btn, UiColorForeground(), 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_radius(btn, UiSx(7), 0);
        lv_obj_set_style_bg_image_src(btn, PressedImage(), LV_STATE_USER_1);
        lv_obj_set_style_bg_image_tiled(btn, true, LV_STATE_USER_1);
        lv_obj_set_style_bg_image_opa(btn, LV_OPA_COVER, LV_STATE_USER_1);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(
            btn, [](lv_event_t* e) { static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e))->Feedback(e); },
            LV_EVENT_PRESSED, this);
        HapticAttachClick(btn);
        lv_obj_set_user_data(btn, reinterpret_cast<void*>(static_cast<uintptr_t>(d.action)));
        // 输入键按下即上屏；切 英/符/大小写/中英 仍 CLICKED，防止重建时销毁按中的键
        if (d.action == ScreenKeyboardKbAction::kChar || d.action == ScreenKeyboardKbAction::kSpace ||
            d.action == ScreenKeyboardKbAction::kBackspace || d.action == ScreenKeyboardKbAction::kReturn) {
            lv_obj_add_event_cb(
                btn, [](lv_event_t* e) { static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e))->Pressed(e); },
                LV_EVENT_PRESSED, this);
        } else if (d.action == ScreenKeyboardKbAction::kLanguage || d.action == ScreenKeyboardKbAction::kShift ||
                   d.action == ScreenKeyboardKbAction::kModeEn || d.action == ScreenKeyboardKbAction::kModeSym ||
                   d.action == ScreenKeyboardKbAction::kModeMore || d.action == ScreenKeyboardKbAction::kToggleLang ||
                   d.action == ScreenKeyboardKbAction::kConfirm) {
            lv_obj_add_event_cb(
                btn, [](lv_event_t* e) { static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e))->Clicked(e); },
                LV_EVENT_CLICKED, this);
        }
        if (d.action == ScreenKeyboardKbAction::kBackspace) {
            // 与电话拨号页一致：短按删一字，长按清空
            lv_obj_add_event_cb(
                btn,
                [](lv_event_t* e) {
                    auto* kb = static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e));
                    kb->ClearPinyin();
                    kb->ctx_text.clear();
                    if (kb->allow_zh && !kb->zh_mode) {
                        kb->UpdateEnglishCandidates();
                        kb->RefreshCandBar();
                    }
                    kb->callback(ScreenKeyboardEvent::kClear, "", kb->context);
                },
                LV_EVENT_LONG_PRESSED, this);
        }

        if (d.action == ScreenKeyboardKbAction::kToggleLang) {
            // 斜切反色双字按钮：左半「中」、右半「英」，当前激活的一侧前景底反色字且字号更大
            // 先用圆角矩形画前景底（确保外侧两个圆角完整），再用背景色梯形覆盖未激活的一侧，最后叠上圆角边框
            lv_obj_set_style_border_width(btn, 0, 0);
            lv_obj_add_event_cb(
                btn,
                [](lv_event_t* e) {
                    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) {
                        return;
                    }
                    auto* kb = static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e));
                    lv_obj_t* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
                    lv_layer_t* layer = lv_event_get_layer(e);
                    if (!kb || !obj || !layer) {
                        return;
                    }
                    lv_area_t a;
                    lv_obj_get_coords(obj, &a);
                    const lv_coord_t bw = a.x2 - a.x1;
                    const lv_coord_t mid_x = a.x1 + bw / 2;
                    const lv_coord_t slant = UiSx(8);
                    const lv_coord_t top_x = mid_x + slant;
                    const lv_coord_t bot_x = mid_x - slant;
                    const lv_coord_t rad = UiSx(7);

                    // 1. 先在激活侧画带圆角的前景色底座，保证左右外侧圆角与相邻按键完全一致
                    lv_draw_rect_dsc_t blk;
                    lv_draw_rect_dsc_init(&blk);
                    blk.bg_color = UiColorForeground();
                    blk.bg_opa = LV_OPA_COVER;
                    blk.radius = rad;
                    lv_draw_rect(layer, &blk, &a);

                    // 2. 在非激活侧覆盖背景色梯形（外侧延伸 1px 清除底色，随后第 4 步统一画圆角外框）
                    lv_point_precise_t p[4];
                    if (kb->zh_mode) {
                        // 中文激活（左深右浅）：把右半梯形涂成背景色
                        p[0] = {static_cast<lv_value_precise_t>(top_x), static_cast<lv_value_precise_t>(a.y1)};
                        p[1] = {static_cast<lv_value_precise_t>(a.x2 + 1), static_cast<lv_value_precise_t>(a.y1)};
                        p[2] = {static_cast<lv_value_precise_t>(a.x2 + 1), static_cast<lv_value_precise_t>(a.y2 + 1)};
                        p[3] = {static_cast<lv_value_precise_t>(bot_x), static_cast<lv_value_precise_t>(a.y2 + 1)};
                    } else {
                        // 英文激活（左浅右深）：把左半梯形涂成背景色
                        p[0] = {static_cast<lv_value_precise_t>(a.x1 - 1), static_cast<lv_value_precise_t>(a.y1)};
                        p[1] = {static_cast<lv_value_precise_t>(top_x), static_cast<lv_value_precise_t>(a.y1)};
                        p[2] = {static_cast<lv_value_precise_t>(bot_x), static_cast<lv_value_precise_t>(a.y2 + 1)};
                        p[3] = {static_cast<lv_value_precise_t>(a.x1 - 1), static_cast<lv_value_precise_t>(a.y2 + 1)};
                    }
                    lv_draw_triangle_dsc_t tri;
                    lv_draw_triangle_dsc_init(&tri);
                    tri.color = UiColorBackground();
                    tri.opa = LV_OPA_COVER;
                    tri.p[0] = p[0];
                    tri.p[1] = p[1];
                    tri.p[2] = p[2];
                    lv_draw_triangle(layer, &tri);
                    tri.p[0] = p[0];
                    tri.p[1] = p[2];
                    tri.p[2] = p[3];
                    lv_draw_triangle(layer, &tri);

                    // 3. 斜切分割线
                    lv_draw_line_dsc_t ld;
                    lv_draw_line_dsc_init(&ld);
                    ld.color = UiColorForeground();
                    ld.opa = LV_OPA_COVER;
                    ld.width = 1;
                    ld.p1 = {static_cast<lv_value_precise_t>(top_x), static_cast<lv_value_precise_t>(a.y1 + 1)};
                    ld.p2 = {static_cast<lv_value_precise_t>(bot_x), static_cast<lv_value_precise_t>(a.y2 - 1)};
                    lv_draw_line(layer, &ld);

                    // 4. 在最上层绘制完整的圆角矩形边框，使左右两侧四个角都是干净对称的圆角
                    lv_draw_rect_dsc_t brd;
                    lv_draw_rect_dsc_init(&brd);
                    brd.bg_opa = LV_OPA_TRANSP;
                    brd.border_color = UiColorForeground();
                    brd.border_width = 1;
                    brd.border_opa = LV_OPA_COVER;
                    brd.radius = rad;
                    lv_draw_rect(layer, &brd, &a);
                },
                LV_EVENT_DRAW_MAIN, this);

            lv_obj_t* lbl_zh = lv_label_create(btn);
            lv_label_set_text(lbl_zh, "中");
            lv_obj_set_style_text_font(lbl_zh, zh_mode ? font : small_font, 0);
            lv_obj_set_style_text_color(lbl_zh, zh_mode ? UiColorBackground() : UiColorForeground(), 0);
            lv_obj_align(lbl_zh, LV_ALIGN_CENTER, -UiSx(23), 0);
            lv_obj_clear_flag(lbl_zh, LV_OBJ_FLAG_CLICKABLE);

            lv_obj_t* lbl_en = lv_label_create(btn);
            lv_label_set_text(lbl_en, "英");
            lv_obj_set_style_text_font(lbl_en, zh_mode ? small_font : font, 0);
            lv_obj_set_style_text_color(lbl_en, zh_mode ? UiColorForeground() : UiColorBackground(), 0);
            lv_obj_align(lbl_en, LV_ALIGN_CENTER, UiSx(23), 0);
            lv_obj_clear_flag(lbl_en, LV_OBJ_FLAG_CLICKABLE);
        } else {
            lv_obj_t* lbl = lv_label_create(btn);
            lv_label_set_text(lbl, d.label != nullptr ? d.label : "");
            if (font != nullptr) {
                lv_obj_set_style_text_font(lbl, font, 0);
            }
            lv_obj_center(lbl);
            lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_text_color(lbl, UiColorForeground(), 0);
            AddIcon(btn, d.action);
            if (d.action == ScreenKeyboardKbAction::kShift && !zh_mode && upper) {
                lv_obj_set_style_border_width(btn, UiSx(2), 0);
            }
        }
    }
    Layout();
}

lv_coord_t ScreenKeyboardPreferredHeight() {
    // Valet 键盘尺寸：四行按键区固定 UiSx(260)（Plus 上 368 px）。上游 2.0.85 改成屏高 13/40（395 px）；
    // 书架搜索、书库地址、代理页的弹窗都按 UiSx(260) 排版，这里保持一致。
    return UiSx(260);
}

lv_coord_t ScreenKeyboardCardPreferredHeight() {
    return ScreenKeyboardPreferredHeight() + UiSy(8) + UiSy(12);
}

lv_obj_t* ScreenKeyboardCardCreate(lv_obj_t* parent) {
    if (!parent) {
        return nullptr;
    }
    auto* card = lv_obj_create(parent);
    if (!card) {
        ESP_LOGE("Keyboard", "operation=create_card stage=allocate result=no_memory");
        return nullptr;
    }
    auto* session = new (std::nothrow) ScreenKeyboardSession;
    if (!session) {
        ESP_LOGE("Keyboard", "operation=create_card stage=session result=no_memory");
        lv_obj_delete(card);
        return nullptr;
    }
    session->root = card;
    session->next = s_keyboard_sessions;
    s_keyboard_sessions = session;
    session->modal.Bind(card, [](void* context) {
        KeyboardHide(static_cast<ScreenKeyboardSession*>(context));
    }, session, UiModalPolicy::Dismissible, [](void* context) {
        auto* session = static_cast<ScreenKeyboardSession*>(context);
        KeyboardSetActive(session, false);
        lv_obj_add_flag(session->root, LV_OBJ_FLAG_HIDDEN);
    });
    lv_obj_add_event_cb(card, KeyboardCardEvent, LV_EVENT_ALL, session);
    for (auto* indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            lv_indev_add_event_cb(indev, KeyboardPointerEvent, LV_EVENT_PRESSED, session);
        }
    }
    Strip(card);
    lv_obj_add_flag(card, LV_OBJ_FLAG_FLOATING);
    lv_obj_add_flag(card, kTouchUiOwnsHorizontalDrag);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, ScreenKeyboardCardPreferredHeight());
    lv_obj_align(card, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_column(card, 0, 0);
    lv_obj_set_style_pad_row(card, 0, 0);
    lv_obj_set_style_pad_hor(card, UiSx(12), 0);
    lv_obj_set_style_pad_top(card, UiSy(8), 0);
    lv_obj_set_style_pad_bottom(card, UiSy(12), 0);
    lv_obj_set_style_bg_color(card, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(card, [](lv_event_t* event) {
        if (lv_event_get_target(event) == lv_event_get_current_target(event)) {
            // 同屏关闭卡片时也作废积压输入，避免旧坐标命中底层页面。
            auto* root = lv_event_get_current_target_obj(event);
            lv_display_send_event(lv_obj_get_display(root), LV_EVENT_INDEV_RESET, nullptr);
        }
    }, LV_EVENT_DELETE, nullptr);
    return card;
}

static lv_obj_t* CreateKeyboardRoot(lv_obj_t* parent, ScreenKeyboardCallback callback, void* context, bool embedded) {
    auto* kb = new (std::nothrow) ScreenKeyboardKeyboard;
    if (kb == nullptr) {
        return nullptr;
    }
    try {
        kb->pages.reserve(8);
        kb->pages.push_back(0);
    } catch (const std::bad_alloc&) {
        delete kb;
        return nullptr;
    }
    kb->root = lv_obj_create(parent);
    lv_obj_add_flag(kb->root, kTouchUiOwnsHorizontalDrag);
    kb->callback = callback;
    kb->context = context;
    Strip(kb->root);
    lv_obj_set_user_data(kb->root, kb);
    lv_obj_set_width(kb->root, lv_pct(100));
    lv_obj_set_height(kb->root, ScreenKeyboardPreferredHeight());
    lv_obj_set_style_bg_color(kb->root, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(kb->root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(kb->root, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(kb->root, 1, 0);
    lv_obj_set_style_border_color(kb->root, UiColorForeground(), 0);
    lv_obj_set_style_pad_top(kb->root, embedded ? 0 : UiSy(8), 0);
    lv_obj_add_event_cb(
        kb->root,
        [](lv_event_t* e) {
            auto* kb = static_cast<ScreenKeyboardKeyboard*>(lv_event_get_user_data(e));
            if (lv_event_get_target_obj(e) != kb->root) {
                return;
            }
            if (lv_event_get_code(e) == LV_EVENT_DELETE) {
                kb->Stop();
                kb->CloseLookup();
                if (kb->download_poll) lv_timer_delete(kb->download_poll);
                delete kb;
            } else if (lv_event_get_code(e) == LV_EVENT_SIZE_CHANGED) {
                kb->Layout();
            }
        },
        LV_EVENT_ALL, kb);
    return kb->root;
}

static ScreenKeyboardKeyboard* KeyboardOf(lv_obj_t* root) {
    return root == nullptr ? nullptr : static_cast<ScreenKeyboardKeyboard*>(lv_obj_get_user_data(root));
}

// Valet 旧式调用：直接在 parent 里建键盘 root 并返回它。
lv_obj_t* ScreenKeyboardCreate(lv_obj_t* parent, ScreenKeyboardCallback callback, void* context, bool embedded) {
    return CreateKeyboardRoot(parent, callback, context, embedded);
}

// 上游 2.0.93 调用：带 input，非嵌入模式自动建底部卡片并绑定输入状态。
lv_obj_t* ScreenKeyboardCreate(lv_obj_t* parent, lv_obj_t* input, ScreenKeyboardCallback callback,
                               void* context, bool embedded) {
    if (!callback || (!embedded && (!input || !lv_obj_check_type(input, &lv_textarea_class)))) {
        ESP_LOGE("Keyboard", "operation=create_panel stage=bind result=invalid_input");
        return nullptr;
    }
    auto* card = embedded ? parent : ScreenKeyboardCardCreate(parent);
    if (!card) {
        return nullptr;
    }
    lv_obj_t* root = CreateKeyboardRoot(card, callback, context, embedded);
    if (!root) {
        if (!embedded) lv_obj_delete(card);
        return nullptr;
    }
    auto* kb = static_cast<ScreenKeyboardKeyboard*>(lv_obj_get_user_data(root));
    if (!embedded) {
        lv_obj_set_user_data(card, kb);
        ScreenKeyboardBindInput(card, input);
    }
    return embedded ? root : card;
}

void ScreenKeyboardReset(lv_obj_t* root) {
    auto* kb = KeyboardOf(root);
    if (kb == nullptr) {
        return;
    }
    kb->mode = ScreenKeyboardKbMode::kEn;
    kb->upper = false;
    kb->py_buf.clear();
    kb->list.clear();
    kb->sd_cands = false;
    kb->dict_data.reset();
    kb->composition.Clear();
    kb->lookup_pending = false;
    kb->pending_commit = ScreenKeyboardKbAction::kEmpty;
    kb->ResetPages();
    kb->Rebuild();
}

void ScreenKeyboardEnableChinese(lv_obj_t* root, bool default_zh) {
    auto* kb = KeyboardOf(root);
    if (kb == nullptr) {
        return;
    }
    kb->allow_zh = true;
    kb->zh_mode = default_zh;
    kb->mode = ScreenKeyboardKbMode::kEn;
    kb->upper = false;
    kb->py_buf.clear();
    kb->list.clear();
    kb->sd_cands = false;
    kb->dict_data.reset();
    kb->composition.Clear();
    kb->lookup_pending = false;
    kb->pending_commit = ScreenKeyboardKbAction::kEmpty;
    kb->ResetPages();
    if (!default_zh) {
        kb->UpdateEnglishCandidates();
    }
    kb->Rebuild();
    // 先看一眼 SD 上有没有词库：没有的话还没打字就能看到「下载」
    kb->StartLookup(ScreenKeyboardLookup::kProbe, "");
}

void ScreenKeyboardSetUrlHintMode(lv_obj_t* root, bool url_mode) {
    auto* kb = KeyboardOf(root);
    if (kb == nullptr) {
        return;
    }
    kb->url_hint_mode = url_mode;
    if (kb->allow_zh && !kb->zh_mode) {
        kb->UpdateEnglishCandidates();
        kb->RefreshCandBar();
    }
}

void ScreenKeyboardSetContextText(lv_obj_t* root, const char* current_text) {
    auto* kb = KeyboardOf(root);
    if (kb == nullptr) {
        return;
    }
    kb->ctx_text = current_text ? current_text : "";
    if (kb->allow_zh && !kb->zh_mode) {
        kb->UpdateEnglishCandidates();
        kb->RefreshCandBar();
    }
}

bool ScreenKeyboardHasCandidateBar(lv_obj_t* root) {
    auto* kb = KeyboardOf(root);
    return kb != nullptr && kb->allow_zh && kb->mode == ScreenKeyboardKbMode::kEn;
}

void ScreenKeyboardShowSymbols(lv_obj_t* root) {
    auto* kb = KeyboardOf(root);
    if (kb == nullptr) {
        return;
    }
    kb->mode = ScreenKeyboardKbMode::kSym;
    kb->upper = false;
    kb->py_buf.clear();
    kb->list.clear();
    kb->sd_cands = false;
    kb->dict_data.reset();
    kb->composition.Clear();
    kb->lookup_pending = false;
    kb->pending_commit = ScreenKeyboardKbAction::kEmpty;
    kb->ResetPages();
    kb->Rebuild();
}

void ScreenKeyboardPause(lv_obj_t* root) {
    auto* kb = KeyboardOf(root);
    if (kb == nullptr) {
        return;
    }
    kb->Stop();
    kb->pending_commit = ScreenKeyboardKbAction::kEmpty;
    for (auto* key : kb->keys) {
        if (key != nullptr) {
            lv_obj_remove_state(key, LV_STATE_USER_1);
        }
    }
}

void ScreenKeyboardSetLanguageKey(lv_obj_t* keyboard, const char* label, bool uppercase,
                                  void (*switch_language)(void*)) {
    auto* kb = KeyboardOf(keyboard);
    if (kb == nullptr) {
        return;
    }
    kb->language_label = label;
    kb->switch_language = switch_language;
    kb->mode = ScreenKeyboardKbMode::kEn;
    kb->upper = uppercase;
    kb->Rebuild();
}

// ── 接在 lv_textarea 上的整套键盘
namespace {
struct TextareaKeyboard {
    lv_obj_t* sheet = nullptr;     // 贴底的白底块
    lv_obj_t* textarea = nullptr;  // 调用方的输入框
    void (*confirm)() = nullptr;
};
constexpr lv_coord_t kSheetPadBottom = 12;
lv_coord_t SheetHeight(bool bar) {
    // 和书架搜书的键盘一样：四行按键固定高度，有候选栏时整块往上加一条
    return ScreenKeyboardPreferredHeight() + 20 + (bar ? kCandBarH + kKbGap : 0);
}
}  // namespace

lv_coord_t ScreenKeyboardForTextareaHeight() {
    return SheetHeight(true);
}

lv_obj_t* ScreenKeyboardForTextarea(lv_obj_t* parent, lv_obj_t* textarea, void (*confirm)(), bool chinese) {
    if (!parent || !textarea) {
        return nullptr;
    }
    auto* ctx = new (std::nothrow) TextareaKeyboard;
    if (!ctx) {
        return nullptr;
    }
    ctx->textarea = textarea;
    ctx->confirm = confirm;
    auto* sheet = lv_obj_create(parent);
    ctx->sheet = sheet;
    lv_obj_remove_style_all(sheet);
    lv_obj_set_size(sheet, lv_pct(100), SheetHeight(chinese));
    lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(sheet, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(sheet, 24, 0);
    lv_obj_set_style_pad_bottom(sheet, kSheetPadBottom, 0);
    lv_obj_set_flex_flow(sheet, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);   // 键盘之间的空隙不落到下面的页面
    lv_obj_set_user_data(sheet, ctx);
    lv_obj_add_event_cb(sheet, [](lv_event_t* e) {
        if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e)) {
            delete static_cast<TextareaKeyboard*>(lv_event_get_user_data(e));
        }
    }, LV_EVENT_DELETE, ctx);

    auto* keyboard = ScreenKeyboardCreate(sheet, [](ScreenKeyboardEvent event, const char* text, void* user) {
        auto* ctx = static_cast<TextareaKeyboard*>(user);
        lv_obj_t* kb = lv_obj_get_child(ctx->sheet, 0);
        switch (event) {
            case ScreenKeyboardEvent::kInsert:
                lv_textarea_add_text(ctx->textarea, text);
                break;
            case ScreenKeyboardEvent::kBackspace:
                lv_textarea_delete_char(ctx->textarea);
                break;
            case ScreenKeyboardEvent::kClear:
                lv_textarea_set_text(ctx->textarea, "");
                break;
            case ScreenKeyboardEvent::kConfirm:
                if (ctx->confirm) {
                    // 下一轮再调：回调可能删掉键盘所在的页面，而这里还在键盘自己的事件里
                    lv_async_call([](void* fn) { reinterpret_cast<void (*)()>(fn)(); },
                                  reinterpret_cast<void*>(ctx->confirm));
                }
                return;
            case ScreenKeyboardEvent::kLayout:
                if (kb) {
                    lv_obj_set_height(ctx->sheet, SheetHeight(ScreenKeyboardHasCandidateBar(kb)));
                    lv_obj_align(ctx->sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
                }
                return;
        }
        if (kb) ScreenKeyboardSetContextText(kb, lv_textarea_get_text(ctx->textarea));
    }, ctx);
    if (!keyboard) {
        lv_obj_delete(sheet);
        return nullptr;
    }
    lv_obj_set_height(keyboard, 0);
    lv_obj_set_flex_grow(keyboard, 1);
    if (chinese) {
        ScreenKeyboardEnableChinese(keyboard, true);
    } else {
        ScreenKeyboardShowSymbols(keyboard);
    }
    ScreenKeyboardSetContextText(keyboard, lv_textarea_get_text(textarea));
    return sheet;
}

void ScreenKeyboardForTextareaClear(lv_obj_t* sheet) {
    auto* ctx = sheet ? static_cast<TextareaKeyboard*>(lv_obj_get_user_data(sheet)) : nullptr;
    if (!ctx) {
        return;
    }
    if (auto* kb = KeyboardOf(lv_obj_get_child(sheet, 0))) {
        kb->ClearPinyin();
    }
    lv_textarea_set_text(ctx->textarea, "");
    if (lv_obj_t* kb = lv_obj_get_child(sheet, 0)) ScreenKeyboardSetContextText(kb, "");
}
