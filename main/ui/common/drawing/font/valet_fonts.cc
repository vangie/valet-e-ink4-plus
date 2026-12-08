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
{.bitmap_index=27,.adv_w=336,.box_w=21,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=127,.adv_w=448,.box_w=28,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=289,.adv_w=464,.box_w=29,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=434,.adv_w=176,.box_w=11,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=452,.adv_w=576,.box_w=36,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=603,.adv_w=480,.box_w=30,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=722,.adv_w=416,.box_w=26,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=814,.adv_w=416,.box_w=26,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=939,.adv_w=656,.box_w=41,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1187,.adv_w=352,.box_w=22,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1289,.adv_w=400,.box_w=25,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1401,.adv_w=352,.box_w=22,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1493,.adv_w=400,.box_w=25,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1607,.adv_w=368,.box_w=23,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1711,.adv_w=240,.box_w=15,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1766,.adv_w=400,.box_w=25,.box_h=33,.ofs_x=0,.ofs_y=-10},
{.bitmap_index=1915,.adv_w=384,.box_w=24,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=1985,.adv_w=176,.box_w=11,.box_h=32,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2016,.adv_w=352,.box_w=22,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2123,.adv_w=176,.box_w=11,.box_h=31,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2148,.adv_w=576,.box_w=36,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2244,.adv_w=384,.box_w=24,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2308,.adv_w=384,.box_w=24,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2413,.adv_w=400,.box_w=25,.box_h=32,.ofs_x=0,.ofs_y=-9},
{.bitmap_index=2531,.adv_w=256,.box_w=16,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2577,.adv_w=320,.box_w=20,.box_h=24,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2676,.adv_w=256,.box_w=16,.box_h=30,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2730,.adv_w=384,.box_w=24,.box_h=23,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=2789,.adv_w=528,.box_w=35,.box_h=23,.ofs_x=-1,.ofs_y=-1},
{.bitmap_index=2957,.adv_w=352,.box_w=24,.box_h=31,.ofs_x=-1,.ofs_y=-9},
{.bitmap_index=3101,.adv_w=640,.box_w=40,.box_h=19,.ofs_x=0,.ofs_y=0},
{.bitmap_index=3137,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-1},
{.bitmap_index=3219,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3346,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3594,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3744,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=3868,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4101,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=4326,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4589,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=4766,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=4923,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=5099,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5260,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=5457,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=5653,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=5796,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6015,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6197,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6378,.adv_w=640,.box_w=40,.box_h=39,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=6619,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=6773,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7013,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7270,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7422,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7558,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7800,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=7997,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8080,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=8241,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8464,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8682,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=8882,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9149,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9431,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=9662,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=9925,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=10095,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=10247,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=10386,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=10523,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=10709,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=10921,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11102,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11364,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11630,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=11850,.adv_w=640,.box_w=40,.box_h=35,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=12009,.adv_w=640,.box_w=40,.box_h=36,.ofs_x=0,.ofs_y=-2},
{.bitmap_index=12198,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=12444,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=12625,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=12871,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13108,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13341,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13589,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=13805,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14014,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14209,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14334,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14522,.adv_w=640,.box_w=40,.box_h=38,.ofs_x=0,.ofs_y=-3},
{.bitmap_index=14685,.adv_w=640,.box_w=40,.box_h=37,.ofs_x=0,.ofs_y=-4},
{.bitmap_index=14853,.adv_w=640,.box_w=40,.box_h=32,.ofs_x=0,.ofs_y=-1}
};
static const uint16_t kValetTitleFont_unicode[] = {0,7,31,33,35,41,45,46,48,50,55,65,66,67,68,69,70,71,72,73,75,76,77,78,79,80,82,83,84,85,87,89,19936,19946,19950,20008,20038,20128,20163,20224,20288,20808,21120,21129,21301,21798,22689,22736,22759,23418,24179,24180,24183,24787,25073,25131,25139,25477,25520,26053,26142,26437,26518,27567,27777,28123,28133,28272,29241,29670,29960,29973,30308,30496,31002,32408,32444,32561,32590,33981,35742,35773,35803,36723,36792,36793,36798,36858,37064,38350,38373,38867,38997,65279};
static const lv_font_fmt_txt_cmap_t kValetTitleFont_cmap[] = {{
.range_start=32,.range_length=65280,.glyph_id_start=1,.unicode_list=kValetTitleFont_unicode,
.glyph_id_ofs_list=nullptr,.list_length=94,.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};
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
    {&kValetTitleFont, &kValetTitleFont_dsc, 14974, 0x72c10fadu},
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
