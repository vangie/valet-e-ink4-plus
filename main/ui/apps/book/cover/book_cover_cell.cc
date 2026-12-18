#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <lvgl.h>
#include "ui/common/widgets/screen_text.h"
#include "ui/apps/book/cover/book_cover_cell.h"
#include "ui/common/drawing/font/fontpack_lvgl.h"
#include "assets/lang_config.h"
#include "business/reader/list_thumbnail_cache.h"
#include "business/reader/reader.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/apps/book/book_font_runtime.h"
#include "ui/apps/book/book_screen_priv.h"
#include "ui/apps/book/book_text_util.h"
#include "ui/apps/book/cover/book_cover_style.h"
#include "ui/apps/book/cover/book_cover_workers.h"
#include "business/reader/book_reader_prefs.h"
#include "ui/apps/book/shelf/book_bookshelf.h"
#include "ui/apps/book/shelf/book_shelf_ops.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/widgets/screen_options.h"
#include "ui/common/widgets/reading_assets.h"

lv_coord_t ReadingCoverCaptionHeight() {
    return std::max<lv_coord_t>(ReadingY(62), ScreenTextHeight(UiFont(UiFontRole::Caption)) + ReadingY(24));
}

lv_obj_t* CreateReadingCoverCaption(lv_obj_t* parent, const std::string& title, lv_coord_t width, int pct_x10,
                                     bool directory) {
    const int inset = ReadingX(4);
    const int inner = width - 2 * inset;
    auto* caption = lv_obj_create(parent);
    lv_obj_remove_style_all(caption);
    const int height = ReadingCoverCaptionHeight();
    lv_obj_set_size(caption, width, height);
    lv_obj_align(caption, LV_ALIGN_BOTTOM_MID, 0, 0);
    ReadingSetSurface(caption, directory ? ReadingSurface::FolderTitle : ReadingSurface::Standard);
    Book_DisableScroll(caption);
    lv_obj_clear_flag(caption, LV_OBJ_FLAG_CLICKABLE);
    EpdSetContentRole(caption, EpdContentRole::UiAntialias);

    if (pct_x10 < 0) {
        ReadingLine(caption, title.c_str(), UiFontRole::Caption, inset, 0, inner, height, LV_TEXT_ALIGN_CENTER);
        return caption;
    }
    // 固定预留完整百分比宽度，异步更新进度时书名保持原位。
    const int percent_w = ScreenMeasureTextWidth(UiFont(UiFontRole::Caption), "100%");
    const int title_w = inner - percent_w - ReadingX(4);
    const int line_h = height - ReadingY(22);
    ReadingLine(caption, title.c_str(), UiFontRole::Caption, inset, 0, title_w, line_h);
    ReadingLine(caption, "", UiFontRole::Caption, width - inset - percent_w, 0, percent_w, line_h,
                LV_TEXT_ALIGN_RIGHT);
    auto* progress = lv_bar_create(caption);
    lv_obj_remove_style_all(progress);
    lv_obj_set_size(progress, width - 2 * ReadingX(10), ReadingY(9));
    lv_obj_align(progress, LV_ALIGN_BOTTOM_MID, 0, -ReadingY(9));
    lv_bar_set_range(progress, 0, 1000);
    lv_obj_set_style_radius(progress, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_radius(progress, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(progress, UiColorBackground(), LV_PART_MAIN);
    lv_obj_set_style_bg_color(progress, UiColorForeground(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(progress, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_clear_flag(progress, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(progress);
    UpdateReadingCoverProgress(caption, pct_x10);
    return caption;
}

void UpdateReadingCoverProgress(lv_obj_t* caption, int pct_x10) {
    const int progress = std::clamp(pct_x10, 0, 1000);
    if (auto* bar = lv_obj_get_child_by_type(caption, 0, &lv_bar_class)) {
        lv_bar_set_value(bar, progress, LV_ANIM_OFF);
    }
    if (auto* value = lv_obj_get_child_by_type(caption, 1, &lv_label_class)) {
        lv_label_set_text_fmt(value, "%d%%", progress / 10);
    }
}

namespace {
uint32_t CoverStyleHash(const char* s) {
    uint32_t h = 2166136261u;
    if (!s) return 0;
    while (*s) {
        h ^= static_cast<uint8_t>(*s++);
        h *= 16777619u;
    }
    return h;
}

void OnCoverPlaceholderDraw(lv_event_t* e) {
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) return;
    lv_obj_t* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    if (!obj || !layer) return;
    // 若封面图片已显示（第一个子控件 lv_image 非 hidden），则不画占位装饰
    if (lv_obj_get_child_count(obj) > 0) {
        lv_obj_t* first = lv_obj_get_child(obj, 0);
        if (first && lv_obj_check_type(first, &lv_image_class) && !lv_obj_has_flag(first, LV_OBJ_FLAG_HIDDEN)) {
            return;
        }
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    const lv_coord_t cw = lv_area_get_width(&a);
    const lv_coord_t ch = lv_area_get_height(&a);
    if (cw < 32 || ch < 32) return;

    const int tpl = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))) & 3;
    const lv_coord_t bw = kCoverFrameBorder;

    lv_draw_rect_dsc_t ink;
    lv_draw_rect_dsc_init(&ink);
    ink.bg_color = lv_color_black();
    ink.bg_opa = LV_OPA_COVER;

    lv_draw_rect_dsc_t paper;
    lv_draw_rect_dsc_init(&paper);
    paper.bg_color = lv_color_white();
    paper.bg_opa = LV_OPA_COVER;

    auto fill_rect = [&](const lv_draw_rect_dsc_t& d, lv_coord_t x1, lv_coord_t y1, lv_coord_t x2, lv_coord_t y2) {
        if (x1 > x2 || y1 > y2) return;
        lv_area_t r = {x1, y1, x2, y2};
        lv_draw_rect(layer, &d, &r);
    };

    if (tpl == 1) {
        // 模板 1：深墨典藏内框（纯黑底 + 细白内嵌线框）
        fill_rect(ink, a.x1 + bw, a.y1 + bw, a.x2 - bw, a.y2 - bw);
        const lv_coord_t inset = bw + 7;
        if (cw > inset * 2 + 12 && ch > inset * 2 + 12) {
            fill_rect(paper, a.x1 + inset, a.y1 + inset, a.x2 - inset, a.y1 + inset);
            fill_rect(paper, a.x1 + inset, a.y2 - inset, a.x2 - inset, a.y2 - inset);
            fill_rect(paper, a.x1 + inset, a.y1 + inset, a.x1 + inset, a.y2 - inset);
            fill_rect(paper, a.x2 - inset, a.y1 + inset, a.x2 - inset, a.y2 - inset);
        }
    } else if (tpl == 2) {
        // 模板 2：Valet 11.2° 斜切撞色（上半深墨斜切，下半纸白）
        const int y_left = a.y1 + (ch * 58) / 100;
        const int y_right = a.y1 + (ch * 46) / 100;
        const int inner_w = std::max<int>(1, (a.x2 - bw) - (a.x1 + bw));
        for (int y = a.y1 + bw; y <= std::max(y_left, y_right); ++y) {
            int x_end = a.x2 - bw;
            if (y > y_right) {
                const int span = std::max(1, y_left - y_right);
                x_end = (a.x1 + bw) + inner_w * (y_left - y) / span;
                x_end = std::clamp<int>(x_end, a.x1 + bw, a.x2 - bw);
            }
            fill_rect(ink, a.x1 + bw, static_cast<lv_coord_t>(y), static_cast<lv_coord_t>(x_end), static_cast<lv_coord_t>(y));
        }
    } else if (tpl == 0) {
        // 模板 0：中式线装题签（左侧四针古籍装订线 + 右侧题签细框）
        const lv_coord_t sx = a.x1 + bw + 9;
        fill_rect(ink, sx, a.y1 + bw, sx + 1, a.y2 - bw);
        for (int k = 0; k < 4; ++k) {
            const lv_coord_t ny = a.y1 + bw + ((ch - 2 * bw) * (16 + k * 22)) / 100;
            fill_rect(ink, a.x1 + bw, ny, sx, ny + 1);
        }
        // 内部细装饰框
        const lv_coord_t bx1 = sx + 10;
        const lv_coord_t bx2 = a.x2 - bw - 10;
        const lv_coord_t by1 = a.y1 + bw + 12;
        const lv_coord_t by2 = a.y2 - bw - 12;
        if (bx2 > bx1 + 16 && by2 > by1 + 16) {
            fill_rect(ink, bx1, by1, bx2, by1);
            fill_rect(ink, bx1, by2, bx2, by2);
        }
    } else {
        // 模板 3：极简左书脊（左侧 5px 实心书脊 + 底部题记横线）
        const lv_coord_t spine_w = 5;
        fill_rect(ink, a.x1 + bw, a.y1 + bw, a.x1 + bw + spine_w - 1, a.y2 - bw);
        const lv_coord_t lx1 = a.x1 + bw + spine_w + 14;
        const lv_coord_t ly = a.y2 - bw - 26;
        if (a.x2 - bw - 14 > lx1 + 12) {
            fill_rect(ink, lx1, ly, a.x2 - bw - 14, ly);
        }
    }
}
}  // namespace

lv_obj_t* CreateCoverSlot(lv_obj_t* parent, const BookInfo& info, lv_coord_t w, lv_coord_t h,
                          RasterImage* cover_out, bool* need_embed_fill, bool directory) {
    if (need_embed_fill != nullptr) {
        *need_embed_fill = false;
    }
    lv_obj_t* host = lv_obj_create(parent);
    lv_obj_remove_style_all(host);
    lv_obj_set_size(host, w, h);
    const auto& shelf = Book_State().shelf;
    const bool reading_surface = shelf.reading_layout && lv_obj_get_screen(parent) == shelf.list_scr;
    const int tpl = directory ? 0 : static_cast<int>(CoverStyleHash(info.title.c_str()) & 3u);
    const bool dark_top = !directory && (tpl == 1 || tpl == 2);
    if (reading_surface) {
        ReadingSetSurface(host, directory ? ReadingSurface::FolderPreview : ReadingSurface::Standard);
        EpdSetContentRole(host, EpdContentRole::UiAntialias);
    } else {
        lv_obj_set_style_pad_all(host, kCoverFrameBorder, 0);
        lv_obj_set_style_bg_color(host, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(host, LV_OPA_COVER, 0);
        StyleBookCoverFrame(host);
        if (!directory && info.source != BookSource::kLocal) {
            SetBookCoverFrameSource(host, info.source);
        }
        if (!directory) {
            lv_obj_add_event_cb(host, OnCoverPlaceholderDraw, LV_EVENT_DRAW_MAIN,
                                reinterpret_cast<void*>(static_cast<intptr_t>(tpl)));
        }
    }
    lv_obj_clear_flag(host, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(host);

    if (cover_out != nullptr) {
        cover_out->Reset();
    }
    lv_obj_t* img = lv_image_create(host);
    EpdSetContentRole(img, EpdContentRole::Cover);
    lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* ph_lbl = lv_label_create(host);
    const lv_font_t* title_f = fontpack_lv_font_get(25, 2);
    if (!title_f) title_f = Book_ItemFont();
    const char* ph_text = directory
                              ? LangString_BOOK_FOLDER
                              : (!info.title.empty() ? info.title.c_str() : FormatLabel(info.format));
    lv_label_set_text(ph_lbl, ph_text);
    lv_obj_set_style_text_font(ph_lbl, directory ? Book_ListFont() : title_f, 0);
    lv_obj_set_style_text_color(ph_lbl, dark_top ? lv_color_white() : lv_color_black(), 0);
    if (directory) {
        lv_obj_set_width(ph_lbl, std::max<int>(1, w - 2 * (kCoverSpineInset + kCoverFrameBorder + 8)));
        lv_label_set_long_mode(ph_lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(ph_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(ph_lbl);
    } else {
        const lv_coord_t text_left = (tpl == 0) ? 20 : 14;
        // 右边给角标（微读/书库）留出位置：第一行字不钻到角标底下
        const lv_coord_t text_w = std::max<int>(24, w - 2 * kCoverFrameBorder - text_left - 36);
        lv_obj_set_width(ph_lbl, text_w);
        const lv_coord_t lh = (title_f && title_f->line_height > 0) ? title_f->line_height : 28;
        lv_obj_set_style_max_height(ph_lbl, lh * 2 + 4, 0);
        lv_label_set_long_mode(ph_lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(ph_lbl, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(ph_lbl, LV_ALIGN_TOP_LEFT, text_left, 18);
    }
    lv_obj_clear_flag(ph_lbl, LV_OBJ_FLAG_CLICKABLE);
    bool cached = false;
    if (!directory && cover_out) {
        cached = GetListThumbnail(info.path.c_str(), CoverFrameInner(w), CoverFrameInner(h), info.file_size, info.mtime,
                                  *cover_out);
        // 缓存里的空图 = 已确认这本书没有封面：保留画出来的占位封面（书名），不能当成一张空白封面
        if (cached && !cover_out->empty()) {
            lv_image_set_src(img, &cover_out->dsc);
            lv_obj_center(img);
            lv_obj_remove_flag(img, LV_OBJ_FLAG_HIDDEN);
            for (uint32_t i = 1; i < lv_obj_get_child_count(host); ++i) {
                lv_obj_t* ch = lv_obj_get_child(host, i);
                if (lv_obj_check_type(ch, &lv_label_class)) {
                    lv_obj_add_flag(ch, LV_OBJ_FLAG_HIDDEN);
                }
            }
        }
    }
    if (need_embed_fill) {
        *need_embed_fill = !directory && !cached && cover_out && !info.path.empty() &&
                           !ListThumbnailUnavailable(info.path.c_str(), info.file_size, info.mtime);
    }
    return host;
}

// 书架 / 最近阅读：封面 + 可选书名
lv_obj_t* CreateBookCoverCell(lv_obj_t* parent, const BookInfo& info, int index, lv_coord_t cell_w, lv_coord_t cover_h,
                              std::vector<std::unique_ptr<RasterImage>>& cover_store, bool long_press_delete,
                              lv_coord_t title_gap, bool show_title, bool directory) {
    auto& st = Book_State();
    lv_obj_t* cell = lv_obj_create(parent);
    lv_obj_remove_style_all(cell);
    lv_obj_set_width(cell, cell_w);
    lv_obj_set_height(cell, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(cell, show_title ? title_gap : 0, 0);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    Book_DisableScroll(cell);
    lv_obj_set_user_data(cell, reinterpret_cast<void*>(static_cast<intptr_t>(index)));
    HapticAttachClick(cell);
    lv_obj_add_event_cb(cell, directory ? OnShelfFolderClicked : OnBookRowClicked,
                        long_press_delete ? LV_EVENT_SHORT_CLICKED : LV_EVENT_CLICKED,
                        reinterpret_cast<void*>(static_cast<intptr_t>(index)));
    if (long_press_delete) {
        lv_obj_add_event_cb(cell, OnBookRowLongPressed, LV_EVENT_LONG_PRESSED,
                            reinterpret_cast<void*>(static_cast<intptr_t>(index)));
    }

    const bool reading = st.shelf.reading_layout;
    auto cover = std::make_unique<RasterImage>();
    bool need_embed_fill = false;
    lv_obj_t* host = CreateCoverSlot(cell, info, cell_w, cover_h, cover.get(), &need_embed_fill, directory);
    cover_store.push_back(std::move(cover));
    if (reading && directory) {
        EnqueueListCoverFill(info, cell_w, cover_h, host, nullptr);
    } else if (!directory &&
               (reading || need_embed_fill || st.shelf.back_root == BookUiState::NavRoot::kShelf)) {
        EnqueueListCoverFill(info, reading ? cell_w : CoverFrameInner(cell_w), reading ? cover_h : CoverFrameInner(cover_h),
                             host, cover_store.back().get());
    }

    // 书架上进度本来由后台核对后补；内存里已有的进度首帧就画上（后台核对同值不会再刷）
    const bool on_shelf = st.shelf.back_root == BookUiState::NavRoot::kShelf;
    const int pct_x10 = !directory && (on_shelf || BookReaderPrefsShowShelfProgress() != 0)
                            ? Book_CachedProgressX10OrZero(info.path.c_str())
                            : -1;
    if (pct_x10 > 0) {
        SetBookCoverFrameProgress(host, pct_x10);
    }

    if (reading) {
        lv_obj_set_style_layout(cell, LV_LAYOUT_NONE, 0);
        lv_obj_set_height(cell, cover_h + ReadingCoverCaptionHeight());
        lv_obj_set_style_radius(cell, ReadingX(9), 0);
        lv_obj_set_style_clip_corner(cell, true, 0);
        CreateReadingCoverCaption(cell, info.title, cell_w,
                                  directory ? -1 : Book_CachedProgressX10OrZero(info.path.c_str()), directory);
    } else if (show_title) {
        const lv_font_t* item_font = Book_ItemFont();
        lv_obj_t* title = lv_label_create(cell);
        lv_obj_set_width(title, cell_w);
        lv_obj_set_style_text_font(title, item_font, 0);
        lv_obj_set_style_text_color(title, UiColorForeground(), 0);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, 0);
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        const std::string clipped = ScreenEllipsizeText(info.title, item_font, cell_w);
        lv_label_set_text(title, clipped.c_str());
        lv_obj_clear_flag(title, LV_OBJ_FLAG_CLICKABLE);
    }
    if (long_press_delete) {
        const auto size = reading ? kShelfCheckSize : kShelfCoverCheckSize;
        auto* check = ScreenCreateSelectionCheckbox(cell, size, Book_ItemFont(), false);
        lv_obj_set_style_border_width(check, 2, 0);
        lv_obj_set_style_radius(check, LV_RADIUS_CIRCLE, 0);
        lv_obj_add_flag(check, LV_OBJ_FLAG_FLOATING);
        lv_obj_add_flag(check, LV_OBJ_FLAG_HIDDEN);
        if (reading) {
            lv_obj_align(check, LV_ALIGN_TOP_RIGHT, -ReadingX(7), ReadingY(7));
        } else {
            lv_obj_set_pos(check, cell_w - kShelfCoverCheckSize / 2, 0);
        }
    }

    return cell;
}
