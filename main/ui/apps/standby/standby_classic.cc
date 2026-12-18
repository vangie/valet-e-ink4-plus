#include <cstdio>
#include "ui/apps/standby/standby_classic.h"
#include "ui/apps/book/shelf/book_home.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "infra/tasks/task_create.h"
#include "business/reader/book_library.h"
#include "business/reader/book_cover_sidecar.h"
#include "boards/common/storage/sd_access.h"
#include <freertos/idf_additions.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <sys/stat.h>
#include <new>
#include <memory>
#include <atomic>
#include <vector>
#include <string>
#include <algorithm>
#include "valet_reading_context.h"
#include "assistant_profiles.h"
#include "business/reader/book_progress_cache.h"
#include "business/reader/book_home_snapshot.h"
#include "business/conversation/chat_cloud.h"
#include <cstring>
#include <ctime>
#include <esp_log.h>
#include <lvgl.h>
#include "ui/common/drawing/font/ui_fonts.h"
#include "assets/lang_config.h"
#include "boards/common/board/board.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "ui/common/drawing/font/valet_fonts.h"
#include "ui/apps/standby/standby_classic_priv.h"
#include "ui/apps/standby/standby_classic_todos.h"
#include "ui/apps/standby/standby_classic_ui.h"
#include "ui/common/widgets/weather_view.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/drawing/rendering/home_icon_source.h"
#include "ui/common/drawing/ui_layout.h"
#include "ui/common/drawing/ui_theme.h"

bool StandbyClassic_alive = false;
bool StandbyClassic_as_overlay = false;
std::vector<TodoItem> StandbyClassic_todos;

StandbyClassicUiState& StandbyClassic_State() {
    static StandbyClassicUiState s;
    return s;
}

const lv_font_t* StandbyClassic_WeatherFont() {
    return UiFont(UiFontRole::Large);
}

const lv_font_t* StandbyClassic_TodoFont() {
    return UiFont();
}

// Valet 待机页。这台设备先是 AI 终端，其次是阅读器，最后才是待办，所以从上到下：
//   日期（一行小字）→「按住，直接问」，圆形箭头正对 AI 键 → 在读的书，圆形箭头正对电源键 → 今天的待办。
// 待机时屏不再刷新，只放整个待机期间都对的东西：没有时钟，不写当时气温，电量低于 20% 才出现。
// 两枚箭头的高度照机身右侧的键：AI 键中心 y≈266，电源键中心 y≈875（模拟器 sim/design.css .v-sb3）。
namespace {
constexpr int kValetSide = 36;
constexpr int kAiKeyY = 266;
constexpr int kPowerKeyY = 875;
constexpr int kAiCircle = 48;
constexpr int kPowerCircle = 40;
lv_obj_t* s_top = nullptr;       // 日期 · 星期 · 农历
lv_obj_t* s_low = nullptr;       // 电量低于 20% 时才有字
lv_obj_t* s_who = nullptr;       // 问谁
lv_obj_t* s_book = nullptr;      // 线装书
lv_obj_t* s_book_slip = nullptr; // 题签（竖排书名）
lv_obj_t* s_book_title = nullptr;
lv_obj_t* s_book_author = nullptr;
lv_obj_t* s_quote = nullptr;      // 停下那一页的最后一句
lv_obj_t* s_book_where = nullptr;
lv_obj_t* s_book_bar = nullptr;
lv_obj_t* s_book_fill = nullptr;
lv_obj_t* s_book_pct = nullptr;
lv_obj_t* s_read_cta = nullptr;
lv_obj_t* s_read_circle = nullptr;
lv_obj_t* s_book_slip_box = nullptr;
lv_obj_t* s_cover = nullptr;       // 原书封面（有就用，不画线装书）
// 封面在后台从 SD 读（旁路封面，没有就从书里抽）；读到之前待机流程等着，最多 kCoverWaitUs
constexpr int kCoverW = 144, kCoverH = 218;
constexpr int64_t kCoverWaitUs = 5000000;
RasterImage s_cover_image;
std::atomic<uint32_t> s_cover_epoch{0};
std::atomic<bool> s_cover_pending{false};
std::atomic<int64_t> s_cover_started_us{0};
std::atomic<bool> s_cover_abort{false};
struct CoverLoad : ScreenUiCompletion {
    uint32_t epoch = 0;
    std::string path;
    RasterImage image;
    bool ok = false;
};
const lv_font_t* ValetSmall() { const auto* f = fontpack_lv_font_get(25, 2); return f ? f : fontpack_lv_font_ui(); }
const lv_font_t* ValetBody() { const auto* f = fontpack_lv_font_get(30, 2); return f ? f : fontpack_lv_font_ui(); }
const lv_font_t* ValetStrong() { const auto* f = fontpack_lv_font_get(30, 4); return f ? f : fontpack_lv_font_ui(); }
bool Zh() { return std::strcmp(LangCurrent(), "zh-CN") == 0; }
const char* T(const char* zh, const char* en) { return Zh() ? zh : en; }
lv_obj_t* ValetLabel(lv_obj_t* parent, const char* text, const lv_font_t* font) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, UiColorForeground(), 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}
lv_obj_t* ValetBox(lv_obj_t* parent, int x, int y, int w, int h) {
    auto* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_clear_flag(box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return box;
}
lv_obj_t* ValetRule(lv_obj_t* parent, int y, int thick) {
    auto* rule = ValetBox(parent, kValetSide, y, LV_HOR_RES - 2 * kValetSide, thick);
    lv_obj_set_style_bg_color(rule, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    return rule;
}
void Line(lv_layer_t* layer, int x1, int y1, int x2, int y2, int width, lv_color_t color) {
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.width = width;
    line.opa = LV_OPA_COVER;
    line.round_start = line.round_end = 1;
    line.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
    line.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
    lv_draw_line(layer, &line);
}
// 声纹：十根细竖线，高低不齐、最高的偏右一点，像一段正在说的话（和模拟器 SB_WAVE 同一组高度）
void DrawWave(lv_event_t* e) {
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    static const int kHeight[] = {22, 42, 30, 68, 100, 56, 84, 38, 50, 24};   // 占整个高度的百分比
    constexpr int kBars = sizeof(kHeight) / sizeof(kHeight[0]);
    const int h = lv_area_get_height(&a) - 6, cy = a.y1 + lv_area_get_height(&a) / 2;
    const int pitch = lv_area_get_width(&a) / kBars;
    for (int i = 0; i < kBars; ++i) {
        const int x = a.x1 + pitch / 2 + i * pitch;
        const int half = std::max(3, h * kHeight[i] / 200);
        Line(lv_event_get_layer(e), x, cy - half, x, cy + half, 5, UiColorForeground());
    }
}
// 圆里一个白色箭头「›」，指向右边的实体键
void DrawCircleArrow(lv_event_t* e) {
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    const int d = lv_area_get_width(&a);
    const int cx = a.x1 + d / 2 + d / 16, cy = a.y1 + d / 2, arm = d * 5 / 24;
    const int width = d >= 44 ? 5 : 4;
    Line(lv_event_get_layer(e), cx - arm / 2, cy - arm, cx + arm / 2, cy, width, UiColorBackground());
    Line(lv_event_get_layer(e), cx + arm / 2, cy, cx - arm / 2, cy + arm, width, UiColorBackground());
}
lv_obj_t* CircleArrow(lv_obj_t* parent, int center_y, int d) {
    auto* circle = ValetBox(parent, LV_HOR_RES - kValetSide - d, center_y - d / 2, d, d);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(circle, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(circle, DrawCircleArrow, LV_EVENT_DRAW_MAIN_END, nullptr);
    return circle;
}
// 线装书：装订线、四针、上下包角
void DrawBinding(lv_event_t* e) {
    if (s_cover != nullptr) return;   // 有封面就不画线装书
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)), &a);
    const int bind = 11, h = lv_area_get_height(&a);
    auto* layer = lv_event_get_layer(e);
    Line(layer, a.x1 + bind, a.y1, a.x1 + bind, a.y2, 2, UiColorForeground());
    for (int k : {12, 37, 63, 88}) Line(layer, a.x1, a.y1 + h * k / 100, a.x1 + bind, a.y1 + h * k / 100, 2, UiColorForeground());
    lv_draw_rect_dsc_t corner;
    lv_draw_rect_dsc_init(&corner);
    corner.bg_color = UiColorForeground();
    corner.bg_opa = LV_OPA_COVER;
    const lv_area_t top = {a.x1, a.y1, a.x1 + bind, a.y1 + 11}, bottom = {a.x1, a.y2 - 11, a.x1 + bind, a.y2};
    lv_draw_rect(layer, &corner, &top);
    lv_draw_rect(layer, &corner, &bottom);
}
std::string StemOf(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) name.resize(dot);
    return name;
}
// 题签竖排：每个字一行，最多四个字
std::string Vertical(const std::string& text) {
    std::string out;
    int n = 0;
    for (size_t i = 0; i < text.size() && n < 4;) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (c == ' ') { i += len; continue; }
        if (!out.empty()) out += '\n';
        out.append(text, i, len);
        i += len;
        ++n;
    }
    return out;
}
void Show(lv_obj_t* obj, bool on) {
    if (!obj) return;
    if (on) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}
void RefreshTop() {
    if (!s_top) return;
    char text[96] = "";
    time_t now = time(nullptr);
    struct tm tm_info = {};
    if (localtime_r(&now, &tm_info) != nullptr && tm_info.tm_year >= (2020 - 1900)) {
        static const char* const kZh[] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
        static const char* const kEn[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
        static const char* const kMon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        if (Zh()) {
            char lunar[24] = "";
            const WeatherSnap snap = WeatherCacheSnapshot();
            if (snap.valid) WeatherView_FormatLunarOrWeekday(lunar, sizeof(lunar), snap.lunar);
            std::snprintf(text, sizeof(text), "%d 月 %d 日　%s%s%s", tm_info.tm_mon + 1, tm_info.tm_mday, kZh[tm_info.tm_wday],
                          lunar[0] ? "　" : "", lunar);
        } else {
            std::snprintf(text, sizeof(text), "%s, %d %s", kEn[tm_info.tm_wday], tm_info.tm_mday, kMon[tm_info.tm_mon]);
        }
    }
    lv_label_set_text(s_top, text);
    char low[32] = "";
    int level = 0;
    bool charging = false, discharging = false;
    if (Board::GetInstance().GetBatteryLevel(level, charging, discharging) && level < 20 && !charging)
        std::snprintf(low, sizeof(low), "%s %d%%", T("电量", "Battery"), level);
    if (s_low) lv_label_set_text(s_low, low);
}
void RefreshAi() {
    if (!s_who) return;
    std::string who = T("问 ", "Ask ");
    if (ChatCloudIsCustom()) {
        const auto profiles = valet::LoadAssistantProfiles();
        if (const auto* active = profiles.Active()) {
            who += active->name;
            who += " · ";
            who += custom_chat::BackendLabel(active->connection.backend);
        } else {
            who = T("还没连上你的助手", "No assistant connected");
        }
    } else {
        who += ChatCloudIsYunxin() ? T("网易", "NetEase") : T("百问", "Baiwen");
    }
    lv_label_set_text(s_who, who.c_str());
}
void ApplyCover(ScreenUiCompletion* completion) {
    std::unique_ptr<CoverLoad> load(static_cast<CoverLoad*>(completion));
    if (load->epoch != s_cover_epoch.load()) return;
    s_cover_pending.store(false);
    if (StandbyClassic_alive && load->ok && !load->image.empty() && s_book != nullptr) {
        s_cover_image = std::move(load->image);
        s_cover_image.BindDsc();
        s_cover = lv_image_create(s_book);
        lv_image_set_src(s_cover, &s_cover_image.dsc);
        EpdSetContentRole(s_cover, EpdContentRole::Cover);
        lv_obj_clear_flag(s_cover, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_center(s_cover);
        Show(s_book_slip_box, false);
        lv_obj_invalidate(s_book);
        // 只有真的换了画面才要再等一帧刷屏；读不到封面时什么都没变，不会再有刷屏，
        // 这时再去要一帧，待机流程会一直等到 30 秒超时、放弃待机（2026-11-30 拔线后不待机）
        StandbyScreen_ClassicContentChanged();
    }
}
void CoverTask(void* arg) {
    auto* load = static_cast<CoverLoad*>(arg);
    try {
        SdAccessPermit permit;
        BookInfo info;
        info.path = load->path;
        info.format = DetectFormatByPath(info.path.c_str());
        struct stat status{};
        if (stat(info.path.c_str(), &status) == 0) {
            info.file_size = status.st_size;
            info.mtime = status.st_mtime;
            // 先用旁路封面（快）；没有再从书里抽，抽出来会写回旁路，下次就快了
            load->ok = BookCoverLoader_TryLoadBookSidecarPreview(info, kCoverW, kCoverH, load->image) ||
                       (!s_cover_abort.load() &&
                        BookCoverLoader_LoadBookDetailCover(info, kCoverW, kCoverH, load->image, ThumbnailFit::Contain, &s_cover_abort));
            if (!load->ok) load->image.Reset();
        }
    } catch (const std::bad_alloc&) {
        load->ok = false;
        load->image.Reset();
    }
    ScreenCompleteWork(load, true);
    vTaskDeleteWithCaps(nullptr);
}
void StartCoverLoad(const std::string& path) {
    const uint32_t epoch = s_cover_epoch.fetch_add(1) + 1;
    if (path.empty() || SdAccessIsQuiescing()) return;
    auto* load = new (std::nothrow) CoverLoad{};
    if (!load) return;
    load->apply = ApplyCover;
    load->epoch = epoch;
    load->path = path;
    s_cover_abort.store(false);
    s_cover_started_us.store(esp_timer_get_time());
    s_cover_pending.store(true);
    if (FirmwareCreateTask(CoverTask, "stb_cover", 12 * 1024, load, 5, nullptr, 0,
                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        s_cover_pending.store(false);
        delete load;
    }
}
// 摘句：这一页最后一个整句（以 。！？… 结尾，可带后引号）；页尾半句不算。太长就只留末尾。
std::string LastSentence(const std::string& text) {
    static const char* const kEnds[] = {"。", "！", "？", "…", "!", "?"};
    static const char* const kClose[] = {"”", "」", "』", "’", "\"", "）"};
    auto ends_at = [&](size_t at, size_t& len) {
        for (const char* e : kEnds) {
            const size_t n = std::strlen(e);
            if (text.compare(at, n, e) == 0) {
                len = n;
                for (bool more = true; more;) {
                    more = false;
                    for (const char* c : kClose) {
                        const size_t m = std::strlen(c);
                        if (text.compare(at + len, m, c) == 0) { len += m; more = true; }
                    }
                }
                return true;
            }
        }
        return false;
    };
    size_t last_end = std::string::npos, prev_end = 0;
    for (size_t i = 0; i < text.size();) {
        size_t len = 0;
        if (ends_at(i, len)) {
            // 连着的句末号（「……」「！？」）算一个，不切出空句
            if (last_end != i) prev_end = last_end == std::string::npos ? 0 : last_end;
            last_end = i + len;
            i += len;
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(text[i]);
        i += c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    }
    std::string out = last_end == std::string::npos ? text : text.substr(prev_end, last_end - prev_end);
    const size_t start = out.find_first_not_of(" \n\t\r\xe3\x80\x80");
    out = start == std::string::npos ? std::string() : out.substr(start);
    // 段与段之间的换行：中文直接接上，英文补一个空格
    std::string joined;
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i] != '\n') { joined += out[i]; continue; }
        if (!joined.empty() && static_cast<unsigned char>(joined.back()) < 0x80) joined += ' ';
    }
    out = joined;
    // 屏上最多三行（约 56 个字）：长句只留末尾，前面加省略号
    std::vector<size_t> starts;
    for (size_t i = 0; i < out.size();) {
        starts.push_back(i);
        const unsigned char c = static_cast<unsigned char>(out[i]);
        i += c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    }
    constexpr size_t kMaxChars = 56;   // 30 px 字，三行以内
    if (starts.size() > kMaxChars) out = "…" + out.substr(starts[starts.size() - kMaxChars + 1]);
    return out;
}
void RefreshBook() {
    if (!s_book_title) return;
    const std::string path = BookHomeSnapshotLoadLatestAbsPath();
    const bool has = !path.empty();
    std::string title = has ? StemOf(path) : T("还没有在读的书", "Nothing open yet");
    std::string where, author, quote;
    // 读过的那一页还在内存里（浅睡不丢）：书名、作者、回目、摘句都从它来；刚开机没读过就只有书名和进度
    const valet::ReadingContext ctx = valet::LatestReadingPage();
    if (has && ctx.Valid() && ctx.book_id == valet::BookIdForPath(path)) {
        if (!ctx.title.empty()) title = ctx.title;
        if (ctx.chapter != title) where = ctx.chapter;   // 目录项就叫书名时不重复写
        author = ReadingHome_ShortAuthor(ctx.author);   // 和阅读首页同一套：去国别、只取第一位、跳过丛书名
        quote = LastSentence(ctx.text);
    }
    int progress = -1;
    BookSession::ProgressPeek peek;
    if (has && BookProgressCacheTryGet(path.c_str(), peek) && peek.progress_x10 >= 0) progress = std::min(peek.progress_x10, 1000);
    lv_label_set_text(s_book_title, title.c_str());
    lv_label_set_text(s_book_slip, Vertical(title).c_str());
    if (has && s_cover == nullptr && !s_cover_pending.load()) StartCoverLoad(path);
    lv_label_set_text(s_book_where, where.c_str());
    lv_label_set_text(s_book_author, author.c_str());
    lv_label_set_text(s_quote, quote.empty() ? "" : ("「" + quote + "」").c_str());
    Show(s_book, has);
    Show(s_book_where, !where.empty());
    Show(s_book_author, !author.empty());
    Show(s_quote, !quote.empty());
    // 书名一行放得下：书名、作者、回目、进度都写；书名要两行：只留书名和进度，最多两行
    lv_obj_set_height(s_book_title, LV_SIZE_CONTENT);
    lv_obj_update_layout(s_book_title);
    const int line = ValetStrong()->line_height;
    const int lines = std::max<int>(1, (lv_obj_get_height(s_book_title) + line / 2) / line);
    if (lines > 2) lv_obj_set_height(s_book_title, line * 2);
    if (lines > 1) {
        Show(s_book_author, false);
        Show(s_book_where, false);
    }
    Show(s_book_bar, progress >= 0);
    Show(s_book_pct, progress >= 0);
    if (progress >= 0) {
        char pct[16];
        std::snprintf(pct, sizeof(pct), "%d%%", (progress + 5) / 10);
        lv_label_set_text(s_book_pct, pct);
        lv_obj_set_width(s_book_fill, std::max<int>(0, lv_obj_get_width(s_book_bar) * progress / 1000));
    }
    lv_label_set_text(s_read_cta, has ? T("按电源键，接着读", "Power key: keep reading") : T("按电源键醒来", "Power key wakes"));
}
}

void StandbyClassic_RefreshDateOnce() {
    RefreshTop();
    RefreshAi();
    RefreshBook();
}

void StandbyClassic_ApplyWeatherUi() {
    // 天气只用来写农历；当时的气温待机几个小时就不对了，不放
    if (StandbyClassic_alive) RefreshTop();
}

void StandbyClassic_BuildUi(lv_obj_t* root) {
    lv_obj_set_style_bg_color(root, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    StandbyClassic_todos.clear();
    auto& ui = StandbyClassic_State();
    const int width = LV_HOR_RES;
    const int content = width - 2 * kValetSide;

    // 日期一行，最小；电量低时右边一个数
    s_top = ValetLabel(root, "", ValetSmall());
    lv_obj_set_pos(s_top, kValetSide, 40);
    s_low = ValetLabel(root, "", ValetSmall());
    lv_obj_align(s_low, LV_ALIGN_TOP_RIGHT, -kValetSide, 40);
    ui.date_lbl = s_top;

    // AI：靠右一组，声波、大字、问谁；大字这一行的中线正对 AI 键
    auto* wave = ValetBox(root, width - kValetSide - 124, 128, 126, 76);
    lv_obj_add_event_cb(wave, DrawWave, LV_EVENT_DRAW_MAIN, nullptr);
    CircleArrow(root, kAiKeyY, kAiCircle);
    auto* hero = ValetLabel(root, Zh() ? "按住，直接问" : "Hold and ask", Zh() ? &kValetHeroFont : ValetStrong());
    lv_obj_update_layout(hero);
    lv_obj_set_pos(hero, width - kValetSide - kAiCircle - 20 - lv_obj_get_width(hero), kAiKeyY - lv_obj_get_height(hero) / 2);
    s_who = ValetLabel(root, "", ValetBody());
    lv_obj_set_width(s_who, content);
    lv_obj_set_style_text_align(s_who, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(s_who, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_who, kValetSide, kAiKeyY + 44);
    // 在读：书占 AI 下面到待办之间的一整块——线装书、书名、作者、回目、进度，再摘停下那一页的最后一句
    ValetRule(root, 394, 3);
    s_book = ValetBox(root, kValetSide, 424, 150, 224);
    lv_obj_set_style_border_color(s_book, UiColorForeground(), 0);
    lv_obj_set_style_border_width(s_book, 3, 0);
    lv_obj_set_style_bg_color(s_book, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(s_book, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(s_book, DrawBinding, LV_EVENT_DRAW_MAIN_END, nullptr);
    auto* slip = ValetBox(s_book, 32, 18, 42, LV_SIZE_CONTENT);
    s_book_slip_box = slip;
    lv_obj_set_style_border_color(slip, UiColorForeground(), 0);
    lv_obj_set_style_border_width(slip, 2, 0);
    lv_obj_set_style_bg_color(slip, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(slip, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_ver(slip, 6, 0);
    s_book_slip = ValetLabel(slip, "", ValetSmall());
    lv_obj_set_width(s_book_slip, 38);
    lv_obj_set_style_text_align(s_book_slip, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(s_book_slip, 2, 0);
    const int text_x = kValetSide + 150 + 33;
    const int text_w = width - kValetSide - text_x;
    // 书名、作者、回目、进度排成一列：哪一项没有就收起来，进度跟着往上
    auto* column = ValetBox(root, text_x, 430, text_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(column, 14, 0);
    s_book_title = ValetLabel(column, "", ValetStrong());
    lv_obj_set_width(s_book_title, text_w);
    lv_label_set_long_mode(s_book_title, LV_LABEL_LONG_DOT);
    s_book_author = ValetLabel(column, "", ValetSmall());
    lv_obj_set_width(s_book_author, text_w);
    lv_label_set_long_mode(s_book_author, LV_LABEL_LONG_DOT);
    s_book_where = ValetLabel(column, "", ValetSmall());
    lv_obj_set_width(s_book_where, text_w);
    lv_label_set_long_mode(s_book_where, LV_LABEL_LONG_DOT);
    auto* progress_row = ValetBox(column, 0, 0, text_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(progress_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(progress_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(progress_row, 10, 0);
    // 进度：一根细线，读过的部分加粗；百分比紧跟在线后面
    s_book_bar = ValetBox(progress_row, 0, 0, text_w - 86, 8);
    auto* rule = ValetBox(s_book_bar, 0, 3, text_w - 86, 2);
    lv_obj_set_style_bg_color(rule, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    s_book_fill = ValetBox(s_book_bar, 0, 1, 0, 6);
    lv_obj_set_style_bg_color(s_book_fill, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(s_book_fill, LV_OPA_COVER, 0);
    s_book_pct = ValetLabel(progress_row, "", ValetSmall());
    s_quote = ValetLabel(root, "", ValetBody());   // 和模拟器一样，摘句用正文字号
    lv_obj_set_width(s_quote, content);
    lv_label_set_long_mode(s_quote, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(s_quote, 12, 0);
    lv_obj_set_pos(s_quote, kValetSide, 682);
    s_read_circle = CircleArrow(root, kPowerKeyY, kPowerCircle);
    s_read_cta = ValetLabel(root, "", ValetSmall());
    lv_obj_set_width(s_read_cta, content - kPowerCircle - 18);
    lv_obj_set_style_text_align(s_read_cta, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(s_read_cta, kValetSide, kPowerKeyY - ValetSmall()->line_height / 2);

    // 今天的待办，最多三条
    ValetRule(root, 948, 3);
    auto* caption = ValetLabel(root, T("今天", "Today"), ValetSmall());
    lv_obj_set_pos(caption, kValetSide, 968);
    ui.todo_host = lv_obj_create(root);
    lv_obj_remove_style_all(ui.todo_host);
    lv_obj_set_size(ui.todo_host, content, LV_SIZE_CONTENT);
    lv_obj_set_pos(ui.todo_host, kValetSide, 1008);
    lv_obj_set_flex_flow(ui.todo_host, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui.todo_host, 4, 0);
    lv_obj_clear_flag(ui.todo_host, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
}

bool StandbyClassic_IsContentReady() {
    if (!s_cover_pending.load()) return true;
    if (esp_timer_get_time() - s_cover_started_us.load() < kCoverWaitUs) return false;
    s_cover_abort.store(true);   // 读太久就不等了，画线装书
    return true;
}

void StandbyClassic_StartOverlayRuntime() {
    WeatherView_AddListener(StandbyClassic_ApplyWeatherUi);
    StandbyClassic_RefreshDateOnce();
    StandbyClassic_ApplyWeatherUi();
    StandbyClassic_ApplyTodosFromCache();
    WeatherView_RequestEnsure();
}

void StandbyClassic_Build(lv_obj_t* root, bool as_overlay) {
    if (root == nullptr) {
        return;
    }
    StandbyClassic_as_overlay = as_overlay;
    StandbyClassic_alive = true;
    StandbyClassic_State() = StandbyClassicUiState{};
    StandbyClassic_BuildUi(root);
}

void StandbyClassic_StartRuntime() {
    if (!StandbyClassic_alive) {
        return;
    }
    StandbyClassic_StartOverlayRuntime();
}

void StandbyClassic_StopRuntime() {
    WeatherView_RemoveListener(StandbyClassic_ApplyWeatherUi);
}

void StandbyClassic_Teardown() {
    StandbyClassic_StopRuntime();
    s_cover_epoch.fetch_add(1);   // 还在路上的封面作废
    s_cover_abort.store(true);
    s_cover_pending.store(false);
    s_cover = nullptr;
    s_book = nullptr;
    s_cover_image.Reset();
    StandbyClassic_alive = false;
    StandbyClassic_as_overlay = false;
    StandbyClassic_todos.clear();
    StandbyClassic_State() = StandbyClassicUiState{};
}
