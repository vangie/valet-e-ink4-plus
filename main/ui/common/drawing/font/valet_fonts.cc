// 由 tools/generate_valet_fonts.py 生成；源字体 tools/ttf-fonts/MiSans
#include "valet_fonts.h"
#include <cstring>
#include <esp_log.h>
#include <esp_rom_crc.h>
#include "ui/common/drawing/font/fontpack_lvgl.h"

namespace {
bool Unbound(const lv_font_t*, lv_font_glyph_dsc_t*, uint32_t, uint32_t);
}

static const lv_font_fmt_txt_glyph_dsc_t kValetClockFont_glyphs[] = {
{.bitmap_index=0,.adv_w=0,.box_w=0,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=1456,.box_w=91,.box_h=110,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=845,.adv_w=992,.box_w=62,.box_h=106,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1117,.adv_w=1328,.box_w=83,.box_h=108,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1799,.adv_w=1360,.box_w=85,.box_h=108,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=2504,.adv_w=1376,.box_w=86,.box_h=106,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3034,.adv_w=1360,.box_w=85,.box_h=108,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3707,.adv_w=1376,.box_w=86,.box_h=108,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4523,.adv_w=1232,.box_w=77,.box_h=106,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=5105,.adv_w=1456,.box_w=91,.box_h=110,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6056,.adv_w=1392,.box_w=87,.box_h=108,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=6869,.adv_w=592,.box_w=37,.box_h=78,.ofs_x=0,.ofs_y=-1}
};
static const uint16_t kValetClockFont_unicode[] = {0,1,2,3,4,5,6,7,8,9,10};
static const lv_font_fmt_txt_cmap_t kValetClockFont_cmap[] = {{
.range_start=48,.range_length=11,.glyph_id_start=1,.unicode_list=kValetClockFont_unicode,
.glyph_id_ofs_list=nullptr,.list_length=11,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};
// 字形图在资源分区里，ValetFontsBind() 开机时填上
static lv_font_fmt_txt_dsc_t kValetClockFont_dsc = {
.glyph_bitmap=nullptr,.glyph_dsc=kValetClockFont_glyphs,.cmaps=kValetClockFont_cmap,
.kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=2,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};
lv_font_t kValetClockFont = {
.get_glyph_dsc=Unbound,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
.line_height=110,.base_line=3,.subpx=LV_FONT_SUBPX_NONE,
.underline_position=-1,.underline_thickness=1,.dsc=&kValetClockFont_dsc,
.fallback=nullptr,.user_data=nullptr};
static const lv_font_fmt_txt_glyph_dsc_t kValetTitleFont_glyphs[] = {
{.bitmap_index=0,.adv_w=0,.box_w=0,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=192,.box_w=12,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=128,.box_w=8,.box_h=35,.ofs_x=0,.ofs_y=0},
{.bitmap_index=27,.adv_w=400,.box_w=25,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=130,.adv_w=336,.box_w=21,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=230,.adv_w=448,.box_w=28,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=392,.adv_w=464,.box_w=29,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=537,.adv_w=480,.box_w=30,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=691,.adv_w=176,.box_w=11,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=709,.adv_w=576,.box_w=36,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=860,.adv_w=480,.box_w=30,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=979,.adv_w=416,.box_w=26,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1071,.adv_w=416,.box_w=26,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1196,.adv_w=656,.box_w=41,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1444,.adv_w=352,.box_w=22,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1546,.adv_w=400,.box_w=25,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1658,.adv_w=352,.box_w=22,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1750,.adv_w=400,.box_w=25,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1864,.adv_w=368,.box_w=23,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1968,.adv_w=240,.box_w=15,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2023,.adv_w=400,.box_w=25,.box_h=33,.ofs_x=0,.ofs_y=-10},
{.bitmap_index=2172,.adv_w=384,.box_w=24,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2242,.adv_w=176,.box_w=11,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2273,.adv_w=352,.box_w=22,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2380,.adv_w=176,.box_w=11,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2405,.adv_w=576,.box_w=36,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2501,.adv_w=384,.box_w=24,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2565,.adv_w=384,.box_w=24,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2670,.adv_w=400,.box_w=25,.box_h=32,.ofs_x=0,.ofs_y=-9},
{.bitmap_index=2788,.adv_w=256,.box_w=16,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2834,.adv_w=320,.box_w=20,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2933,.adv_w=256,.box_w=16,.box_h=30,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2987,.adv_w=384,.box_w=24,.box_h=23,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3046,.adv_w=528,.box_w=35,.box_h=23,.ofs_x=-1,.ofs_y=-1},
{.bitmap_index=3214,.adv_w=352,.box_w=24,.box_h=31,.ofs_x=-1,.ofs_y=-9},
{.bitmap_index=3358,.adv_w=640,.box_w=40,.box_h=19,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3394,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3476,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3603,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3851,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4001,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4125,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4358,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=4583,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4846,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=5023,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5180,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=5356,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5517,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5714,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=5910,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6053,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6272,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6454,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6635,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6876,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7030,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7270,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7527,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7679,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7815,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8057,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8254,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8337,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=8498,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8721,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8939,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9139,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9406,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9688,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9919,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=10182,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=10352,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=10504,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=10643,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=10780,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=10966,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11178,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11359,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11621,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11887,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=12107,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=12266,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=12455,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=12701,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=12882,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=13128,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13365,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13598,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13846,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14062,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14271,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14466,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14591,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14779,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14942,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=15110,.adv_w=640,.box_w=40,.box_h=32,.ofs_x=0,.ofs_y=-1}
};
static const uint16_t kValetTitleFont_unicode[] = {0,7,20,31,33,35,39,41,45,46,48,50,55,65,66,67,68,69,70,71,72,73,75,76,77,78,79,80,82,83,84,85,87,89,19936,19946,19950,20008,20038,20128,20163,20224,20288,20808,21120,21129,21301,21798,22689,22736,22759,23418,24179,24180,24183,24787,25073,25131,25139,25477,25520,26053,26142,26437,26518,27567,27777,28123,28133,28272,29241,29670,29960,29973,30308,30496,31002,32408,32444,32561,32590,33981,35742,35773,35803,36723,36792,36793,36798,36858,37064,38350,38373,38867,38997,65279};
static const lv_font_fmt_txt_cmap_t kValetTitleFont_cmap[] = {{
.range_start=32,.range_length=65280,.glyph_id_start=1,.unicode_list=kValetTitleFont_unicode,
.glyph_id_ofs_list=nullptr,.list_length=96,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};
// 字形图在资源分区里，ValetFontsBind() 开机时填上
static lv_font_fmt_txt_dsc_t kValetTitleFont_dsc = {
.glyph_bitmap=nullptr,.glyph_dsc=kValetTitleFont_glyphs,.cmaps=kValetTitleFont_cmap,
.kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=2,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};
lv_font_t kValetTitleFont = {
.get_glyph_dsc=Unbound,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
.line_height=45,.base_line=10,.subpx=LV_FONT_SUBPX_NONE,
.underline_position=-1,.underline_thickness=1,.dsc=&kValetTitleFont_dsc,
.fallback=nullptr,.user_data=nullptr};
static const lv_font_fmt_txt_glyph_dsc_t kValetDateFont_glyphs[] = {
{.bitmap_index=0,.adv_w=0,.box_w=0,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=160,.box_w=10,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=144,.box_w=9,.box_h=10,.ofs_x=0,.ofs_y=-6},
{.bitmap_index=18,.adv_w=352,.box_w=22,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=123,.adv_w=224,.box_w=14,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=153,.adv_w=304,.box_w=19,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=254,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=357,.adv_w=320,.box_w=20,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=445,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=532,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=643,.adv_w=288,.box_w=18,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=741,.adv_w=336,.box_w=21,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=862,.adv_w=320,.box_w=20,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=972,.adv_w=368,.box_w=23,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1094,.adv_w=400,.box_w=25,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1185,.adv_w=304,.box_w=19,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1222,.adv_w=256,.box_w=16,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1261,.adv_w=480,.box_w=30,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1381,.adv_w=400,.box_w=25,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1478,.adv_w=416,.box_w=26,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1614,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1729,.adv_w=336,.box_w=21,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1763,.adv_w=528,.box_w=33,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=1941,.adv_w=288,.box_w=18,.box_h=20,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2016,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2100,.adv_w=288,.box_w=18,.box_h=20,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2173,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2259,.adv_w=304,.box_w=19,.box_h=20,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2340,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-8},
{.bitmap_index=2446,.adv_w=320,.box_w=20,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=2494,.adv_w=128,.box_w=8,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=2513,.adv_w=144,.box_w=9,.box_h=27,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2532,.adv_w=480,.box_w=30,.box_h=19,.ofs_x=0,.ofs_y=0},
{.bitmap_index=2596,.adv_w=320,.box_w=20,.box_h=19,.ofs_x=0,.ofs_y=0},
{.bitmap_index=2637,.adv_w=304,.box_w=19,.box_h=20,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2712,.adv_w=320,.box_w=20,.box_h=27,.ofs_x=0,.ofs_y=-8},
{.bitmap_index=2800,.adv_w=208,.box_w=13,.box_h=19,.ofs_x=0,.ofs_y=0},
{.bitmap_index=2827,.adv_w=256,.box_w=16,.box_h=20,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2901,.adv_w=192,.box_w=12,.box_h=25,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2938,.adv_w=320,.box_w=20,.box_h=20,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2982,.adv_w=272,.box_w=18,.box_h=19,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3058,.adv_w=272,.box_w=18,.box_h=27,.ofs_x=0,.ofs_y=-8},
{.bitmap_index=3165,.adv_w=272,.box_w=17,.box_h=15,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3184,.adv_w=544,.box_w=34,.box_h=16,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3214,.adv_w=544,.box_w=34,.box_h=29,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=3283,.adv_w=544,.box_w=34,.box_h=30,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3389,.adv_w=544,.box_w=34,.box_h=26,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3450,.adv_w=544,.box_w=34,.box_h=28,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3547,.adv_w=544,.box_w=34,.box_h=29,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=3675,.adv_w=544,.box_w=34,.box_h=28,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3806,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3926,.adv_w=544,.box_w=34,.box_h=25,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3973,.adv_w=544,.box_w=34,.box_h=28,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=4076,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4290,.adv_w=544,.box_w=34,.box_h=31,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=4444,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4608,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=4807,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4989,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5055,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5159,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5266,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5407,.adv_w=544,.box_w=34,.box_h=31,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5538,.adv_w=544,.box_w=34,.box_h=30,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5647,.adv_w=544,.box_w=34,.box_h=29,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=5736,.adv_w=544,.box_w=34,.box_h=29,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=5845,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6008,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6204,.adv_w=544,.box_w=34,.box_h=29,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=6290,.adv_w=544,.box_w=34,.box_h=28,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=6373,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6490,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6661,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6741,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6924,.adv_w=544,.box_w=34,.box_h=33,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7114,.adv_w=544,.box_w=34,.box_h=30,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7187,.adv_w=544,.box_w=34,.box_h=31,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7306,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7454,.adv_w=544,.box_w=34,.box_h=28,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=7528,.adv_w=544,.box_w=34,.box_h=30,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7608,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7709,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7926,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8082,.adv_w=544,.box_w=34,.box_h=32,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8213,.adv_w=544,.box_w=34,.box_h=30,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8366,.adv_w=544,.box_w=34,.box_h=30,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=8498,.adv_w=544,.box_w=34,.box_h=31,.ofs_x=0,.ofs_y=-2}
};
static const uint16_t kValetDateFont_unicode[] = {0,12,16,17,18,19,20,21,22,23,24,25,33,36,38,42,45,46,47,51,52,55,65,66,67,68,69,71,72,73,76,77,78,79,80,82,83,84,85,86,89,151,19936,19937,19939,19945,19953,19961,20025,20029,20076,20084,20101,20811,20813,20876,20989,21281,21285,21288,21327,21576,22203,22732,23344,23461,23474,24017,24019,24148,24186,24287,25066,25068,26053,26344,26378,27459,29970,29971,30296,33066,36731,36752,37161,38352};
static const lv_font_fmt_txt_cmap_t kValetDateFont_cmap[] = {{
.range_start=32,.range_length=38353,.glyph_id_start=1,.unicode_list=kValetDateFont_unicode,
.glyph_id_ofs_list=nullptr,.list_length=86,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};
// 字形图在资源分区里，ValetFontsBind() 开机时填上
static lv_font_fmt_txt_dsc_t kValetDateFont_dsc = {
.glyph_bitmap=nullptr,.glyph_dsc=kValetDateFont_glyphs,.cmaps=kValetDateFont_cmap,
.kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=2,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};
lv_font_t kValetDateFont = {
.get_glyph_dsc=Unbound,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
.line_height=38,.base_line=8,.subpx=LV_FONT_SUBPX_NONE,
.underline_position=-1,.underline_thickness=1,.dsc=&kValetDateFont_dsc,
.fallback=nullptr,.user_data=nullptr};
static const lv_font_fmt_txt_glyph_dsc_t kValetHeroFont_glyphs[] = {
{.bitmap_index=0,.adv_w=0,.box_w=0,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=800,.box_w=50,.box_h=48,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=235,.adv_w=800,.box_w=50,.box_h=47,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=564,.adv_w=800,.box_w=50,.box_h=47,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=898,.adv_w=800,.box_w=50,.box_h=45,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=1062,.adv_w=800,.box_w=50,.box_h=47,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=1228,.adv_w=800,.box_w=50,.box_h=17,.ofs_x=0,.ofs_y=-10}
};
static const uint16_t kValetHeroFont_unicode[] = {0,5050,5206,10149,18079,44989};
static const lv_font_fmt_txt_cmap_t kValetHeroFont_cmap[] = {{
.range_start=20303,.range_length=44990,.glyph_id_start=1,.unicode_list=kValetHeroFont_unicode,
.glyph_id_ofs_list=nullptr,.list_length=6,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};
// 字形图在资源分区里，ValetFontsBind() 开机时填上
static lv_font_fmt_txt_dsc_t kValetHeroFont_dsc = {
.glyph_bitmap=nullptr,.glyph_dsc=kValetHeroFont_glyphs,.cmaps=kValetHeroFont_cmap,
.kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=2,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};
lv_font_t kValetHeroFont = {
.get_glyph_dsc=Unbound,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
.line_height=54,.base_line=10,.subpx=LV_FONT_SUBPX_NONE,
.underline_position=-1,.underline_thickness=1,.dsc=&kValetHeroFont_dsc,
.fallback=nullptr,.user_data=nullptr};
static const lv_font_fmt_txt_glyph_dsc_t kValetDialFont_glyphs[] = {
{.bitmap_index=0,.adv_w=0,.box_w=0,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=208,.box_w=13,.box_h=0,.ofs_x=0,.ofs_y=0},
{.bitmap_index=0,.adv_w=512,.box_w=32,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=149,.adv_w=320,.box_w=20,.box_h=33,.ofs_x=0,.ofs_y=0},
{.bitmap_index=221,.adv_w=448,.box_w=28,.box_h=27,.ofs_x=0,.ofs_y=0},
{.bitmap_index=267,.adv_w=464,.box_w=29,.box_h=35,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=430,.adv_w=320,.box_w=20,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=484,.adv_w=416,.box_w=26,.box_h=35,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=630,.adv_w=432,.box_w=27,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=779,.adv_w=432,.box_w=27,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=899,.adv_w=432,.box_w=27,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1027,.adv_w=432,.box_w=27,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1190,.adv_w=384,.box_w=24,.box_h=34,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1324,.adv_w=464,.box_w=29,.box_h=35,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1514,.adv_w=432,.box_w=27,.box_h=35,.ofs_x=0,.ofs_y=-1}
};
static const uint16_t kValetDialFont_unicode[] = {0,3,10,11,16,17,18,19,20,21,22,23,24,25};
static const lv_font_fmt_txt_cmap_t kValetDialFont_cmap[] = {{
.range_start=32,.range_length=26,.glyph_id_start=1,.unicode_list=kValetDialFont_unicode,
.glyph_id_ofs_list=nullptr,.list_length=14,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};
// 字形图在资源分区里，ValetFontsBind() 开机时填上
static lv_font_fmt_txt_dsc_t kValetDialFont_dsc = {
.glyph_bitmap=nullptr,.glyph_dsc=kValetDialFont_glyphs,.cmaps=kValetDialFont_cmap,
.kern_dsc=nullptr,.kern_scale=0,.cmap_num=1,.bpp=2,.kern_classes=0,.bitmap_format=LV_FONT_FMT_TXT_COMPRESSED};
lv_font_t kValetDialFont = {
.get_glyph_dsc=Unbound,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
.line_height=35,.base_line=1,.subpx=LV_FONT_SUBPX_NONE,
.underline_position=-1,.underline_thickness=1,.dsc=&kValetDialFont_dsc,
.fallback=nullptr,.user_data=nullptr};

// ── 开机时把字库指向资源分区里的字形图
namespace {
struct Slot { lv_font_t* font; lv_font_fmt_txt_dsc_t* dsc; uint32_t size; uint32_t crc; };
constexpr Slot kSlots[] = {
    {&kValetClockFont, &kValetClockFont_dsc, 6990, 0x1ca9ddceu},
    {&kValetTitleFont, &kValetTitleFont_dsc, 15231, 0x869ddadau},
    {&kValetDateFont, &kValetDateFont_dsc, 8615, 0x9935f824u},
    {&kValetHeroFont, &kValetHeroFont_dsc, 1284, 0x087c0dc8u},
    {&kValetDialFont, &kValetDialFont_dsc, 1681, 0x1465c177u}
};
constexpr char kFile[] = "valet_fonts.vfnt";
constexpr uint16_t kVersion = 1;
uint32_t U32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
// 还没绑上（或绑不上）时：本字库一个字也没有，LVGL 去问 fallback（界面字库）
bool Unbound(const lv_font_t*, lv_font_glyph_dsc_t*, uint32_t, uint32_t) { return false; }

bool Check(const uint8_t* blob, size_t size) {
    constexpr size_t kCount = sizeof(kSlots) / sizeof(kSlots[0]);
    if (!blob || size < 8 + kCount * 12 || std::memcmp(blob, "VFNT", 4) != 0) return false;
    uint16_t version, count;
    std::memcpy(&version, blob + 4, 2);
    std::memcpy(&count, blob + 6, 2);
    if (version != kVersion || count != kCount) return false;
    for (size_t i = 0; i < kCount; ++i) {
        const uint8_t* e = blob + 8 + i * 12;
        const uint32_t off = U32(e), len = U32(e + 4), crc = U32(e + 8);
        if (len != kSlots[i].size || crc != kSlots[i].crc || off > size || len > size - off) return false;
        if (esp_rom_crc32_le(0, blob + off, len) != crc) return false;
    }
    return true;
}
}  // namespace

bool ValetFontsBind(mmap_assets_handle_t assets) {
    const uint8_t* blob = nullptr;
    size_t size = 0;
    for (int i = 0, n = assets ? mmap_assets_get_stored_files(assets) : 0; i < n; ++i) {
        const char* name = mmap_assets_get_name(assets, i);
        if (name && std::strcmp(name, kFile) == 0) {
            blob = mmap_assets_get_mem(assets, i);
            size = static_cast<size_t>(mmap_assets_get_size(assets, i));
            break;
        }
    }
    const bool ok = Check(blob, size);
    for (size_t i = 0; i < sizeof(kSlots) / sizeof(kSlots[0]); ++i) {
        if (ok) {
            kSlots[i].dsc->glyph_bitmap = blob + U32(blob + 8 + i * 12);
            kSlots[i].font->get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt;
        } else {
            kSlots[i].font->fallback = fontpack_lv_font_get(30, 4);
        }
    }
    if (ok) ESP_LOGI("ValetFonts", "operation=bind result=ok bytes=%u", unsigned(size));
    else ESP_LOGE("ValetFonts", "operation=bind result=%s; using the UI font", blob ? "mismatch" : "missing");
    return ok;
}
