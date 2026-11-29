#include "settings_shelf_page.h"

#include "application.h"
#include "assets/lang_config.h"
#include "book_screen/book_cloud_library.h"
#include "book_screen/book_screen_priv.h"
#include "book_screen/reader/book_reader_prefs.h"
#include "book_screen/shelf/book_opds.h"
#include "epd_refresh.h"
#include "fontpack_lvgl.h"
#include "haptic_feedback.h"
#include "library_sources.h"
#include "opds_fetch.h"
#include "reader/download_gate.h"
#include "sd_paths.h"
#include "screen_common.h"
#include "screen_keyboard.h"
#include "settings_common.h"
#include "ui_qrcode.h"
#include "ui_scale.h"
#include "valet_setup/server.h"
#include "weread_client.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>

namespace {
constexpr const char* TAG = "SettingsShelf";

const char* Text(const char* zh, const char* en) {
    return std::strcmp(Lang::Current(), "zh-CN") == 0 ? zh : en;
}
const lv_font_t* Strong() {
    const auto* f = fontpack_lv_font_get(30, 4);
    return f ? f : fontpack_lv_font_ui();
}
const lv_font_t* Small() {
    const auto* f = fontpack_lv_font_get(25, 2);
    return f ? f : fontpack_lv_font_ui();
}

enum class AddField : uint8_t { kUrl = 0, kName = 1, kPass = 2 };

struct Ui {
    lv_obj_t* page = nullptr;
    lv_obj_t* heading = nullptr;
    bool add_open = false;
    bool add_qr_mode = false;
    AddField active_field = AddField::kUrl;
    std::string draft_url;
    std::string draft_name;
    std::string draft_pass;
    lv_obj_t* url_box = nullptr;
    lv_obj_t* url_lbl = nullptr;
    lv_obj_t* name_box = nullptr;
    lv_obj_t* name_lbl = nullptr;
    lv_obj_t* pass_box = nullptr;
    lv_obj_t* pass_lbl = nullptr;
    lv_obj_t* kb_sheet = nullptr;
    lv_obj_t* keyboard = nullptr;
    // 手机扫码添加来源
    lv_obj_t* setup_qr = nullptr;
    lv_obj_t* setup_addr = nullptr;
    lv_obj_t* setup_tip = nullptr;
    lv_timer_t* setup_timer = nullptr;
    std::string setup_sig;
    // 微信读书扫码弹窗与在读同步
    lv_obj_t* wr_mask = nullptr;
    lv_obj_t* wr_qr = nullptr;
    lv_obj_t* wr_status = nullptr;
    uint32_t wr_qr_gen = 0;
    bool wr_syncing = false;
    int wr_unsynced_count = -1; // -1: 尚未查询
    uint32_t gen = 0;
};

Ui s_ui;
DownloadGate s_sync_gate;

std::string LibrariesSignature() {
    std::string sig;
    for (const auto& lib : valet::LoadLibrarySources()) sig += lib.id + ":" + lib.url + "\n";
    sig += valet::weread::IsLoggedIn() ? "wr:1" : "wr:0";
    return sig;
}

void Rebuild();

void UpdateHeading() {
    if (s_ui.heading && lv_obj_is_valid(s_ui.heading)) {
        lv_label_set_text(s_ui.heading, SettingsShelfPage_Title());
    }
}

void CloseKeyboard() {
    if (s_ui.kb_sheet && lv_obj_is_valid(s_ui.kb_sheet)) {
        lv_obj_delete(s_ui.kb_sheet);
    }
    s_ui.kb_sheet = nullptr;
    s_ui.keyboard = nullptr;
}

void RefreshFieldLabels() {
    auto update_one = [](lv_obj_t* box, lv_obj_t* lbl, const std::string& val, const char* placeholder, bool active) {
        if (!box || !lbl || !lv_obj_is_valid(box) || !lv_obj_is_valid(lbl)) return;
        lv_obj_set_style_border_width(box, active ? 4 : 2, 0);
        lv_label_set_text(lbl, val.empty() ? placeholder : val.c_str());
    };
    update_one(s_ui.url_box, s_ui.url_lbl, s_ui.draft_url, "https://…/opds",
               s_ui.kb_sheet != nullptr && s_ui.active_field == AddField::kUrl);
    update_one(s_ui.name_box, s_ui.name_lbl, s_ui.draft_name, Text("显示名称", "Name"),
               s_ui.kb_sheet != nullptr && s_ui.active_field == AddField::kName);
    update_one(s_ui.pass_box, s_ui.pass_lbl, s_ui.draft_pass, Text("认证口令", "Token"),
               s_ui.kb_sheet != nullptr && s_ui.active_field == AddField::kPass);
}

std::string& ActiveDraft() {
    if (s_ui.active_field == AddField::kName) return s_ui.draft_name;
    if (s_ui.active_field == AddField::kPass) return s_ui.draft_pass;
    return s_ui.draft_url;
}

void OpenFieldKeyboard(AddField field) {
    if (!s_ui.page || !lv_obj_is_valid(s_ui.page)) return;
    s_ui.active_field = field;
    lv_obj_t* scr = lv_obj_get_screen(s_ui.page);
    if (!scr) return;
    if (!s_ui.kb_sheet || !lv_obj_is_valid(s_ui.kb_sheet)) {
        auto* sheet = lv_obj_create(scr);
        s_ui.kb_sheet = sheet;
        lv_obj_add_event_cb(sheet, [](lv_event_t*) {
            s_ui.kb_sheet = nullptr;
            s_ui.keyboard = nullptr;
            RefreshFieldLabels();
        }, LV_EVENT_DELETE, nullptr);
        lv_obj_remove_style_all(sheet);
        lv_obj_set_size(sheet, lv_pct(100), UiSx(260) + UiSy(54) + UiSx(7) + 20);
        lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_bg_color(sheet, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_hor(sheet, 24, 0);
        lv_obj_set_style_pad_bottom(sheet, 12, 0);
        lv_obj_set_flex_flow(sheet, LV_FLEX_FLOW_COLUMN);
        lv_obj_clear_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
        auto* kb = ScreenKeyboardCreate(sheet, [](ScreenKeyboardEvent event, const char* text, void* ctx) {
            auto* sh = static_cast<lv_obj_t*>(ctx);
            std::string& buf = ActiveDraft();
            const size_t cap = (s_ui.active_field == AddField::kUrl) ? 256 : 64;
            switch (event) {
                case ScreenKeyboardEvent::kInsert:
                    if (buf.size() + std::strlen(text) < cap) buf += text;
                    break;
                case ScreenKeyboardEvent::kBackspace:
                    while (!buf.empty()) {
                        const unsigned char c = static_cast<unsigned char>(buf.back());
                        buf.pop_back();
                        if ((c & 0xC0) != 0x80) break;
                    }
                    break;
                case ScreenKeyboardEvent::kClear:
                    buf.clear();
                    break;
                case ScreenKeyboardEvent::kConfirm:
                    lv_async_call([](void*) { CloseKeyboard(); }, nullptr);
                    return;
                case ScreenKeyboardEvent::kLayout:
                    if (sh && lv_obj_is_valid(sh)) {
                        lv_obj_t* k = lv_obj_get_child(sh, 0);
                        const bool bar = k && ScreenKeyboardHasCandidateBar(k);
                        lv_obj_set_height(sh, UiSx(260) + 20 + (bar ? (UiSy(54) + UiSx(7)) : 0));
                        lv_obj_align(sh, LV_ALIGN_BOTTOM_MID, 0, 0);
                    }
                    return;
            }
            if (s_ui.keyboard && lv_obj_is_valid(s_ui.keyboard)) {
                ScreenKeyboardSetContextText(s_ui.keyboard, buf.c_str());
            }
            RefreshFieldLabels();
        }, sheet);
        s_ui.keyboard = kb;
        if (kb) {
            lv_obj_set_height(kb, 0);
            lv_obj_set_flex_grow(kb, 1);
        }
    }
    if (s_ui.keyboard && lv_obj_is_valid(s_ui.keyboard)) {
        const bool default_zh = (field == AddField::kName);
        ScreenKeyboardEnableChinese(s_ui.keyboard, default_zh);
        ScreenKeyboardSetUrlHintMode(s_ui.keyboard, field == AddField::kUrl);
        ScreenKeyboardSetContextText(s_ui.keyboard, ActiveDraft().c_str());
    }
    RefreshFieldLabels();
}

// ── 微信读书扫码登录弹窗 ───────────────────────────────────────────────────
struct WrQrMsg {
    uint32_t qr_gen = 0;
    bool has_qr = false;
    std::string qr_url;
    bool done = false;
    bool ok = false;
    std::string status;
};

void CloseWeReadQr() {
    ++s_ui.wr_qr_gen;
    if (s_ui.wr_mask && lv_obj_is_valid(s_ui.wr_mask)) {
        lv_obj_delete(s_ui.wr_mask);
    }
    s_ui.wr_mask = s_ui.wr_qr = s_ui.wr_status = nullptr;
}

void ApplyWeReadQrMsg(void* p) {
    auto* msg = static_cast<WrQrMsg*>(p);
    if (msg->qr_gen != s_ui.wr_qr_gen || s_ui.wr_mask == nullptr) {
        delete msg;
        return;
    }
    if (msg->has_qr && s_ui.wr_qr && !msg->qr_url.empty()) {
        lv_qrcode_update(s_ui.wr_qr, msg->qr_url.data(), msg->qr_url.size());
        lv_obj_clear_flag(s_ui.wr_qr, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(s_ui.wr_mask);
        EpdRequestScreenChange();
    }
    if (s_ui.wr_status && !msg->status.empty()) {
        lv_label_set_text(s_ui.wr_status, msg->status.c_str());
    }
    if (msg->done && msg->ok) {
        CloseWeReadQr();
        s_ui.wr_unsynced_count = -1;
        Rebuild();
        ScreenShowToast(Text("微信读书登录成功", "WeRead signed in"));
    }
    delete msg;
}

void WeReadQrTask(void* arg) {
    const uint32_t my_gen = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arg));
    std::string uid, qr_url, err;
    if (!valet::weread::BeginQrLogin(uid, qr_url, err)) {
        auto* m = new WrQrMsg{my_gen, false, {}, true, false, err.empty() ? "获取二维码失败" : err};
        if (!ScreenLvAsync(ApplyWeReadQrMsg, m)) delete m;
        vTaskDelete(nullptr);
        return;
    }
    {
        auto* m = new WrQrMsg{my_gen, true, qr_url, false, false,
                              Text("请用手机微信扫码确认登录", "Scan with WeChat to sign in")};
        if (!ScreenLvAsync(ApplyWeReadQrMsg, m)) delete m;
    }
    for (int step = 0; step < 90 && my_gen == s_ui.wr_qr_gen; ++step) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        if (my_gen != s_ui.wr_qr_gen) break;
        valet::weread::QrState st = valet::weread::QrState::kPending;
        std::string poll_err;
        if (!valet::weread::PollQrLogin(uid, {}, st, poll_err)) {
            auto* m = new WrQrMsg{my_gen, false, {}, true, false, poll_err.empty() ? "扫码登录失败" : poll_err};
            if (!ScreenLvAsync(ApplyWeReadQrMsg, m)) delete m;
            vTaskDelete(nullptr);
            return;
        }
        if (st == valet::weread::QrState::kComplete) {
            auto* m = new WrQrMsg{my_gen, false, {}, true, true, Text("登录成功", "Signed in")};
            if (!ScreenLvAsync(ApplyWeReadQrMsg, m)) delete m;
            vTaskDelete(nullptr);
            return;
        }
        if (st == valet::weread::QrState::kExpired) {
            auto* m = new WrQrMsg{my_gen, false, {}, true, false, Text("二维码已过期，请关闭后重试", "QR code expired")};
            if (!ScreenLvAsync(ApplyWeReadQrMsg, m)) delete m;
            vTaskDelete(nullptr);
            return;
        }
    }
    vTaskDelete(nullptr);
}

void OpenWeReadQr() {
    if (s_ui.wr_mask || !s_ui.page) return;
    lv_obj_t* scr = lv_obj_get_screen(s_ui.page);
    if (!scr) return;
    ++s_ui.wr_qr_gen;
    const uint32_t my_gen = s_ui.wr_qr_gen;
    auto* mask = ScreenPopupMask(scr);
    s_ui.wr_mask = mask;
    lv_obj_add_event_cb(mask, [](lv_event_t*) {
        ++s_ui.wr_qr_gen;
        s_ui.wr_mask = s_ui.wr_qr = s_ui.wr_status = nullptr;
    }, LV_EVENT_DELETE, nullptr);

    auto* sheet = lv_obj_create(mask);
    lv_obj_remove_style_all(sheet);
    lv_obj_set_size(sheet, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(sheet, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(sheet, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
    ScreenPopupTitleBar(sheet, Text("微信读书扫码登录", "WeRead Sign In"), Strong(), Text("关闭", "Close"), Small(),
                        [](lv_event_t*) { lv_async_call([](void*) { CloseWeReadQr(); }, nullptr); });

    auto* body = lv_obj_create(sheet);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(body, 33, 0);
    lv_obj_set_style_pad_ver(body, 28, 0);
    lv_obj_set_style_pad_row(body, 14, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);

    const lv_coord_t qr_side = UiSx(240);
    auto* frame = UiCreateQrFrame(body, qr_side);
    auto* qr = lv_qrcode_create(frame);
    lv_qrcode_set_size(qr, qr_side);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    lv_qrcode_set_quiet_zone(qr, true);
    lv_obj_center(qr);
    lv_obj_add_flag(qr, LV_OBJ_FLAG_HIDDEN);
    s_ui.wr_qr = qr;

    s_ui.wr_status = lv_label_create(body);
    lv_label_set_text(s_ui.wr_status, Text("正在获取登录二维码…", "Requesting QR code…"));
    lv_obj_set_style_text_font(s_ui.wr_status, Strong(), 0);
    lv_obj_set_width(s_ui.wr_status, lv_pct(100));
    lv_obj_set_style_text_align(s_ui.wr_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_ui.wr_status, LV_LABEL_LONG_WRAP);

    auto* sub = lv_label_create(body);
    lv_label_set_text(sub, Text("扫码同步微信读书书架、已购书籍与阅读进度", "Sign in to sync your shelf, purchases and progress."));
    lv_obj_set_style_text_font(sub, Small(), 0);
    lv_obj_set_width(sub, lv_pct(100));
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_WRAP);

    if (xTaskCreatePinnedToCore(WeReadQrTask, "wr_qr", 8192,
                                reinterpret_cast<void*>(static_cast<uintptr_t>(my_gen)),
                                tskIDLE_PRIORITY + 2, nullptr, 0) != pdPASS) {
        lv_label_set_text(s_ui.wr_status, Text("内存不足，请稍后重试", "Out of memory"));
    }
}

// ── 微信读书在读同步 ───────────────────────────────────────────────────────
reader::CloudBookTask MakeWeReadTask(const valet::opds::Entry& entry) {
    reader::CloudBookTask task;
    const auto* best = entry.Best();
    if (!best) return task;
    task.book_id = entry.id;
    task.title = entry.title;
    std::string name;
    for (char c : entry.title) name.push_back(std::strchr("/\\:*?\"<>|", c) ? ' ' : c);
    name.resize(SdUtf8PrefixLength(name.c_str(), 120));
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    if (name.empty()) name = "book";
    task.name = name + "." + best->ext;
    task.format = "EPUB";
    task.download_url = best->url;
    task.file_size = best->length;
    task.cover_image_url = entry.thumbnail.empty() ? entry.cover : entry.thumbnail;
    return task;
}

struct WrSyncMsg {
    uint32_t gen = 0;
    int synced = 0;
};

void WeReadSyncTask(void* arg) {
    const uint32_t my_gen = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arg));
    std::vector<valet::opds::Entry> shelf_books;
    std::string err;
    int synced = 0;
    if (valet::weread::FetchShelf(shelf_books, err)) {
        for (const auto& b : shelf_books) {
            if (s_sync_gate.IsCancelled()) break;
            if (b.files.empty() || b.progress <= 0.0f) continue;
            auto task = MakeWeReadTask(b);
            if (task.LocalPath().empty() || task.IsDownloaded()) continue;
            if (task.download_url.rfind("weread://", 0) == 0) {
                std::string dl_err;
                const std::string wr_id = task.download_url.substr(9);
                if (valet::weread::DownloadBookAsEpub(wr_id, task.title, b.author,
                                                      task.cover_image_url, task.LocalPath(),
                                                      dl_err, nullptr, nullptr, &s_sync_gate)) {
                    ++synced;
                }
            }
            if (synced >= 6) break;
        }
    }
    auto* msg = new WrSyncMsg{my_gen, synced};
    if (!ScreenLvAsync([](void* p) {
        auto* m = static_cast<WrSyncMsg*>(p);
        s_ui.wr_syncing = false;
        if (m->gen == s_ui.gen && s_ui.page) {
            s_ui.wr_unsynced_count = 0;
            Rebuild();
            char buf[96];
            if (m->synced > 0) {
                std::snprintf(buf, sizeof(buf), Text("已同步 %d 本在读书籍到本地书架", "Synced %d in-progress books"), m->synced);
            } else {
                std::snprintf(buf, sizeof(buf), "%s", Text("在读书籍已全部同步", "All in-progress books synced"));
            }
            ScreenShowToast(buf);
        }
        delete m;
    }, msg)) {
        delete msg;
        s_ui.wr_syncing = false;
    }
    vTaskDeleteWithCaps(nullptr);
}

void StartWeReadSync() {
    if (s_ui.wr_syncing) return;
    s_sync_gate.Reset();
    s_ui.wr_syncing = true;
    Rebuild();
    const uint32_t my_gen = s_ui.gen;
    if (xTaskCreatePinnedToCoreWithCaps(WeReadSyncTask, "wr_sync", 12 * 1024,
                                        reinterpret_cast<void*>(static_cast<uintptr_t>(my_gen)),
                                        tskIDLE_PRIORITY + 2, nullptr, 0,
                                        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) != pdPASS) {
        s_ui.wr_syncing = false;
        Rebuild();
    }
}

// ── 手机扫码配置轮询 ───────────────────────────────────────────────────────
void StopSetupTimer() {
    if (s_ui.setup_timer) {
        lv_timer_delete(s_ui.setup_timer);
        s_ui.setup_timer = nullptr;
    }
}

void RefreshSetupQr() {
    if (!s_ui.page || !s_ui.add_open || !s_ui.add_qr_mode) return;
    const auto setup = valet::GetSetupStatus();
    if (setup.running && !setup.url.empty()) {
        std::string lib_url = setup.url;
        const size_t hash = lib_url.find('#');
        if (hash != std::string::npos) {
            lib_url = lib_url.substr(0, hash) + "?to=library" + lib_url.substr(hash);
        }
        if (s_ui.setup_qr && lv_obj_is_valid(s_ui.setup_qr) && lv_obj_has_flag(s_ui.setup_qr, LV_OBJ_FLAG_HIDDEN)) {
            lv_qrcode_update(s_ui.setup_qr, lib_url.data(), lib_url.size());
            lv_obj_clear_flag(s_ui.setup_qr, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(s_ui.page);
            EpdRequestScreenChange();
        }
        if (s_ui.setup_addr && lv_obj_is_valid(s_ui.setup_addr) && hash != std::string::npos) {
            lv_label_set_text(s_ui.setup_addr, setup.url.substr(0, hash).c_str());
        }
    } else if (setup.starting) {
        if (s_ui.setup_addr && lv_obj_is_valid(s_ui.setup_addr)) {
            lv_label_set_text(s_ui.setup_addr, Text("正在开启局域网配置页…", "Starting setup page…"));
        }
    }
    const std::string now_sig = LibrariesSignature();
    if (now_sig != s_ui.setup_sig) {
        s_ui.setup_sig = now_sig;
        s_ui.add_open = false;
        s_ui.add_qr_mode = false;
        StopSetupTimer();
        valet::CloseSetupSession();
        UpdateHeading();
        Rebuild();
        ScreenShowToast(Text("书架来源已同步", "Shelf source added"));
    }
}

// ── 一行来源（左标题+副标题，右单个操作按钮）──────────────────────────────
lv_obj_t* AddSourceActionRow(lv_obj_t* parent, const char* title, const char* detail,
                             const char* btn_text, lv_event_cb_t btn_cb, intptr_t data, bool first) {
    auto* row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), 112);
    lv_obj_set_style_border_width(row, 2, 0);
    lv_obj_set_style_border_side(row, static_cast<lv_border_side_t>(
        LV_BORDER_SIDE_BOTTOM | (first ? LV_BORDER_SIDE_TOP : LV_BORDER_SIDE_NONE)), 0);
    lv_obj_set_style_border_color(row, lv_color_black(), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

    const int right_pad = (btn_text && *btn_text) ? 148 : 12;
    auto* name = lv_label_create(row);
    lv_label_set_text(name, title);
    lv_obj_set_style_text_font(name, Strong(), 0);
    lv_obj_set_style_text_color(name, lv_color_black(), 0);
    lv_obj_set_width(name, lv_pct(100));
    lv_obj_set_style_pad_right(name, right_pad, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 4, -20);
    lv_obj_clear_flag(name, LV_OBJ_FLAG_CLICKABLE);

    auto* sub = lv_label_create(row);
    lv_label_set_text(sub, detail);
    lv_obj_set_style_text_font(sub, Small(), 0);
    lv_obj_set_style_text_color(sub, lv_color_black(), 0);
    lv_obj_set_width(sub, lv_pct(100));
    lv_obj_set_style_pad_right(sub, right_pad, 0);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
    lv_obj_align(sub, LV_ALIGN_LEFT_MID, 4, 22);
    lv_obj_clear_flag(sub, LV_OBJ_FLAG_CLICKABLE);

    if (btn_text && *btn_text && btn_cb) {
        auto* btn = SettingsValetButton(row, btn_text, btn_cb, data, false);
        lv_obj_set_size(btn, 132, 68);
        lv_obj_align(btn, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    return row;
}

void BuildAddSourceView(lv_obj_t* page) {
    SettingsValetLabel(page, Text("添加方式", "Method"));
    const char* const modes[] = {Text("直接内联填", "Type inline"), Text("手机扫码填", "Scan QR")};
    auto* seg = SettingsValetSegments(page, modes, 2, [](lv_event_t* e) {
        const bool qr = reinterpret_cast<intptr_t>(lv_event_get_user_data(e)) != 0;
        if (s_ui.add_qr_mode == qr) return;
        s_ui.add_qr_mode = qr;
        CloseKeyboard();
        if (!qr) {
            StopSetupTimer();
            valet::CloseSetupSession();
        }
        lv_async_call([](void*) { Rebuild(); }, nullptr);
    });
    SettingsValetSelect(seg, s_ui.add_qr_mode ? 1 : 0);
    SettingsValetGap(page, 26);

    if (s_ui.add_qr_mode) {
        s_ui.setup_sig = LibrariesSignature();
        // 二维码 + 右侧无外框两行提示（左二维码，右「手机扫码，或在浏览器打开」+ 网址）
        auto* top = lv_obj_create(page);
        lv_obj_remove_style_all(top);
        lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(top, 24, 0);
        lv_obj_clear_flag(top, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(top, LV_OBJ_FLAG_CLICKABLE);

        const lv_coord_t qr_side = UiSx(148);
        auto* frame = UiCreateQrFrame(top, qr_side);
        auto* qr = lv_qrcode_create(frame);
        lv_qrcode_set_size(qr, qr_side);
        lv_qrcode_set_dark_color(qr, lv_color_black());
        lv_qrcode_set_light_color(qr, lv_color_white());
        lv_qrcode_set_quiet_zone(qr, true);
        lv_obj_center(qr);
        lv_obj_add_flag(qr, LV_OBJ_FLAG_HIDDEN);
        s_ui.setup_qr = qr;

        auto* right = lv_obj_create(top);
        lv_obj_remove_style_all(right);
        lv_obj_set_flex_grow(right, 1);
        lv_obj_set_height(right, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(right, 12, 0);
        lv_obj_clear_flag(right, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(right, LV_OBJ_FLAG_CLICKABLE);

        auto* l1 = lv_label_create(right);
        lv_label_set_text(l1, Text("手机扫码，或在浏览器打开", "Scan, or open in browser"));
        lv_obj_set_style_text_font(l1, Small(), 0);
        lv_obj_set_width(l1, lv_pct(100));
        lv_label_set_long_mode(l1, LV_LABEL_LONG_WRAP);

        s_ui.setup_addr = lv_label_create(right);
        lv_label_set_text(s_ui.setup_addr, "http://…/setup");
        lv_obj_set_style_text_font(s_ui.setup_addr, Strong(), 0);
        lv_obj_set_width(s_ui.setup_addr, lv_pct(100));
        lv_label_set_long_mode(s_ui.setup_addr, LV_LABEL_LONG_DOT);

        s_ui.setup_tip = SettingsValetNote(page, Text(
            "手机与设备连接同一个 Wi-Fi，在网页里粘贴 OPDS 链接与口令，保存后书架自动同步。",
            "On the same Wi-Fi, paste the OPDS URL and token on your phone."));

        StopSetupTimer();
        s_ui.setup_timer = lv_timer_create([](lv_timer_t*) { RefreshSetupQr(); }, 600, nullptr);
        Application::GetInstance().Schedule([]() {
            valet::StartSetupServer();
            ScreenLvAsync([](void*) { RefreshSetupQr(); }, nullptr);
        }, Application::TaskDomain::Network);
        return;
    }

    auto make_input_box = [](lv_obj_t* parent, AddField field, lv_obj_t** out_lbl) {
        auto* box = lv_obj_create(parent);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, lv_pct(100), 74);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, lv_color_black(), 0);
        lv_obj_set_style_radius(box, 6, 0);
        lv_obj_set_style_pad_hor(box, 18, 0);
        lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(box);
        lv_obj_add_event_cb(box, [](lv_event_t* e) {
            const auto f = static_cast<AddField>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
            OpenFieldKeyboard(f);
        }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(field)));
        auto* lbl = lv_label_create(box);
        lv_obj_set_style_text_font(lbl, fontpack_lv_font_ui(), 0);
        lv_obj_set_style_text_color(lbl, lv_color_black(), 0);
        lv_obj_set_width(lbl, lv_pct(100));
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
        *out_lbl = lbl;
        return box;
    };

    SettingsValetLabel(page, Text("服务地址（OPDS）", "OPDS URL"));
    s_ui.url_box = make_input_box(page, AddField::kUrl, &s_ui.url_lbl);
    SettingsValetGap(page, 22);

    SettingsValetLabel(page, Text("名称与口令（可选）", "Name & Token (Optional)"));
    auto* pair = SettingsValetPairs(page);
    s_ui.name_box = make_input_box(pair, AddField::kName, &s_ui.name_lbl);
    SettingsValetHalf(s_ui.name_box, 74);
    lv_obj_align(s_ui.name_lbl, LV_ALIGN_LEFT_MID, 0, 0);
    s_ui.pass_box = make_input_box(pair, AddField::kPass, &s_ui.pass_lbl);
    SettingsValetHalf(s_ui.pass_box, 74);
    lv_obj_align(s_ui.pass_lbl, LV_ALIGN_LEFT_MID, 0, 0);
    SettingsValetGap(page, 22);

    auto* btns = SettingsValetPairs(page);
    auto* cancel_btn = SettingsValetButton(btns, Text("取消", "Cancel"), [](lv_event_t*) {
        CloseKeyboard();
        s_ui.add_open = false;
        UpdateHeading();
        lv_async_call([](void*) { Rebuild(); }, nullptr);
    }, 0, false);
    SettingsValetHalf(cancel_btn, 74);
    auto* save_btn = SettingsValetButton(btns, Text("保存来源", "Save Source"), [](lv_event_t*) {
        std::string url = s_ui.draft_url;
        while (!url.empty() && url.front() == ' ') url.erase(url.begin());
        while (!url.empty() && url.back() == ' ') url.pop_back();
        if (!valet::LibraryUrlValid(url)) {
            ScreenShowToast(Text("请填写 http:// 或 https:// 开头的有效地址", "Enter a valid http(s) URL"));
            return;
        }
        auto items = valet::LoadLibrarySources();
        if (items.size() >= valet::kMaxLibraries) {
            ScreenShowToast(Text("书架来源已达上限", "Maximum sources reached"));
            return;
        }
        valet::LibrarySource src;
        src.id = valet::NewLibraryId();
        src.url = url;
        src.name = s_ui.draft_name.empty() ? valet::LibraryNameFromUrl(url) : s_ui.draft_name;
        src.password = s_ui.draft_pass;
        src.rich = valet::LibraryRichUrl(url) || !src.password.empty();
        items.push_back(std::move(src));
        if (!valet::SaveLibrarySources(items)) {
            ScreenShowToast(Text("保存失败，请重试", "Save failed"));
            return;
        }
        CloseKeyboard();
        s_ui.draft_url.clear();
        s_ui.draft_name.clear();
        s_ui.draft_pass.clear();
        s_ui.add_open = false;
        UpdateHeading();
        ScreenShowToast(Text("已添加书架来源", "Shelf source added"));
        lv_async_call([](void*) { Rebuild(); }, nullptr);
    }, 0, true);
    SettingsValetHalf(save_btn, 74);

    RefreshFieldLabels();
    // 刚进入内联填时自动打开 URL 软键盘（英文连续提示）
    lv_async_call([](void*) {
        if (s_ui.page && s_ui.add_open && !s_ui.add_qr_mode && !s_ui.kb_sheet) {
            OpenFieldKeyboard(s_ui.active_field);
        }
    }, nullptr);
}

void Rebuild() {
    if (!s_ui.page || !lv_obj_is_valid(s_ui.page)) return;
    CloseKeyboard();
    s_ui.url_box = s_ui.url_lbl = s_ui.name_box = s_ui.name_lbl = s_ui.pass_box = s_ui.pass_lbl = nullptr;
    s_ui.setup_qr = s_ui.setup_addr = s_ui.setup_tip = nullptr;
    lv_obj_clean(s_ui.page);
    lv_obj_set_style_pad_row(s_ui.page, 0, 0);
    UpdateHeading();

    if (s_ui.add_open) {
        BuildAddSourceView(s_ui.page);
        return;
    }

    BookReaderPrefsEnsureLoaded();
    SettingsValetLabel(s_ui.page, Text("展现形式", "Display"));
    const char* const views[] = {Text("封面", "Covers"), Text("列表", "List")};
    auto* view_seg = SettingsValetSegments(s_ui.page, views, 2, [](lv_event_t* e) {
        const int idx = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        const int mode = (idx == 1) ? kBookReaderShelfViewList : kBookReaderShelfViewCover;
        if (BookReaderPrefsShelfView() != mode) {
            BookReaderPrefsSetShelfView(mode);
            Book_State().shelf.shelf_view = mode;
        }
        SettingsValetSelect(lv_obj_get_parent(static_cast<lv_obj_t*>(lv_event_get_target(e))), idx);
    });
    SettingsValetSelect(view_seg, BookReaderPrefsShelfView() == kBookReaderShelfViewList ? 1 : 0);
    SettingsValetGap(s_ui.page, 32);

    SettingsValetLabel(s_ui.page, Text("书架来源", "Sources"));
    // 1. 微信读书
    if (valet::weread::IsLoggedIn()) {
        const char* wr_sub = s_ui.wr_syncing ? Text("正在同步在读书籍…", "Syncing in-progress books…")
                           : (s_ui.wr_unsynced_count == 0) ? Text("已登录 · 在读书籍已同步", "Signed in · Synced")
                                                           : Text("已登录 · 可同步云端在读书籍", "Signed in · Ready to sync");
        const char* wr_btn = s_ui.wr_syncing ? Text("同步中", "Syncing") : Text("同步", "Sync");
        AddSourceActionRow(s_ui.page, Text("微信读书", "WeRead"), wr_sub, wr_btn, [](lv_event_t*) {
            StartWeReadSync();
        }, 0, true);
    } else {
        AddSourceActionRow(s_ui.page, Text("微信读书", "WeRead"), Text("未登录", "Not signed in"),
                           Text("扫码登录", "Sign In"), [](lv_event_t*) {
            OpenWeReadQr();
        }, 0, true);
    }

    // 2. 自定义 OPDS 来源
    const auto libs = valet::LoadLibrarySources();
    for (size_t i = 0; i < libs.size(); ++i) {
        const auto& lib = libs[i];
        const std::string host = valet::LibraryNameFromUrl(lib.url);
        AddSourceActionRow(s_ui.page, lib.name.c_str(), host.empty() ? lib.url.c_str() : host.c_str(),
                           Text("移除", "Remove"), [](lv_event_t* e) {
            const size_t idx = static_cast<size_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
            auto current = valet::LoadLibrarySources();
            if (idx < current.size()) {
                current.erase(current.begin() + static_cast<std::ptrdiff_t>(idx));
                valet::SaveLibrarySources(current);
                ScreenShowToast(Text("已移除来源", "Source removed"));
                lv_async_call([](void*) { Rebuild(); }, nullptr);
            }
        }, static_cast<intptr_t>(i), false);
    }

    // 3. + 添加书架来源 ›
    SettingsValetRow(s_ui.page, Text("+ 添加书架来源", "+ Add shelf source"),
                     Text("支持直接内联输入或手机扫码填写", "Type inline with keyboard or scan QR"),
                     [](lv_event_t*) {
        s_ui.add_open = true;
        s_ui.add_qr_mode = false;
        s_ui.active_field = AddField::kUrl;
        UpdateHeading();
        lv_async_call([](void*) { Rebuild(); }, nullptr);
    }, 0, false);
}
} // namespace

std::string SettingsShelfPage_Summary() {
    BookReaderPrefsEnsureLoaded();
    const bool is_list = (BookReaderPrefsShelfView() == kBookReaderShelfViewList);
    std::string out = is_list ? Text("列表视图", "List") : Text("封面视图", "Covers");
    out += Text(" · 来源：", " · Sources: ");
    out += Text("微读", "WeRead");
    for (const auto& lib : valet::LoadLibrarySources()) {
        out += Text("、", ", ") + lib.name;
    }
    return out;
}

const char* SettingsShelfPage_Title() {
    return s_ui.add_open ? Text("添加书架来源", "Add Shelf Source") : Text("书架设定", "Shelf Settings");
}

void SettingsShelfPage_SetHeadingLabel(lv_obj_t* heading) {
    s_ui.heading = heading;
}

bool SettingsShelfPage_NavigateUp() {
    if (s_ui.wr_mask) {
        CloseWeReadQr();
        return true;
    }
    if (s_ui.kb_sheet) {
        CloseKeyboard();
        return true;
    }
    if (s_ui.add_open) {
        s_ui.add_open = false;
        s_ui.add_qr_mode = false;
        StopSetupTimer();
        valet::CloseSetupSession();
        UpdateHeading();
        Rebuild();
        return true;
    }
    return false;
}

void SettingsShelfPage_Reset() {
    s_sync_gate.RequestStop();
    CloseWeReadQr();
    CloseKeyboard();
    StopSetupTimer();
    if (s_ui.add_open && s_ui.add_qr_mode) {
        valet::CloseSetupSession();
    }
    ++s_ui.gen;
    s_ui = Ui{};
}

void SettingsShelfPage_Build(lv_obj_t* page) {
    s_ui.page = page;
    ++s_ui.gen;
    Rebuild();
}
