#include <new>
#include <utility>
#include "mcp_tools.h"
#include "sysmgmt/tasks/task_executor.h"
#include "infra/protocols/mcp/mcp_server.h"
#include "boards/common/board/board.h"
#include "boards/common/audio/audio_codec.h"
#include "boards/common/camera/camera.h"
#include "boards/common/display/backlight.h"
#include "business/conversation/vision/camera_vision.h"
#include <esp_log.h>
#include "valet_reading_context.h"

static const char* TAG = "McpTools";

static CameraVision s_vision;

void InitializeDeviceMcpTools(Board& board, const McpToolActions& actions,
                              std::function<void(const std::string&)> send) {
    auto& server = McpServer::GetInstance();
    auto& vision = s_vision;
    server.Configure({std::move(send),
                      [](std::function<void()> task) { return TaskExecutor::Schedule(std::move(task)); },
                      [](const std::string& url, const std::string& token) { s_vision.Configure(url, token); }});
    server.AddTool("self.get_device_status",
                   "Get the current device status, including audio, screen, battery and network.\n"
                   "查询当前设备状态，包括音频、屏幕、电池和网络。",
                   PropertyList(), [&board](const PropertyList&) -> ReturnValue {
                       std::string status = board.GetDeviceStatusJson();
                       if (status.empty()) {
                           throw std::bad_alloc();
                       }
                       return status;
                   });

    server.AddTool("self.audio_speaker.set_volume",
                   "Set speaker volume. Query device status first if the current volume is unknown.\n"
                   "设置扬声器音量；当前音量未知时先查询设备状态。",
                   PropertyList({Property("volume", kPropertyTypeInteger, 0, 100)}),
                   [&board](const PropertyList& properties) -> ReturnValue {
                       auto* codec = board.GetAudioCodec();
                       if (codec == nullptr) {
                           return false;
                       }
                       codec->SetOutputVolume(properties["volume"].value<int>());
                       return true;
                   });

    if (auto* backlight = board.GetBacklight()) {
        server.AddTool("self.screen.set_brightness", "Set screen brightness.\n设置屏幕亮度。",
                       PropertyList({Property("brightness", kPropertyTypeInteger, 0, 100)}),
                       [backlight](const PropertyList& properties) -> ReturnValue {
                           backlight->SetBrightness(static_cast<uint8_t>(properties["brightness"].value<int>()), true);
                           return true;
                       });
    }

    if (auto* camera = board.GetCamera()) {
        server.AddTool("self.camera.take_photo",
                       "Take a photo and explain it when asked to see or identify something.\n"
                       "拍照并识别画面，适用于查看或辨认眼前事物。",
                       PropertyList({Property("question", kPropertyTypeString)}),
                       [camera, &vision](const PropertyList& properties) -> ReturnValue {
                           return vision.TakePhoto(*camera, properties["question"].value<std::string>());
                       });
    }

    // 官方云（百问）问书里的事：服务器需要时来取正在读的这一页和选中的字（2026-11-24 实测百问会调）
    const std::string page_base_desc =
        "Returns the text of the book page the user is reading right now, plus the words the user selected on it (if any). "
        "Call this first whenever the user asks about \"this page\", \"this sentence\", \"this word\" or the book they are reading.\n"
        "返回用户正在读的这一页书的正文（含前后跨页补全段落），以及用户在这一页上选中的字。用户问「这一页」「这句」「这个词」或正在读的书时，先调用它。";
    auto* page_tool = new McpTool("self.reader.get_current_page",
        page_base_desc,
        PropertyList(),
        [](const PropertyList&) -> ReturnValue {
            const auto selected = valet::SelectedReadingContext();
            const auto latest = valet::LatestReadingPage();
            const auto& page = (selected.Valid() && (!latest.Valid() || (selected.book_id == latest.book_id && selected.page == latest.page)))
                ? selected : latest;
            const auto quote = valet::CurrentReadingQuote();
            ESP_LOGI(TAG, "self.reader.get_current_page: page %d, %u bytes (expanded=%d)",
                     page.page, unsigned(page.text.size()), page.expanded ? 1 : 0);
            if (!page.Valid()) return std::string("用户现在没有打开书。The user has no book open.");
            std::string out = "《" + page.title + "》" + page.chapter + "，第 " + std::to_string(page.page) + " 页：\n" + page.text;
            if (quote.Valid()) {
                out += "\n\n用户选中了：「" + quote.text + "」";
                if (!quote.sentence.empty() && quote.sentence != quote.text) out += "，所在句子：「" + quote.sentence + "」";
            }
            return out;
        });
    page_tool->set_dynamic_description([page_base_desc]() {
        const auto selected = valet::SelectedReadingContext();
        if (!selected.Valid()) return page_base_desc;
        const auto clip = [](const std::string& s, size_t max) {
            if (s.size() <= max) return s;
            while (max && (static_cast<unsigned char>(s[max]) & 0xc0) == 0x80) --max;
            return s.substr(0, max) + "…";
        };
        const auto quote = valet::CurrentReadingQuote();
        std::string desc = page_base_desc + "\n【重要：用户当前正在书页内提问】当前正在读《" + clip(selected.title, 120) +
                           "》" + clip(selected.chapter, 120) + "，第 " + std::to_string(selected.page) + " 页";
        if (quote.Valid()) {
            desc += "；并且用户在这一页上选中了：「" + clip(quote.text, 240) + "」";
            if (!quote.sentence.empty() && quote.sentence != quote.text)
                desc += "（所在句子：「" + clip(quote.sentence, 360) + "」）";
        }
        desc += "。\n【当前页正文上下文】：\n" + clip(selected.text, 2400) +
                "\n（用户在阅读时的任何提问、解释请求或追问都基于以上书页正文与选中文字；若用户翻了页可再次调用此工具更新，若需查全书其他章节请调用 self.reader.search_book / self.reader.read_book。）";
        return desc;
    });
    server.AddTool(page_tool);

    server.AddTool("self.reader.search_book",
        "Search the currently open book for a keyword or phrase and return matching paragraph excerpts with position tags (like c15.p32).\n"
        "在当前打开的整本书（或已读部分）中搜索关键词，返回命中段落摘录和位置编号（如 c15.p32）。当当前页不足以回答书中前后文人物、情节问题时调用。",
        PropertyList({
            Property("query", kPropertyTypeString),
            Property("scope", kPropertyTypeString, std::string("all")),
            Property("fromChapter", kPropertyTypeInteger, 0, 0, 5000),
            Property("limit", kPropertyTypeInteger, 5, 1, 8),
        }),
        [](const PropertyList&) -> ReturnValue { return true; });

    server.AddTool("self.reader.read_book",
        "Read paragraphs around a specific position (like \"c15.p32\" from search_book, or \"current\" for the current page's chapter) in the open book.\n"
        "按位置编号（如 search_book 返回的 \"c15.p32\"，或 \"current\"）读取当前打开书籍中该处前后的连续段落原文。",
        PropertyList({
            Property("at", kPropertyTypeString, std::string("current")),
            Property("before", kPropertyTypeInteger, 2, 0, 10),
            Property("after", kPropertyTypeInteger, 12, 0, 25),
        }),
        [](const PropertyList&) -> ReturnValue { return true; });

    server.AddUserOnlyTool("self.get_system_info", "Get system information.\n获取系统信息。", PropertyList(),
                           [&board](const PropertyList&) -> ReturnValue {
                               std::string info = board.GetSystemInfoJson();
                               if (info.empty()) {
                                   throw std::bad_alloc();
                               }
                               return info;
                           });

    if (actions.reboot) {
        server.AddUserOnlyTool("self.reboot", "Reboot the system.\n重启设备。", PropertyList(),
                               [request = actions.reboot](const PropertyList&) -> ReturnValue { return request(); });
    }

    if (actions.upgrade) {
        server.AddUserOnlyTool("self.upgrade_firmware",
                               "Download and install firmware, then reboot.\n下载并安装固件，完成后重启。",
                               PropertyList({Property("url", kPropertyTypeString)}),
                               [request = actions.upgrade](const PropertyList& properties) -> ReturnValue {
                                   return request(properties["url"].value<std::string>());
                               });
    }
}
