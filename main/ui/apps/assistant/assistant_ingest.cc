#include "business/conversation/conversation_presentation.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"

// assistant_ingest.cc — split from assistant_screen.cc
#include <cstring>
#include <new>
#include <string>
#include <cJSON.h>
#include <esp_log.h>
#include "ui/apps/assistant/assistant_ingest.h"
#include "ui/apps/assistant/assistant_flow.h"
#include "ui/apps/assistant/assistant_screen.h"
#include "ui/apps/assistant/assistant_screen_priv.h"
#include "boards/common/board/board.h"
#include "business/conversation/assistant_chat_store.h"
#include "business/conversation/chat_cloud.h"
#include "ui/common/drawing/display.h"
#include "sysmgmt/tasks/task_executor.h"

bool ParseBold(const cJSON* comp) {
    const cJSON* weight = cJSON_GetObjectItemCaseSensitive(comp, "weight");
    if (cJSON_IsString(weight) && weight->valuestring) {
        if (std::strcmp(weight->valuestring, "bold") == 0 || std::strcmp(weight->valuestring, "700") == 0) {
            return true;
        }
    }
    return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(comp, "bold"));
}

cJSON* FindComponentById(cJSON* comps, const char* id) {
    if (!cJSON_IsArray(comps) || id == nullptr) {
        return nullptr;
    }
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, comps) {
        if (!cJSON_IsObject(item)) {
            continue;
        }
        const cJSON* id_j = cJSON_GetObjectItemCaseSensitive(item, "id");
        if (cJSON_IsString(id_j) && id_j->valuestring && std::strcmp(id_j->valuestring, id) == 0) {
            return const_cast<cJSON*>(item);
        }
    }
    return nullptr;
}

bool ParseAlignCenter(const cJSON* comp) {
    const cJSON* align = cJSON_GetObjectItemCaseSensitive(comp, "align");
    return cJSON_IsString(align) && align->valuestring && std::strcmp(align->valuestring, "center") == 0;
}

template <typename S>
bool EndsWith(const S& text, const char* tail) {
    const size_t n = std::strlen(tail);
    return text.size() >= n && std::memcmp(text.data() + text.size() - n, tail, n) == 0;
}

void WalkToFlow(cJSON* comps, cJSON* comp, FlowList& out, bool parent_center = false) {
    if (!cJSON_IsObject(comp)) {
        return;
    }
    const cJSON* type_j = cJSON_GetObjectItemCaseSensitive(comp, "component");
    if (!cJSON_IsString(type_j) || type_j->valuestring == nullptr) {
        return;
    }
    const char* type = type_j->valuestring;

    if (std::strcmp(type, "Column") == 0 || std::strcmp(type, "Row") == 0) {
        const bool center = parent_center || ParseAlignCenter(comp);
        const cJSON* children = cJSON_GetObjectItemCaseSensitive(comp, "children");
        if (cJSON_IsArray(children)) {
            const cJSON* cid = nullptr;
            cJSON_ArrayForEach(cid, children) {
                if (cJSON_IsString(cid) && cid->valuestring) {
                    WalkToFlow(comps, FindComponentById(comps, cid->valuestring), out, center);
                }
            }
        }
        const cJSON* child_one = cJSON_GetObjectItemCaseSensitive(comp, "child");
        if (cJSON_IsString(child_one) && child_one->valuestring) {
            WalkToFlow(comps, FindComponentById(comps, child_one->valuestring), out, center);
        }
        return;
    }

    if (std::strcmp(type, "Card") == 0) {
        FlowItem begin;
        begin.kind = FlowKind::CardBegin;
        out.push_back(std::move(begin));
        const cJSON* children = cJSON_GetObjectItemCaseSensitive(comp, "children");
        if (cJSON_IsArray(children)) {
            const cJSON* cid = nullptr;
            cJSON_ArrayForEach(cid, children) {
                if (cJSON_IsString(cid) && cid->valuestring) {
                    WalkToFlow(comps, FindComponentById(comps, cid->valuestring), out, parent_center);
                }
            }
        }
        const cJSON* child_one = cJSON_GetObjectItemCaseSensitive(comp, "child");
        if (cJSON_IsString(child_one) && child_one->valuestring) {
            WalkToFlow(comps, FindComponentById(comps, child_one->valuestring), out, parent_center);
        }
        FlowItem end;
        end.kind = FlowKind::CardEnd;
        out.push_back(std::move(end));
        return;
    }

    FlowItem item;
    if (std::strcmp(type, "Text") == 0) {
        item.kind = FlowKind::Text;
        const cJSON* text = cJSON_GetObjectItemCaseSensitive(comp, "text");
        const cJSON* variant = cJSON_GetObjectItemCaseSensitive(comp, "variant");
        const cJSON* wrap = cJSON_GetObjectItemCaseSensitive(comp, "wrap");
        item.text = cJSON_IsString(text) ? text->valuestring : "";
        item.variant = cJSON_IsString(variant) ? variant->valuestring : "body";
        item.bold = ParseBold(comp);
        item.wrap = !cJSON_IsFalse(wrap);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "RichText") == 0) {
        item.kind = FlowKind::RichText;
        const cJSON* variant = cJSON_GetObjectItemCaseSensitive(comp, "variant");
        item.variant = cJSON_IsString(variant) ? variant->valuestring : "body";
        const cJSON* arr = cJSON_GetObjectItemCaseSensitive(comp, "spans");
        if (cJSON_IsArray(arr)) {
            const cJSON* sp = nullptr;
            cJSON_ArrayForEach(sp, arr) {
                if (!cJSON_IsObject(sp)) {
                    continue;
                }
                const cJSON* text = cJSON_GetObjectItemCaseSensitive(sp, "text");
                if (!cJSON_IsString(text) || !text->valuestring) {
                    continue;
                }
                SpanRun run;
                run.text = text->valuestring;
                run.bold = ParseBold(sp);
                // 以前存下的对话行写的是「用户：」「AI：」：显示时换成现在的「我：」「杜春庭：」（用户 2026-12-09）
                if (item.spans.empty() && run.bold) {
                    if (run.text == "用户：" || run.text == "User: ") run.text = LangString_ASSISTANT_USER_PREFIX;
                    else if (run.text == "AI：" || run.text == "AI: ") run.text = Assistant_AiPrefix();
                }
                item.spans.push_back(std::move(run));
            }
        }
        // 我的话靠右，「我：」挪到最右写成「：我」（用户 2026-12-10）。存盘的格式不变，只在显示时换。
        if (item.spans.size() >= 2 && item.spans[0].bold && item.spans[0].text == LangString_ASSISTANT_USER_PREFIX) {
            item.spans.erase(item.spans.begin());
            item.tag = LangString_ASSISTANT_USER_TAG;
            item.align_right = true;
        } else if (item.spans.size() >= 2 && item.spans[0].bold && item.spans[0].text.size() <= 48 &&
                   (EndsWith(item.spans[0].text, "：") || EndsWith(item.spans[0].text, ": "))) {
            // 助理的话：名字单独一列，正文第二行起和第一行的字对齐
            item.tag = item.spans[0].text;
            item.spans.erase(item.spans.begin());
            item.hang = true;
        }
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Header") == 0) {
        item.kind = FlowKind::Header;
        const cJSON* title = cJSON_GetObjectItemCaseSensitive(comp, "title");
        const cJSON* subtitle = cJSON_GetObjectItemCaseSensitive(comp, "subtitle");
        item.text = cJSON_IsString(title) ? title->valuestring : "";
        item.text2 = cJSON_IsString(subtitle) ? subtitle->valuestring : "";
        item.bold = ParseBold(comp);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "ListItem") == 0) {
        item.kind = FlowKind::ListItem;
        const cJSON* text = cJSON_GetObjectItemCaseSensitive(comp, "text");
        const cJSON* hint = cJSON_GetObjectItemCaseSensitive(comp, "hint");
        item.text = cJSON_IsString(text) ? text->valuestring : "";
        item.text2 = cJSON_IsString(hint) ? hint->valuestring : "";
        item.done = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(comp, "done"));
        item.bold = ParseBold(comp);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Badge") == 0) {
        item.kind = FlowKind::Badge;
        const cJSON* text = cJSON_GetObjectItemCaseSensitive(comp, "text");
        item.text = cJSON_IsString(text) ? text->valuestring : "";
        item.bold = ParseBold(comp);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Button") == 0) {
        item.kind = FlowKind::Button;
        const cJSON* text = cJSON_GetObjectItemCaseSensitive(comp, "text");
        item.text = cJSON_IsString(text) ? text->valuestring : "OK";
        item.bold = ParseBold(comp);
        const cJSON* action = cJSON_GetObjectItemCaseSensitive(comp, "action");
        const cJSON* aname = action ? cJSON_GetObjectItemCaseSensitive(action, "name") : nullptr;
        if (cJSON_IsString(aname) && aname->valuestring) {
            item.action_name = aname->valuestring;
        }
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Status") == 0) {
        item.kind = FlowKind::Status;
        const cJSON* label = cJSON_GetObjectItemCaseSensitive(comp, "label");
        const cJSON* value = cJSON_GetObjectItemCaseSensitive(comp, "value");
        item.text = cJSON_IsString(label) ? label->valuestring : "";
        item.text2 = cJSON_IsString(value) ? value->valuestring : "";
        item.bold = ParseBold(comp);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Progress") == 0) {
        item.kind = FlowKind::Progress;
        const cJSON* label = cJSON_GetObjectItemCaseSensitive(comp, "label");
        const cJSON* value = cJSON_GetObjectItemCaseSensitive(comp, "value");
        item.text = cJSON_IsString(label) ? label->valuestring : "";
        item.pct = cJSON_IsNumber(value) ? value->valueint : 0;
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Math") == 0 || std::strcmp(type, "Formula") == 0) {
        item.kind = FlowKind::Math;
        const cJSON* latex = cJSON_GetObjectItemCaseSensitive(comp, "latex");
        if (!cJSON_IsString(latex) || !latex->valuestring) {
            latex = cJSON_GetObjectItemCaseSensitive(comp, "text");
        }
        item.text = cJSON_IsString(latex) ? latex->valuestring : "";
        const cJSON* disp = cJSON_GetObjectItemCaseSensitive(comp, "display");
        item.math_display = cJSON_IsTrue(disp) ||
                            (cJSON_IsString(disp) && disp->valuestring && std::strcmp(disp->valuestring, "true") == 0);
        item.center = parent_center || ParseAlignCenter(comp);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Image") == 0) {
        item.kind = FlowKind::Image;
        const cJSON* url = cJSON_GetObjectItemCaseSensitive(comp, "url");
        const cJSON* w = cJSON_GetObjectItemCaseSensitive(comp, "width");
        const cJSON* h = cJSON_GetObjectItemCaseSensitive(comp, "height");
        const cJSON* border = cJSON_GetObjectItemCaseSensitive(comp, "border");
        item.image_url = cJSON_IsString(url) ? url->valuestring : "";
        item.img_w = cJSON_IsNumber(w) ? w->valueint : kDefaultImgW;
        item.img_h = cJSON_IsNumber(h) ? h->valueint : kDefaultImgH;
        item.img_border = !cJSON_IsFalse(border);
        item.center = parent_center || ParseAlignCenter(comp);
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Divider") == 0) {
        item.kind = FlowKind::Divider;
        out.push_back(std::move(item));
    } else if (std::strcmp(type, "Spacer") == 0) {
        item.kind = FlowKind::Spacer;
        const cJSON* h = cJSON_GetObjectItemCaseSensitive(comp, "height");
        item.spacer_h = cJSON_IsNumber(h) ? h->valueint : kDefaultSpacerH;
        out.push_back(std::move(item));
    } else {
        ESP_LOGW(TAG, "unsupported component skipped");
    }
}

void ConversationPresentation::FlushYunxinSpeech() {
    auto& stream = Assistant_State().stream;
    if (!stream.yunxin_dirty || stream.yunxin_text.empty() || !IsActive()) {
        return;
    }
    FlowItem item;
    item.kind = FlowKind::RichText;
    SpanRun prefix;
    prefix.text = Assistant_AiPrefix();
    prefix.bold = true;
    item.spans.push_back(std::move(prefix));
    SpanRun text;
    text.text = stream.yunxin_formatter.Text().c_str();
    item.spans.push_back(std::move(text));
    FlowList chunk;
    chunk.push_back(std::move(item));
    if (!stream.yunxin_rendered || !Assistant_ReplaceYunxinSpeech(std::move(chunk))) {
        Assistant_AppendFlowAndShow(std::move(chunk), false);
    }
    stream.yunxin_rendered = true;
    stream.yunxin_dirty = false;
}

// Valet 自建助理通话：助理说的话逐段上屏。在会话任务里调用（与网易流式文字同一个上下文）。
static void Assistant_ShowLiveReplyNow(const char* text, bool done) {
    auto& stream = Assistant_State().stream;
    const bool active = ConversationPresentation::IsActive();
    ESP_LOGI(TAG, "live reply: %u bytes done=%d active=%d rendered=%d same=%d flow=%u",
             text ? unsigned(std::strlen(text)) : 0u, done, active, stream.yunxin_rendered,
             text && stream.yunxin_text == text, unsigned(Assistant_State().layout.flow.size()));
    if (active && text && text[0] && stream.yunxin_text != text) {
        FlowItem item;
        item.kind = FlowKind::RichText;
        SpanRun prefix;
        prefix.text = Assistant_AiPrefix();  // 末页增量重排认这个前缀
        prefix.bold = true;
        item.spans.push_back(std::move(prefix));
        SpanRun body;
        body.text = text;
        item.spans.push_back(std::move(body));
        FlowList chunk;
        chunk.push_back(std::move(item));
        // 新的一条：翻到它开头所在的页；之后每次加文字：翻到最后一页（说到哪儿跟到哪儿）
        if (!stream.yunxin_rendered || !Assistant_ReplaceYunxinSpeech(std::move(chunk), true)) {
            Assistant_AppendFlowAndShow(std::move(chunk), true);
        }
        stream.yunxin_rendered = true;
        stream.yunxin_text = text;
    }
    if (done) {
        stream.yunxin_text.clear();
        stream.yunxin_rendered = false;
        stream.yunxin_dirty = false;
    }
}

void ConversationPresentation::ShowLiveReply(const std::string& text, bool final) {
    // 协议线程调用：切到会话任务（原来的 Application::Schedule），与网易流式文字同一路径上屏。
    try {
        if (!TaskExecutor::Schedule([text, final] { Assistant_ShowLiveReplyNow(text.c_str(), final); })) {
            ESP_LOGW(TAG, "live reply dropped: task queue full");
        }
    } catch (const std::bad_alloc&) {
        ESP_LOGE(TAG, "live reply dropped: no memory");
    }
}

void ConversationPresentation::AddYunxinSpeech(const char* text) {
    if (!ChatCloudIsYunxin() || !IsActive() || text == nullptr || text[0] == '\0') {
        return;
    }
    auto& stream = Assistant_State().stream;
    if (stream.yunxin_text == text) {
        return;
    }
    if (!stream.yunxin_text.empty() && std::strncmp(text, stream.yunxin_text.c_str(), stream.yunxin_text.size()) != 0) {
        FinishYunxinSpeech();
    }
    stream.yunxin_formatter.Append(std::string_view(text).substr(stream.yunxin_text.size()));
    stream.yunxin_text = text;
    stream.yunxin_dirty = true;
}

void ConversationPresentation::FinishYunxinSpeech() {
    auto& stream = Assistant_State().stream;
    if (stream.yunxin_text.empty()) {
        return;
    }
    FlushYunxinSpeech();
    ESP_LOGD(TAG, "speech finalized bytes=%u", static_cast<unsigned>(stream.yunxin_text.size()));
    // Only final text is serialized and saved; intermediate snapshots stay plain text.
    cJSON* root = cJSON_CreateObject();
    auto* body = cJSON_AddObjectToObject(root, "updateComponents");
    cJSON_AddStringToObject(body, "root", "speech");
    auto* comps = cJSON_AddArrayToObject(body, "components");
    auto* comp = cJSON_CreateObject();
    cJSON_AddItemToArray(comps, comp);
    cJSON_AddStringToObject(comp, "id", "speech");
    cJSON_AddStringToObject(comp, "component", "RichText");
    auto* spans = cJSON_AddArrayToObject(comp, "spans");
    auto* prefix = cJSON_CreateObject();
    cJSON_AddItemToArray(spans, prefix);
    cJSON_AddStringToObject(prefix, "text", Assistant_AiPrefix());
    cJSON_AddBoolToObject(prefix, "bold", true);
    auto* message = cJSON_CreateObject();
    cJSON_AddItemToArray(spans, message);
    cJSON_AddStringToObject(message, "text", stream.yunxin_formatter.Text().c_str());
    Assistant_PersistTurnJson(root);
    cJSON_Delete(root);
    stream.yunxin_text.clear();
    stream.yunxin_formatter.Reset();
    stream.yunxin_dirty = false;
    stream.yunxin_rendered = false;
}

// 自建助理（尤其 Hermes）的回答常带 Markdown：墨水屏上只显示纯文字，去掉加粗 / 标题 / 行内代码的符号。
static std::string PlainReply(const char* text) {
    std::string out;
    out.reserve(std::strlen(text));
    bool line_start = true;
    for (const char* p = text; *p;) {
        if (line_start) {
            const char* q = p;
            while (*q == '#') {
                ++q;
            }
            if (q != p && q - p <= 6 && *q == ' ') {
                p = q + 1;  // 「## 标题」→「标题」
            }
        }
        if ((p[0] == '*' && p[1] == '*') || (p[0] == '_' && p[1] == '_')) {
            p += 2;
            line_start = false;
            continue;
        }
        if (*p == '`') {
            ++p;
            continue;
        }
        line_start = *p == '\n';
        out.push_back(*p++);
    }
    return out;
}

static bool IsA2uiObject(const cJSON* item) {
    return cJSON_IsObject(item) &&
           (cJSON_HasObjectItem(item, "createSurface") || cJSON_HasObjectItem(item, "updateComponents") ||
            cJSON_HasObjectItem(item, "updateDataModel") || cJSON_HasObjectItem(item, "deleteSurface"));
}

// Baiwen can send several A2UI operations together in one STT/TTS message.
static bool IsA2uiBatch(const cJSON* root) {
    if (!cJSON_IsArray(root) || !root->child) {
        return false;
    }
    bool has_a2ui = false;
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, root) {
        if (!cJSON_IsObject(item)) {
            return false;
        }
        if (IsA2uiObject(item)) {
            has_a2ui = true;
        }
    }
    return has_a2ui;
}

// ---- 提问占位行（不存盘）：松手先出「我：（正在识别…）」，识别结果、回答到了原地替换 ----
namespace {
bool Zh() { return std::strcmp(LangCode, "zh-CN") == 0; }
const char* PendingText(bool user) {
    return user ? (Zh() ? "（正在识别…）" : "(transcribing…)") : (Zh() ? "（正在想…）" : "(thinking…)");
}
FlowItem PendingLine(bool user, const char* text) {
    FlowItem item;
    item.kind = FlowKind::RichText;
    if (user) {   // 我的话：靠右，「：我」在最右（和读进来的我的话一个样子）
        item.align_right = true;
        item.tag = LangString_ASSISTANT_USER_TAG;
    } else {
        SpanRun prefix;
        prefix.text = Assistant_AiPrefix();
        prefix.bold = true;
        item.spans.push_back(std::move(prefix));
    }
    SpanRun body;
    body.text = text;
    item.spans.push_back(std::move(body));
    return item;
}
// 屏上（或还在合并缓冲里）最后一行是不是这个角色的占位行
bool LastIsPending(bool user) {
    auto& st = Assistant_State();
    const char* pending = PendingText(user);
    auto matches = [pending, user](const FlowItem& item) {
        if (item.kind != FlowKind::RichText || item.align_right != user || item.spans.empty()) return false;
        return item.spans.back().text == pending && item.spans.size() == (user ? 1u : 2u);
    };
    if (st.stream.coalesce_pending && !st.stream.coalesce_buf.empty()) return matches(st.stream.coalesce_buf.back());
    std::lock_guard<std::mutex> g(st.stream.session_mu);
    return !st.layout.flow.empty() && matches(st.layout.flow.back());
}
void ReplaceLast(FlowItem&& item) {
    FlowList chunk;
    chunk.push_back(std::move(item));
    Assistant_ReplaceYunxinSpeech(std::move(chunk), true);
}
bool LastIsVoiceWave() {
    auto& st = Assistant_State();
    auto matches = [](const FlowItem& item) {
        return item.kind == FlowKind::RichText && item.align_right && item.spans.size() == 1 && item.spans[0].text == kVoiceWaveMarker;
    };
    if (st.stream.coalesce_pending && !st.stream.coalesce_buf.empty()) return matches(st.stream.coalesce_buf.back());
    std::lock_guard<std::mutex> g(st.stream.session_mu);
    return !st.layout.flow.empty() && matches(st.layout.flow.back());
}
void AppendPending(bool user) {
    FlowList chunk;
    chunk.push_back(PendingLine(user, PendingText(user)));
    Assistant_QueueOrShowChunk(std::move(chunk), true);   // 翻到它所在的页：用户马上看到有反应
}
}  // namespace

void ConversationPresentation::ShowPendingQuestion() {
    if (!IsActive() || !ChatCloudIsCustom() || LastIsPending(true)) return;
    if (LastIsVoiceWave()) {   // 按住时的「波形 ：我」原地换成「（正在识别…）：我」
        ReplaceLast(PendingLine(true, PendingText(true)));
        return;
    }
    if (LastIsPending(false)) ReplaceLast(PendingLine(false, Zh() ? "（没有回答）" : "(no answer)"));   // 上一问还挂着
    AppendPending(true);
}

void Assistant_AppendVoiceWaveLine() {
    if (!ConversationPresentation::IsActive() || LastIsVoiceWave()) return;
    if (LastIsPending(false)) ReplaceLast(PendingLine(false, Zh() ? "（没有回答）" : "(no answer)"));
    FlowList chunk;
    chunk.push_back(PendingLine(true, kVoiceWaveMarker));
    Assistant_QueueOrShowChunk(std::move(chunk), true);
}

void Assistant_DropVoiceWaveLine() {
    if (LastIsVoiceWave()) Assistant_RemoveLastFlowItem();
}

void ConversationPresentation::SettlePending(const char* why) {
    if (!IsActive() || !ChatCloudIsCustom()) return;
    if (LastIsPending(true)) ReplaceLast(PendingLine(true, Zh() ? "（语音）" : "(voice)"));
    if (LastIsPending(false)) {
        std::string text = std::string(Zh() ? "（" : "(") + (why && *why ? why : (Zh() ? "没有回答" : "no answer")) + (Zh() ? "）" : ")");
        ReplaceLast(PendingLine(false, text.c_str()));
    }
}

void ConversationPresentation::AddMessage(const char* role, const char* content) {
    ESP_LOGD(TAG, "AddMessage user=%d assistant=%d bytes=%u", role != nullptr && std::strcmp(role, "user") == 0,
             role != nullptr && std::strcmp(role, "assistant") == 0,
             content != nullptr ? static_cast<unsigned>(std::strlen(content)) : 0);
    if (!IsActive()) {
        return;
    }
    if (content == nullptr || content[0] == '\0') {
        return;
    }

    // Preserve local A2UI objects and render Baiwen's structured message batches.
    cJSON* root = cJSON_ParseWithOpts(content, nullptr, true);
    const bool baiwen = ChatCloudActiveProvider() == ChatCloudProvider::Baiwen;
    const bool is_a2ui = (cJSON_IsObject(root) &&
                          (cJSON_HasObjectItem(root, "updateComponents") ||
                           cJSON_HasObjectItem(root, "deleteSurface") || (baiwen && IsA2uiObject(root)))) ||
                         (baiwen && IsA2uiBatch(root));
    if (!is_a2ui) {
        cJSON_Delete(root);
        root = nullptr;
    }
    if (ChatCloudIsYunxin() && (is_a2ui || (role != nullptr && std::strcmp(role, "user") == 0))) {
        FinishYunxinSpeech();
    }
    if (ChatCloudIsCustom()) {
        Assistant_ShowLiveReplyNow(nullptr, true);  // 新消息之后，通话回答不能再原地替换
    }
    if (!is_a2ui &&
        (ChatCloudUsesXiaozhiProtocol() || ChatCloudIsCustom() || (role != nullptr && std::strcmp(role, "user") == 0)) &&
        role != nullptr && (std::strcmp(role, "user") == 0 || std::strcmp(role, "assistant") == 0)) {
        // Standard Xiaozhi STT/TTS text must enter the same pagination/history path.
        // Build JSON structurally so quotes, newlines and JSON-looking speech stay text.
        root = cJSON_CreateObject();
        auto* body = cJSON_AddObjectToObject(root, "updateComponents");
        cJSON_AddStringToObject(body, "root", "speech");
        auto* comps = cJSON_AddArrayToObject(body, "components");
        auto* comp = cJSON_CreateObject();
        cJSON_AddItemToArray(comps, comp);
        cJSON_AddStringToObject(comp, "id", "speech");
        cJSON_AddStringToObject(comp, "component", "RichText");
        auto* spans = cJSON_AddArrayToObject(comp, "spans");
        auto* prefix = cJSON_CreateObject();
        cJSON_AddItemToArray(spans, prefix);
        cJSON_AddStringToObject(
            prefix, "text",
            std::strcmp(role, "user") == 0 ? LangString_ASSISTANT_USER_PREFIX : Assistant_AiPrefix());
        cJSON_AddBoolToObject(prefix, "bold", true);
        auto* message = cJSON_CreateObject();
        cJSON_AddItemToArray(spans, message);
        cJSON_AddStringToObject(message, "text",
                                ChatCloudIsCustom() && std::strcmp(role, "assistant") == 0 ? PlainReply(content).c_str()
                                                                                           : content);
    } else if (!is_a2ui) {
        const char* p = content;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            ++p;
        }
        if (*p != '{' && *p != '[') {
            return;
        }
        root = cJSON_Parse(content);
    }
    if (root == nullptr) {
        ESP_LOGW(TAG, "AddMessage: invalid JSON or allocation failed");
        return;
    }

    FlowList chunk;
    bool cleared = false;
    auto feed_one = [&](cJSON* msg) {
        FlowList part;
        const IngestResult r = Assistant_IngestA2uiMessage(msg, part);
        if (r == IngestResult::kClear) {
            assistant_chat_store_wipe();
            cleared = true;
            chunk.clear();
            return;
        }
        if (r == IngestResult::kAppended) {
            Assistant_PersistTurnJson(msg);
            for (auto& it : part) {
                chunk.push_back(std::move(it));
            }
        }
    };

    if (cJSON_IsArray(root)) {
        const cJSON* item = nullptr;
        cJSON_ArrayForEach(item, root) {
            feed_one(const_cast<cJSON*>(item));
        }
    } else if (cJSON_IsObject(root)) {
        feed_one(root);
    } else {
        ESP_LOGW(TAG, "AddMessage: unexpected JSON type");
    }
    cJSON_Delete(root);

    if (cleared) {
        Display* display = Board::GetInstance().GetDisplay();
        if (display == nullptr) {
            return;
        }
        DisplayLockGuard lock(display);
        if (!lock) {
            return;
        }
        if (!IsActive()) {
            return;
        }
        Assistant_ClearSession();
        Assistant_ShowIdleHint();
        return;
    }
    if (chunk.empty()) {
        return;
    }
    const bool jump_user = role != nullptr && std::strcmp(role, "user") == 0;
    // 自建助理的提问：占位行原地换成识别结果 / 回答
    if (ChatCloudIsCustom() && !is_a2ui && chunk.size() == 1 && chunk.front().kind == FlowKind::RichText && role != nullptr) {
        if (jump_user && LastIsPending(true)) {
            ReplaceLast(std::move(chunk.front()));
            AppendPending(false);
            return;
        }
        if (std::strcmp(role, "assistant") == 0) {
            if (LastIsPending(true)) ReplaceLast(PendingLine(true, Zh() ? "（语音）" : "(voice)"));   // 识别结果没回来
            if (LastIsPending(false)) {
                ReplaceLast(std::move(chunk.front()));
                return;
            }
        }
    }
    Assistant_QueueOrShowChunk(std::move(chunk), jump_user);
}

IngestResult Assistant_IngestA2uiMessage(cJSON* msg, FlowList& out) {
    if (!cJSON_IsObject(msg)) {
        return IngestResult::kNone;
    }
    if (cJSON_GetObjectItemCaseSensitive(msg, "deleteSurface")) {
        return IngestResult::kClear;
    }
    const cJSON* body = cJSON_GetObjectItemCaseSensitive(msg, "updateComponents");
    if (!cJSON_IsObject(body)) {
        return IngestResult::kNone;
    }
    const cJSON* comps = cJSON_GetObjectItemCaseSensitive(body, "components");
    if (!cJSON_IsArray(comps)) {
        return IngestResult::kNone;
    }
    const size_t before = out.size();
    const cJSON* root = cJSON_GetObjectItemCaseSensitive(body, "root");
    if (cJSON_IsString(root) && root->valuestring) {
        WalkToFlow(const_cast<cJSON*>(comps), FindComponentById(const_cast<cJSON*>(comps), root->valuestring), out);
    } else if (cJSON_GetArraySize(comps) > 0) {
        WalkToFlow(const_cast<cJSON*>(comps), cJSON_GetArrayItem(comps, 0), out);
    }
    // 本地照片旧记录使用 Column，新记录使用 Row，统一归入单个图片行块。
    if (out.size() == before + 2 && out[before].kind == FlowKind::RichText && out[before].spans.size() == 1 &&
        out[before].spans[0].bold && out.back().kind == FlowKind::Image &&
        out.back().image_url.find("mem://assistant/upload_") == 0) {
        out.back().text = std::move(out[before].spans[0].text);
        out[before] = std::move(out.back());
        out.pop_back();
    }
    // 过滤百问回显的内部 MCP 工具调用行（如 "% self_reader_get_current_page"），连同已落盘历史回放一并剔除。
    for (size_t i = out.size(); i > before; --i) {
        const auto& item = out[i - 1];
        bool internal_echo = (item.text.find("self_reader_") != std::string::npos ||
                              item.text.find("self.reader.") != std::string::npos ||
                              item.text.find("% self_") != std::string::npos);
        for (const auto& sp : item.spans) {
            if (sp.text.find("self_reader_") != std::string::npos || sp.text.find("self.reader.") != std::string::npos ||
                sp.text.find("% self_") != std::string::npos) {
                internal_echo = true;
                break;
            }
        }
        if (internal_echo) {
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(i - 1));
        }
    }
    return out.size() > before ? IngestResult::kAppended : IngestResult::kNone;
}

void Assistant_PersistTurnJson(cJSON* msg) {
    if (ChatCloudIsCustom()) {
        return;  // custom conversations have separate RAM histories, never replay into official chat
    }
    if (Assistant_State().layout.replaying_history || msg == nullptr) {
        return;
    }
    if (!assistant_chat_store_is_ready()) {
        return;
    }
    char* raw = cJSON_PrintUnformatted(msg);
    if (raw == nullptr) {
        ESP_LOGW(TAG, "persist: PrintUnformatted failed");
        return;
    }
    const esp_err_t err = assistant_chat_store_append(raw, std::strlen(raw));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "persist failed: %s", esp_err_to_name(err));
    }
    cJSON_free(raw);
}
