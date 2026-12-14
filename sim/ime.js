// 输入法：官方 2.0.90 的拼音键盘（官方设计）和 Valet 固件的键盘（新设计），外加一个可以单独打开的查看器。
//
// 官方（ui/common/widgets/screen_keyboard.cc + ime/zh_CN/screen_pinyin_input.cc + infra/ime/zh_CN/*）：
// - 字母直接打进输入框，末尾那段字母就是「组合串」；没有单独的拼音栏。
// - 候选栏只在有组合串时出现，在键盘上方：「<」一排完整词条「>」。一组放几个按宽度算，不截断词条；
//   第一个太宽时换小一号字。「<」「>」没有上一组 / 下一组时点了没反应，样子不变。
// - 候选来自 SD 卡 fonts_ime/zh-CN/pinyin-dictionary.bin：整串字母（小写）查一次，得到按空格分开的一串词：
//   读音正好是这串的字和词（按词频）→ 以这串开头的词（最多 8 个）→ 以这串开头的英文单词（最多 12 个）。
//   打进去的字母本身也是一个候选：第一项是英文（或没有候选）时排最前，否则排最后。
// - 空格选当前这一组的第一个；勾选先上屏第一个再确认；别的符号、数字直接上屏，字母留在框里。
// - 选词后组合串清空、候选栏收起，没有联想。
// - 语言键在 z 左边：中 → abc → ABC → 中，切换时字母留在框里。英文模式只显示英文单词，ABC 时全大写。
// - 没有词库：键盘一打开就提示「中文词表不可用，请检查词表」（每次打开只提示一次），候选只剩打进去的字母。
//
// Valet 固件（合并 2.0.85 后的 main/ui/common/widgets/screen_keyboard.cc）：样子还是 Valet 的——拼音先放在候选栏左边，
// 不进输入框；一页 7 个字（英文 4 个），选字后按最后一个字给「联想」；英文模式按框里末尾的单词补全（「提示」）。
// 候选先查官方的 SD 卡词库（fonts_ime，同一份文件、同一套查法）；没有词库就退回固件里编进的拼音表，照样能打中文，
// 不弹提示（词库文件坏了才提示一次）。英文补全 = 词库里的英文 + 书库 / OPDS 里的词。

// ── 演示词库（官方格式）──────────────────────────────────────────────────
// 单字用 library.js 的 SIM_PY_DICT（同一个音节里按常用程度排）。词按大致的词频排，后面的音节用空格分开。
const IME_PHRASES = `我们 wo men|中国 zhong guo|没有 mei you|一个 yi ge|自己 zi ji|什么 shen me|知道 zhi dao|时候 shi hou|现在 xian zai|可以 ke yi
已经 yi jing|这个 zhe ge|就是 jiu shi|他们 ta men|大家 da jia|还是 hai shi|问题 wen ti|工作 gong zuo|生活 sheng huo|事情 shi qing
因为 yin wei|所以 suo yi|如果 ru guo|但是 dan shi|可能 ke neng|时间 shi jian|孩子 hai zi|世界 shi jie|今天 jin tian|朋友 peng you
喜欢 xi huan|东西 dong xi|开始 kai shi|觉得 jue de|社会 she hui|发展 fa zhan|学生 xue sheng|学习 xue xi|一样 yi yang|中心 zhong xin
重要 zhong yao|中间 zhong jian|中文 zhong wen|中午 zhong wu|中华 zhong hua|中学 zhong xue|种种 zhong zhong|终于 zhong yu|钟表 zhong biao|中国人 zhong guo ren
历史 li shi|故事 gu shi|小说 xiao shuo|文学 wen xue|阅读 yue du|读书 du shu|书架 shu jia|书籍 shu ji|图书馆 tu shu guan|作者 zuo zhe
作品 zuo pin|名著 ming zhu|经典 jing dian|诗歌 shi ge|散文 san wen|哲学 zhe xue|科学 ke xue|科幻 ke huan|心理学 xin li xue|经济 jing ji
三国 san guo|三国演义 san guo yan yi|三体 san ti|红楼梦 hong lou meng|西游记 xi you ji|水浒传 shui hu zhuan|围城 wei cheng|活着 huo zhe|小王子 xiao wang zi|白鹿原 bai lu yuan
人间词话 ren jian ci hua|明朝 ming chao|长安 chang an|荔枝 li zhi|平凡 ping fan|世界观 shi jie guan|百年孤独 bai nian gu du|鲁迅 lu xun|金庸 jin yong|余华 yu hua
西安 xi an|先生 xian sheng|现代 xian dai|显示 xian shi|线索 xian suo|事实 shi shi|实际 shi ji|实在 shi zai|使用 shi yong|市场 shi chang
时代 shi dai|世纪 shi ji|是否 shi fou|十分 shi fen|诗人 shi ren|手机 shou ji|首先 shou xian|收到 shou dao|电脑 dian nao|电话 dian hua
电影 dian ying|音乐 yin yue|天气 tian qi|天下 tian xia|地方 di fang|国家 guo jia|家人 jia ren|家里 jia li|老师 lao shi|同学 tong xue
北京 bei jing|上海 shang hai|南京 nan jing|方法 fang fa|方向 fang xiang|方便 fang bian|设置 she zhi|首页 shou ye|返回 fan hui|搜索 sou suo
输入 shu ru|输入法 shu ru fa|拼音 pin yin|键盘 jian pan|候选 hou xuan|确认 que ren|取消 qu xiao|删除 shan chu|下载 xia zai|更新 geng xin
字体 zi ti|屏幕 ping mu|电池 dian chi|充电 chong dian|蓝牙 lan ya|网络 wang luo|翻页 fan ye|书签 shu qian|目录 mu lu|章节 zhang jie
意思 yi si|意见 yi jian|一起 yi qi|一直 yi zhi|一定 yi ding|以后 yi hou|以前 yi qian|医生 yi sheng|艺术 yi shu|音节 yin jie
天才 tian cai|人民 ren min|人生 ren sheng|人物 ren wu|生命 sheng ming|声音 sheng yin|美丽 mei li|美国 mei guo|每天 mei tian|妈妈 ma ma
爸爸 ba ba|哥哥 ge ge|姐姐 jie jie|弟弟 di di|妹妹 mei mei|宝宝 bao bao|报纸 bao zhi|保护 bao hu|北方 bei fang|比较 bi jiao
必须 bi xu|变化 bian hua|表示 biao shi|部分 bu fen|不同 bu tong|不过 bu guo|不要 bu yao|长城 chang cheng|城市 cheng shi|成功 cheng gong
出来 chu lai|出版 chu ban|传统 chuan tong|春天 chun tian|聪明 cong ming|从来 cong lai|大学 da xue|当然 dang ran|道理 dao li|得到 de dao
等待 deng dai|地球 di qiu|第一 di yi|动物 dong wu|读者 du zhe|发现 fa xian|反正 fan zheng|非常 fei chang|风景 feng jing|父亲 fu qin
母亲 mu qin|感觉 gan jue|干净 gan jing|高兴 gao xing|告诉 gao su|关系 guan xi|广告 guang gao|海洋 hai yang|好像 hao xiang|和平 he ping
回家 hui jia|机会 ji hui|记得 ji de|继续 ji xu|简单 jian dan|教育 jiao yu|结果 jie guo|解决 jie jue|精神 jing shen|决定 jue ding
看见 kan jian|快乐 kuai le|困难 kun nan|离开 li kai|旅行 lü xing|美好 mei hao|明白 ming bai|名字 ming zi|能力 neng li|年轻 nian qing
努力 nu li|女儿 nü er|批评 pi ping|普通 pu tong|其实 qi shi|奇怪 qi guai|千万 qian wan|情况 qing kuang|清楚 qing chu|认为 ren wei
认识 ren shi|容易 rong yi|森林 sen lin|山水 shan shui|上面 shang mian|少年 shao nian|身体 shen ti|特别 te bie|提高 ti gao|突然 tu ran
完全 wan quan|晚上 wan shang|文化 wen hua|希望 xi wang|习惯 xi guan|喜爱 xi ai|相信 xiang xin|想法 xiang fa|小时 xiao shi|笑话 xiao hua
星星 xing xing|幸福 xing fu|休息 xiu xi|需要 xu yao|颜色 yan se|眼睛 yan jing|要求 yao qiu|也许 ye xu|游戏 you xi|有些 you xie
愿意 yuan yi|月亮 yue liang|运动 yun dong|早上 zao shang|怎么 zen me|真正 zhen zheng|正在 zheng zai|政治 zheng zhi|只是 zhi shi|自然 zi ran
总是 zong shi|最后 zui hou|作业 zuo ye|左右 zuo you|座位 zuo wei`.split(/[|\n]/).map((s) => s.trim()).filter(Boolean).map((line) => {
  const [word, ...py] = line.split(" ");
  return { word, syl: py.map((p) => p.replace("ü", "v")) };
});
// 英文按词频排（官方用 wordfreq 前 6 万个 2–24 个字母的词）。
const IME_EN = `the and to of in is you that it for on was with he as at by this have from or be are not but what all were we when your can there an which
their said if do will each about how up out them then she many some so these would other into has more her two like him see time could no make than first been its who
now people my made over did down only way find use may water long little very after words called just where most know get through back much before go good new write our
used me man too any day same right look think also around another came come work three word must because does part even place well such here take why things help put years
different away again off went old number great tell men say small every found still between name should home big give air line set own under read last never us left end
along while might next sound below saw something thought both few those always looked show large often together asked house world going want school important until form
food keep children feet land side without boy once animals life enough took sometimes four head above kind began almost live page got earth need far hand high year mother
light parts country father let night following picture being study second eyes soon times story boys since white days ever paper hard near sentence better best across
during today others however sure means knew try told young sun ways thing whole hear example heard several change answer room sea against top turned learn point city play
toward five using himself usually money seen car morning body book books library reader reading poetry novel classic english chinese history science nature future human
love art war peace pride prejudice moby dick search settings keyboard`.split(/\s+/).filter((w) => /^[a-z]{2,24}$/.test(w));

// 照 build_dictionary.py 生成每个键的候选串：exact（读音正好是这串的字、词、词组边界前缀）按词频，
// predicted（以这串开头的词，最多 8 个），english（以这串开头的英文，最多 12 个）。
const IME_BLOCKS = (() => {
  const exact = new Map(), predicted = new Map(), english = new Map();
  const put = (map, key, word, rank) => {
    if (!map.has(key)) map.set(key, new Map());
    const g = map.get(key);
    if (!g.has(word) || rank < g.get(word)) g.set(word, rank);
  };
  for (const [py, chars] of Object.entries(SIM_PY_DICT)) {
    [...chars].forEach((ch, i) => put(exact, py, ch, 40 + i * 25));
  }
  const phraseRank = new Map(IME_PHRASES.map((p, i) => [p.word, 100 + i * 4]));
  IME_PHRASES.forEach(({ word, syl }) => {
    const key = syl.join(""), rank = phraseRank.get(word);
    put(exact, key, word, rank);
    const chars = [...word];
    for (let end = 2; end < chars.length; end++) {
      const prefix = chars.slice(0, end).join("");
      put(exact, syl.slice(0, end).join(""), prefix, phraseRank.get(prefix) ?? rank + 50);
    }
    for (let len = 2; len < key.length; len++) {
      const k = key.slice(0, len);
      if (!predicted.has(k)) predicted.set(k, new Map());
      const g = predicted.get(k);
      if (g.size < 8 || g.has(word)) g.set(word, rank);
    }
  });
  IME_EN.forEach((w, rank) => {
    for (let len = 1; len <= w.length; len++) {
      const k = w.slice(0, len);
      if (!english.has(k)) english.set(k, new Map());
      const g = english.get(k);
      if (g.size < 12) g.set(w, rank);
    }
  });
  const sorted = (g) => [...(g || new Map()).entries()].sort((a, b) => a[1] - b[1] || (a[0] < b[0] ? -1 : 1)).map(([w]) => w);
  return (key) => {
    const out = sorted(exact.get(key));
    for (const w of sorted(predicted.get(key))) if (!out.includes(w)) out.push(w);
    for (const w of sorted(english.get(key))) if (!out.includes(w)) out.push(w);
    return out;
  };
})();

// 宽度按真屏的像素算（684 宽，界面字 30 px，小字 25 px），再缩到模拟器里画。
const IME_SCALE = 246 / 684;
const imeCanvas = document.createElement("canvas").getContext("2d");
function imeMeasure(text, px) {
  imeCanvas.font = `${px}px "PingFang SC", "Avenir Next", sans-serif`;
  return Math.ceil(imeCanvas.measureText(text).width);
}
const IME_WORDS_BUDGET = (684 - 4) - 2 * 17 - 2 * 40 - 2 * 14; // 内容宽 − 左右留白 UiSx(12) − 「<」「>」UiSx(28) − 间距 UiSx(10)
const isAscii = (w) => w.charCodeAt(0) < 0x80;

class UpstreamIme {
  constructor(maxLength = 80) { this.maxLength = maxLength; this.plain = false; this.reset(""); }
  // 新开一次输入（ScreenPinyinInputCreate）：中文、小写、英文布局，先查一次空键看词库在不在。
  reset(text = "") {
    Object.assign(this, { text, letters: "", chinese: true, uppercase: false, mode: "en", pages: [0], nextCursor: 0,
      block: [], visible: [], prevOff: true, nextOff: true, warned: false, toast: "", backspaceComposition: false });
    this.query();
  }
  query() {
    this.pages = [0];
    if (!this.plain && !state.imeDict) {
      this.block = [];
      if (!this.warned) { this.warned = true; this.say(L("中文词表不可用，请检查词表", "Chinese dictionary unavailable. Check dictionary.")); }
    } else {
      this.block = this.letters ? IME_BLOCKS(this.letters.toLowerCase()) : [];
    }
    this.refresh();
  }
  say(text) {
    this.toast = text;
    clearTimeout(this.toastTimer);
    this.toastTimer = setTimeout(() => { this.toast = ""; imeRedraw(); }, 1500);
  }
  matches(word) { return word === this.letters.toLowerCase(); }
  // PinyinComposition::NextCandidate，游标换成数组下标（含义一样）。
  next(cursor) {
    if (!this.letters) return null;
    const literalFirst = !this.chinese || !this.block.length || isAscii(this.block[0]);
    if (literalFirst && cursor === 0) return [this.letters, 1];
    let pos = literalFirst ? cursor - 1 : cursor;
    while (pos < this.block.length) {
      const word = this.block[pos++];
      cursor = literalFirst ? pos + 1 : pos;
      if ((!this.chinese && !isAscii(word)) || this.matches(word)) continue;
      return [word, cursor];
    }
    if (!literalFirst && cursor <= this.block.length) return [this.letters, this.block.length + 1];
    return null;
  }
  format(word) { return this.uppercase ? word.toUpperCase() : word; }
  // ScreenPinyinInput::Refresh：从这一组的起点往后放完整词条，放不下就停。
  refresh() {
    this.visible = [];
    if (!this.letters) { this.prevOff = this.nextOff = true; return; }
    const gap = imeMeasure("  ", 30);
    let used = 0, cursor = this.pages[this.pages.length - 1];
    for (let i = 0; i < 16; i++) {
      const start = cursor;
      const got = this.next(cursor);
      if (!got) break;
      const text = this.format(got[0]);
      let px = 30, width = imeMeasure(text, px);
      if (i === 0 && width > IME_WORDS_BUDGET) { px = 25; width = imeMeasure(text, px); }
      if (i > 0 && used + gap + width > IME_WORDS_BUDGET) { cursor = start; break; }
      cursor = got[1];
      width = Math.max(1, Math.min(width, IME_WORDS_BUDGET));
      this.visible.push({ text, px, literal: got[0] === this.letters });
      used += (i ? gap : 0) + width;
    }
    this.nextCursor = cursor;
    this.prevOff = this.pages.length <= 1;
    this.nextOff = !this.next(cursor);
  }
  page(dir) {
    if (dir < 0 ? this.prevOff : this.nextOff) return false;
    if (dir < 0) this.pages.pop(); else this.pages.push(this.nextCursor);
    this.refresh();
    return true;
  }
  insert(text) {
    if ([...this.text].length + [...text].length > this.maxLength) { this.say(L("关键词已达长度上限，请删除部分文字", "Keyword is too long. Delete some text.")); return false; }
    this.text += text;
    return true;
  }
  replaceComposition(word) {
    const keep = this.text.slice(0, this.text.length - this.letters.length);
    if ([...keep].length + [...word].length > this.maxLength) { this.say(L("关键词已达长度上限，请删除部分文字", "Keyword is too long. Delete some text.")); return false; }
    this.text = keep + word;
    this.letters = "";
    this.refresh();
    return true;
  }
  select(i) {
    const v = this.visible[i];
    if (!v || !this.letters) return;
    this.lastPick = v.text;
    this.replaceComposition(v.text);
  }
  switchLanguage() {
    this.letters = "";
    if (this.chinese) { this.chinese = false; this.uppercase = false; }
    else if (!this.uppercase) this.uppercase = true;
    else { this.chinese = true; this.uppercase = false; }
    this.mode = "en";
    this.query();
  }
  // 键盘事件（ScreenPinyinInput::Keyboard）。纯键盘（Wi-Fi 等）没有组合串，字母直接上屏。
  key(action, label = "") {
    const pending = this.letters !== "";
    if (action === "shift") { this.uppercase = !this.uppercase; return; }
    if (action === "lang") return this.switchLanguage();
    if (action === "sym" || action === "more" || action === "abc") { this.mode = action === "abc" ? "en" : action; return; }
    if (action === "bs") {
      this.backspaceComposition = pending;
      this.text = [...this.text].slice(0, -1).join("");
      if (pending) { this.letters = this.letters.slice(0, -1); this.query(); }
      return;
    }
    if (action === "clear") {
      if (pending || this.backspaceComposition) this.text = this.text.slice(0, this.text.length - this.letters.length);
      else this.text = "";
      this.letters = "";
      return this.query();
    }
    if (action === "ok") {
      if (pending && this.chinese && this.visible[0] && !this.plain) this.replaceComposition(this.visible[0].text);
      this.confirmed = true;
      return;
    }
    // 回车键往输入框里放一个换行（kInsert "\n"）。单行输入框（搜索、Wi-Fi 密码）不收换行，等于没按。
    if (action === "ret") {
      if (this.multiline) { this.letters = ""; this.text += "\n"; this.query(); }
      return;
    }
    let text = action === "space" ? " " : label;
    // 键帽在 ABC 时是大写，别的时候是小写；电脑键盘打进来的字母也照键帽的大小写。
    if (/^[a-zA-Z]$/.test(text)) text = this.uppercase ? text.toUpperCase() : text.toLowerCase();
    if (!this.plain && /^[a-zA-Z]$/.test(text)) {
      if (this.letters.length >= 63) return this.say(L("连续字母过长，请先选择候选词", "Too many letters. Select a candidate first."));
      if (!this.insert(text)) return;
      this.letters += text;
      return this.query();
    }
    if (pending && this.chinese && text === " ") return this.select(0);
    this.letters = "";
    this.refresh();
    this.insert(text);
  }
  clear() { this.letters = ""; this.backspaceComposition = false; this.text = ""; this.query(); }
  describe() {
    if (this.plain) return L("纯键盘：Wi-Fi 密码这类地方用，没有候选栏，大小写键在 z 左边。", "Plain keyboard: no candidate bar; shift key left of z.");
    const lang = this.chinese ? "中" : this.uppercase ? "ABC" : "abc";
    if (this.mode !== "en") return L(`符号布局（${this.mode === "sym" ? "?123" : "#+="}）。候选栏只跟组合串走。`, "Symbols layout.");
    if (!this.letters) return L(`语言键「${lang}」。没有组合串，候选栏收起。${this.lastPick ? `刚选了「${this.lastPick}」：官方没有联想，候选栏直接收起。` : ""}`, `Language key ${lang}. No composition; bar hidden.`);
    const total = this.pages.length;
    return L(`组合串「${this.letters}」打在输入框里。候选第 ${total} 组：${this.visible.map((v) => v.text).join(" ")}。「<」${this.prevOff ? "不可点" : "可点"}，「>」${this.nextOff ? "不可点" : "可点"}。${!state.imeDict ? "没有词库，只剩打进去的字母。" : ""}`,
      `Composition "${this.letters}" inline. Page ${total}.`);
  }
}

// Valet 固件键盘（搜书时：允许中文、默认中文、不是网址模式）。
const VALET_EN_WORDS = ["books", "book", "library", "calibre", "gutenberg", "opds", "feed", "catalog", "reader", "shelf", "admin", "user", "pass", "token", "auth", "api", "www.",
  "pride", "prejudice", "moby", "dick", "art", "war", "analects", "history", "science", "fiction", "philosophy", "classic", "novel", "poetry", "english",
  "world", "time", "life", "story", "love", "human", "nature", "future"];
class ValetIme {
  constructor() { this.reset(""); }
  // plain = 不允许中文的键盘（Wi-Fi 密码等，ScreenKeyboardEnableChinese 没调）：没有候选栏，没有中/英键。
  reset(text = "") { Object.assign(this, { text, py: "", cands: [], page: 0, assoc: false, zh: !this.plain, upper: false, mode: "en", toast: "", lastPick: "" }); }
  slots() { return this.zh ? 7 : 4; }
  pinyinCands() {
    const py = this.py, out = [];
    this.page = 0; this.assoc = false;
    if (!py) return (this.cands = out);
    if (state.imeDict) {
      // 有词库：和官方同一次查询，只取中文那部分（读音正好是这串的字词 → 以这串开头的词），英文留给英文模式。
      this.cands = IME_BLOCKS(py).filter((w) => !/^[a-z]+$/i.test(w));
      if (this.cands.length) return this.cands;
    }
    // 没有词库（或词库里没有这串）：固件编进的拼音表
    for (const [k, w] of Object.entries(SIM_PY_PHRASES)) if (k === py && !out.includes(w)) out.push(w);
    if (py.length >= 4) for (const [k, w] of Object.entries(SIM_PY_PHRASES)) if (out.length < 3 && k.startsWith(py) && k !== py && !out.includes(w)) out.push(w);
    for (const ch of SIM_PY_DICT[py] || "") if (!out.includes(ch)) out.push(ch);
    for (const [k, chars] of Object.entries(SIM_PY_DICT)) {
      if (out.length >= 42) break;
      if (k.startsWith(py) && k !== py) for (const ch of [...chars].slice(0, 4)) if (!out.includes(ch)) out.push(ch);
    }
    this.cands = out;
  }
  englishCands() {
    this.page = 0; this.assoc = false;
    const m = this.text.match(/([a-zA-Z]+)$/), prefix = m ? m[1].toLowerCase() : "";
    if (!prefix) { this.cands = ["the", "book", "art", "history", "science", "world", "story", "novel"]; return; }
    const fromDict = state.imeDict ? IME_BLOCKS(prefix).filter((w) => /^[a-z]+$/.test(w) && w !== prefix) : [];
    this.cands = [...fromDict, ...VALET_EN_WORDS.filter((w) => w.startsWith(prefix) && w !== prefix && !fromDict.includes(w))];
  }
  assocCands(word) {
    this.page = 0;
    const tail = [...word].pop() || "";
    this.cands = [...(SIM_PY_ASSOC[tail] || "")];
    this.assoc = this.cands.length > 0;
  }
  clearPy() { this.py = ""; this.cands = []; this.page = 0; this.assoc = false; }
  pick(slot) {
    const chosen = this.cands[this.page * this.slots() + slot];
    if (!chosen) return;
    this.lastPick = chosen;
    if (!this.zh) {
      const m = this.text.match(/([a-zA-Z]+)$/);
      let add = chosen;
      if (m && !/^[./:]|^http/.test(chosen) && chosen.startsWith(m[1].toLowerCase())) add = chosen.slice(m[1].length);
      this.text += add;
      return this.englishCands();
    }
    this.py = "";
    this.text += chosen;
    this.assocCands(chosen);
  }
  key(action, label = "") {
    if (this.plain) {
      if (action === "shift") this.upper = !this.upper;
      else if (action === "bs") this.text = [...this.text].slice(0, -1).join("");
      else if (action === "clear") this.text = "";
      else if (action === "space") this.text += " ";
      else if (action === "abc") this.mode = "en";
      else if (action === "sym" || action === "more") this.mode = action;
      else if (action === "ok") this.confirmed = true;
      else if (action === "char") this.text += /^[a-z]$/i.test(label) ? (this.upper ? label.toUpperCase() : label.toLowerCase()) : label;
      return;
    }
    if (action === "bs") {
      if (this.zh && this.py) { this.py = this.py.slice(0, -1); return this.pinyinCands(); }
      if (this.assoc) this.clearPy();
      this.text = [...this.text].slice(0, -1).join("");
      if (!this.zh) this.englishCands();
      return;
    }
    if (action === "clear") { this.clearPy(); this.text = ""; if (!this.zh) this.englishCands(); return; }
    if (action === "space") {
      if (this.zh && this.py) { if (this.cands.length) return this.pick(0); const raw = this.py; this.clearPy(); this.text += raw; return; }
      this.text += " ";
      if (!this.zh) this.englishCands();
      return;
    }
    if (action === "shift") {
      if (this.zh) { if (this.py) { const raw = this.py; this.clearPy(); this.text += raw; return; } this.zh = false; this.upper = true; return this.englishCands(); }
      this.upper = !this.upper;
      return;
    }
    if (action === "lang") {
      if (this.py) { const raw = this.py; this.clearPy(); this.text += raw; }
      this.zh = !this.zh; this.upper = false;
      if (!this.zh) this.englishCands(); else this.clearPy();
      return;
    }
    if (action === "abc") { this.mode = "en"; return; }
    if (action === "sym" || action === "more") { this.clearPy(); this.mode = action; return; }
    if (action === "ok") {
      if (this.zh && this.py) { if (this.cands.length) this.pick(0); else { const raw = this.py; this.clearPy(); this.text += raw; } }
      this.confirmed = true;
      return;
    }
    const ch = this.zh || !this.upper ? label.toLowerCase() : label.toUpperCase();
    if (this.zh && this.mode === "en" && /^[a-z]$/i.test(label)) {
      if (this.py.length < 12) { this.py += label.toLowerCase(); this.pinyinCands(); }
      return;
    }
    this.text += /^[a-z]$/i.test(label) ? ch : label;
    if (!this.zh) this.englishCands();
  }
  pageBy(dir) {
    const n = this.page + dir;
    if (n < 0 || n * this.slots() >= this.cands.length) return false;
    this.page = n;
    return true;
  }
  clear() { this.clearPy(); this.text = ""; if (!this.zh) this.englishCands(); }
  title() { return !this.zh ? "提示" : this.py ? this.py : this.assoc && this.cands.length ? "联想" : "拼音"; }
  describe() {
    if (this.plain) return "不带中文的键盘：没有候选栏，也没有中/英键，⇧ 切大小写。";
    if (this.mode !== "en") return "符号布局：候选栏收起，拼音清空。";
    const shown = this.cands.slice(this.page * this.slots(), this.page * this.slots() + this.slots()).join(" ");
    if (!this.zh) return `英文：候选栏左边写「提示」，按框里末尾的单词补全：${shown || "（没有）"}。`;
    if (this.py) return `拼音「${this.py}」放在候选栏左边，还没进输入框。候选来自${state.imeDict ? " SD 卡词库" : "固件里的拼音表（没有词库时退回这里）"}。第 ${this.page + 1} 页：${shown}。`;
    if (this.assoc) return `刚选了「${this.lastPick}」：按最后一个字联想下一个字：${shown}。`;
    return "中文：候选栏一直在，没打字时左边写「拼音」。";
  }
}

const classicIme = new UpstreamIme(80);
const wifiIme = new UpstreamIme(63);
wifiIme.plain = true;
function openWifiPassword(ssid) {
  wifiIme.reset();
  state.wifiPasswordSsid = ssid;
  render();
}
function closeWifiPassword() {
  const ssid = state.wifiPasswordSsid;
  state.wifiPasswordSsid = "";
  wifiIme.reset();
  render();
  return ssid;
}
function wifiPasswordHtml() {
  if (!state.wifiPasswordSsid) return "";
  return `<div class="sim-wifi-password"><div><b>${esc(state.wifiPasswordSsid)}</b><p>${"•".repeat(wifiIme.text.length) || L("请输入 Wi-Fi 密码", "Enter the Wi-Fi password")}</p><button class="u-btn" data-wifi-password-close>${L("取消", "Cancel")}</button></div>${imeUpstreamHtml(wifiIme, "wifi-password")}</div>`;
}


// ── 画键盘 ───────────────────────────────────────────────────────────────
// 官方四行键盘：高 = 屏高 × 13/40，键距 UiSx(7)，第二行缩到 90.5% 居中，第三行两端的键 1.48 倍宽，
// 第四行「?123」「Space」「✓」按 170 : 480 : 200 分（符号布局 170 : 170 : 480 : 200）。
function upstreamLayout(e) {
  const keys = [];
  const put = (i, label, action) => { keys[i] = { label, action }; };
  const chars = (row, text) => [...text].forEach((c, col) => put(row * 10 + col, c, "char"));
  if (e.mode === "en") {
    const up = e.uppercase;
    chars(0, up ? "QWERTYUIOP" : "qwertyuiop");
    chars(1, up ? "ASDFGHJKL" : "asdfghjkl");
    chars(2, up ? " ZXCVBNM" : " zxcvbnm");
    put(20, e.plain ? "" : e.chinese ? L("中", "CN") : e.uppercase ? "ABC" : "abc", e.plain ? "shift" : "lang");
    put(28, "", "bs");
    put(30, "?123", "sym"); put(31, "Space", "space"); put(32, "", "ret"); put(33, "", "ok");   // 2.0.90：勾左边多一个回车键
  } else {
    const more = e.mode === "more";
    chars(0, more ? "[]{}<>^*+=" : "1234567890");
    chars(1, more ? "_\\|~`%" : "-/:;()$&@");
    chars(2, ".,?!'\"#");
    put(27, "", "bs");
    put(30, "abc", "abc"); put(31, more ? "123" : "#+=", more ? "sym" : "more"); put(32, "Space", "space"); put(33, "", "ret"); put(34, "", "ok");
  }
  return keys;
}
const IME_ICONS = {
  ok: '<svg viewBox="0 0 26 20"><path d="M1 11l7 8L25 1"/></svg>',
  ret: '<svg viewBox="0 0 25 22"><path d="M8 1h14v12H3"/><path d="M10 6l-7 7 7 7"/></svg>',
  bs: '<svg viewBox="0 0 30 21"><path d="M1 10.5L9.5 1H29v19H9.5z"/><path d="M14 5.5l9 10M23 5.5l-9 10"/></svg>',
  shift: '<svg viewBox="0 0 25 25"><path d="M1 12.5L12.5 1 24 12.5h-7V24H8V12.5z"/></svg>',
};
function upstreamKeyboardHtml(e, host) {
  const W = 246 - 2 * 17 * IME_SCALE, H = 1216 * 13 / 40 * IME_SCALE - 12 * IME_SCALE, gap = 10 * IME_SCALE;
  const keyH = (H - gap * 3) / 4;
  const keys = upstreamLayout(e);
  let html = "";
  for (let r = 0; r < 4; r++) {
    const row = [];
    for (let c = 0; c < 10; c++) { const k = keys[r * 10 + c]; if (!k) break; row.push([c, k]); }
    if (!row.length) continue;
    const weights = row.map(([c]) => {
      if (r === 2 && e.mode === "en" && (c === 0 || c === 8)) return 148;
      if (r === 2 && c === 7 && e.mode !== "en") return 148;
      if (r === 3) { const space = e.mode === "en" ? 1 : 2; return c < space ? 170 : c === space ? 480 : 200; }
      return 100;
    });
    const total = weights.reduce((a, b) => a + b, 0);
    const inset = r === 1 || (r === 2 && e.mode !== "en");
    const rowW = inset ? W * 0.905 : W;
    const usable = rowW - gap * (row.length - 1);
    let sum = 0;
    row.forEach(([c, k], i) => {
      const left = usable * sum / total;
      sum += weights[i];
      const w = usable * sum / total - left;
      const x = (W - rowW) / 2 + left + i * gap, y = r * (keyH + gap);
      const shiftOn = k.action === "shift" && e.uppercase;
      html += `<button class="uk-key${shiftOn ? " on" : ""}" data-ime="${host}" data-ime-key="${k.action}" data-ime-label="${esc(k.label)}" style="left:${x.toFixed(1)}px;top:${y.toFixed(1)}px;width:${w.toFixed(1)}px;height:${keyH.toFixed(1)}px">${IME_ICONS[k.action] || esc(k.label)}</button>`;
    });
  }
  return `<div class="uk-board" style="height:${(H + 12 * IME_SCALE).toFixed(1)}px"><div class="uk-keys" style="height:${H.toFixed(1)}px">${html}</div></div>`;
}
function imeUpstreamHtml(e, host) {
  const bar = e.letters && !e.plain ? `<div class="uk-cands"><button class="uk-pg" data-ime="${host}" data-ime-page="-1"${e.prevOff ? ' aria-disabled="true"' : ""}>&lt;</button>
    <div class="uk-words">${e.visible.map((v, i) => `<button data-ime="${host}" data-ime-cand="${i}" style="font-size:${(v.px * IME_SCALE).toFixed(2)}px">${esc(v.text)}</button>`).join("")}</div>
    <button class="uk-pg" data-ime="${host}" data-ime-page="1"${e.nextOff ? ' aria-disabled="true"' : ""}>&gt;</button></div>` : "";
  return `<div class="uk-root" data-ime-root="${host}">${bar}${upstreamKeyboardHtml(e, host)}</div>${e.toast ? `<div class="toast">${esc(e.toast)}</div>` : ""}`;
}

// Valet 外观：和 library.js 的 renderSearchKbOverlay 同一套画法（候选栏、⇧、⌫、?123、斜切中/英、空格、✓）。
function imeValetHtml(e, host) {
  const slots = e.slots();
  const shown = e.cands.slice(e.page * slots, e.page * slots + slots);
  const btn = (attrs, inner, style = "") => `<button data-ime="${host}" ${attrs} style="height:26px;border:1px solid #000;border-radius:4px;background:#fff;font-size:11px;font-weight:600;cursor:pointer;${style}">${inner}</button>`;
  const candBar = e.mode === "en" && !e.plain ? `<div style="display:flex;align-items:center;border:1px solid #000;border-radius:4px;height:26px;padding:0 6px;margin-bottom:4px;font-size:11px;gap:4px">
    <span style="width:36px;font-weight:700;overflow:hidden;color:#444">${esc(e.title())}</span>
    <div style="flex:1;display:flex;justify-content:space-around;overflow:hidden">${shown.map((c, i) => `<button data-ime="${host}" data-ime-cand="${i}" style="border:0;background:none;font-size:${e.zh ? "12px" : "11px"};font-weight:700;cursor:pointer;padding:2px 4px;white-space:nowrap">${esc(c)}</button>`).join("")}</div>
    ${e.page > 0 ? btn('data-ime-page="-1"', "&lt;", "height:auto;font-size:10px;padding:0 4px;border-radius:3px") : ""}
    ${(e.page + 1) * slots < e.cands.length ? btn('data-ime-page="1"', "&gt;", "height:auto;font-size:10px;padding:0 4px;border-radius:3px") : ""}
  </div>` : "";
  const up = (!e.zh || e.plain) && e.upper;
  const row = (chars) => `<div style="display:flex;gap:3px;justify-content:center;margin-bottom:3px">${[...chars].map((c) => btn(`data-ime-key="char" data-ime-label="${esc(c)}"`, esc(c), "flex:1")).join("")}</div>`;
  let keys;
  if (e.mode === "en") {
    keys = `${row(up ? "QWERTYUIOP" : "qwertyuiop")}${row(up ? "ASDFGHJKL" : "asdfghjkl")}
    <div style="display:flex;gap:3px;margin-bottom:3px">${btn('data-ime-key="shift"', "⇧", `width:34px;font-weight:400;${up ? "border-width:2px" : ""}`)}${[...(up ? "ZXCVBNM" : "zxcvbnm")].map((c) => btn(`data-ime-key="char" data-ime-label="${c}"`, c, "flex:1")).join("")}${btn('data-ime-key="bs"', "⌫", "width:34px;font-weight:400")}</div>
    <div style="display:flex;gap:3px">${btn('data-ime-key="sym"', "?123", "width:42px;font-size:10px;font-weight:400")}${e.plain ? `${btn('data-ime-key="space"', "Space", "flex:1;font-size:10px;font-weight:400")}${btn('data-ime-key="ok"', "✓", "width:46px;border-width:1.5px;font-size:12px;font-weight:700")}</div>` : `
      <button data-ime="${host}" data-ime-key="lang" style="position:relative;width:50px;height:26px;border:1px solid #000;border-radius:4px;background:#fff;padding:0;overflow:hidden;cursor:pointer;display:flex;align-items:center;justify-content:space-around">
        <span style="position:absolute;inset:0;background:#000;clip-path:${e.zh ? "polygon(0 0, 58% 0, 42% 100%, 0 100%)" : "polygon(58% 0, 100% 0, 100% 100%, 42% 100%)"}"></span>
        <svg viewBox="0 0 50 26" style="position:absolute;inset:0;width:100%;height:100%;pointer-events:none"><line x1="29" y1="0" x2="21" y2="26" stroke="#000" stroke-width="1"/></svg>
        <span style="position:relative;z-index:1;color:${e.zh ? "#fff" : "#000"};font-size:${e.zh ? "12px" : "9.5px"};font-weight:${e.zh ? "800" : "600"};line-height:1;pointer-events:none">中</span>
        <span style="position:relative;z-index:1;color:${e.zh ? "#000" : "#fff"};font-size:${e.zh ? "9.5px" : "12px"};font-weight:${e.zh ? "600" : "800"};line-height:1;pointer-events:none">英</span>
      </button>${btn('data-ime-key="space"', e.zh ? "空格" : "Space", "flex:1;font-size:10px;font-weight:400")}${btn('data-ime-key="ok"', "✓", "width:46px;border-width:1.5px;font-size:12px;font-weight:700")}</div>`}`;
  } else {
    const more = e.mode === "more";
    keys = `${row(more ? "[]{}<>^*+=" : "1234567890")}${row(more ? "_\\|~`%" : "-/:;()$&@")}
    <div style="display:flex;gap:3px;margin-bottom:3px;justify-content:center">${[...".,?!'\"#"].map((c) => btn(`data-ime-key="char" data-ime-label="${esc(c)}"`, esc(c), "flex:1")).join("")}${btn('data-ime-key="bs"', "⌫", "width:34px;font-weight:400")}</div>
    <div style="display:flex;gap:3px">${btn('data-ime-key="abc"', "abc", "width:42px;font-size:10px;font-weight:400")}${btn(`data-ime-key="${more ? "sym" : "more"}"`, more ? "123" : "#+=", "width:42px;font-size:10px;font-weight:400")}${btn('data-ime-key="space"', "Space", "flex:1;font-size:10px;font-weight:400")}${btn('data-ime-key="ok"', "✓", "width:46px;border-width:1.5px;font-size:12px;font-weight:700")}</div>`;
  }
  return `<div class="vk-root" data-ime-root="${host}" style="position:absolute;left:0;right:0;bottom:0;background:#fff;border-top:1.5px solid #000;padding:8px 12px;z-index:25">${candBar}${keys}</div>${e.toast ? `<div class="toast">${esc(e.toast)}</div>` : ""}`;
}

// ── 查看器（页面外框的「输入法」按钮，或 ?demo=ime）──────────────────────────
const IME_STATES = [
  ["empty", "空", "刚打开：没有组合串。官方不显示候选栏；Valet 候选栏一直在，左边写「拼音」。"],
  ["typing", "输入拼音中", "打 zhong。官方字母进输入框、候选栏按宽度排字和词，最后是打进去的字母；Valet 拼音放在候选栏左边。"],
  ["paging", "候选翻页", "打 shi 再点「>」。官方按宽度分组，「<」回上一组；Valet 一页 7 个。"],
  ["assoc", "联想", "打 san 选第一个。官方没有联想，候选栏收起；Valet 按「三」给下一个字。"],
  ["english", "英文补全", "切到英文打 bo。官方：bo 在最前，后面是以 bo 开头的英文；Valet 按末尾单词补全。"],
  ["upper", "ABC 大写", "官方语言键再点一次是 ABC：键帽和候选都大写。Valet 按 ⇧。"],
  ["symbols", "符号", "?123 布局，再点 #+= 是扩展符号。"],
  ["nodict", "无词库", "SD 卡里没有 fonts_ime：官方一打开就提示词表不可用，候选只剩字母；Valet 不提示，退回固件里的拼音表，照样能打中文。"],
  ["plain", "纯键盘", "官方不带拼音的键盘（Wi-Fi 密码等）：没有候选栏，z 左边是大小写键。"],
];
const ImeViewer = {
  el: null, up: new UpstreamIme(80), valet: new ValetIme(), current: "empty",
  open(scenario = "empty") {
    if (!this.el) this.build();
    this.el.hidden = false;
    document.body.classList.add("ime-open");
    this.run(scenario);
  },
  close() {
    if (!this.el) return;
    this.el.hidden = true;
    document.body.classList.remove("ime-open");
  },
  isOpen() { return Boolean(this.el && !this.el.hidden); },
  build() {
    const el = document.createElement("div");
    el.className = "ime-viewer";
    el.setAttribute("role", "dialog");
    el.setAttribute("aria-label", "输入法查看器");
    el.innerHTML = `<div class="ime-card"><header><b>输入法</b><span>官方 2.0.90 的拼音键盘和 Valet 的键盘，用同一串按键比较。点键盘上的键，或者直接用电脑键盘打字（Tab = 语言键，Enter = ✓，Shift+Backspace = 长按删除清空，← → = 候选翻页，Esc = 关闭）。</span><button class="ime-x" data-ime-close aria-label="关闭">×</button></header>
      <div class="ime-tools"><label><input type="checkbox" data-ime-dict> SD 卡有 fonts_ime 词库</label><button data-ime-reset>清空重来</button></div>
      <div class="ime-body"><div class="ime-screens"></div><aside class="ime-states"><h3>状态</h3><div class="ime-state-list">${IME_STATES.map(([id, name, note]) => `<button data-ime-state="${id}"><b>${name}</b><span>${note}</span></button>`).join("")}</div></aside></div></div>`;
    document.body.appendChild(el);
    this.el = el;
    el.addEventListener("click", (e) => {
      const t = e.target;
      if (t === el || t.closest("[data-ime-close]")) return this.close();
      const st = t.closest("[data-ime-state]");
      if (st) return this.run(st.dataset.imeState);
      if (t.closest("[data-ime-reset]")) return this.run(this.current === "nodict" || this.current === "plain" ? this.current : "empty");
    });
    el.querySelector("[data-ime-dict]").addEventListener("change", (e) => {
      state.imeDict = e.target.checked;
      this.run(state.imeDict && this.current === "nodict" ? "typing" : this.current);
    });
  },
  // 每个状态都从头开始，按同样的键走到那里（两边各按各的键位）。
  run(id) {
    this.current = id;
    // 「无词库」把 SD 卡上的词库拿掉；别的状态沿用上面勾选框的选择，可以看没有词库时每一步什么样。
    if (id === "nodict") state.imeDict = false;
    const up = this.up, va = this.valet;
    up.plain = id === "plain";
    va.plain = id === "plain";
    up.reset("");
    up.lastPick = "";
    va.reset("");
    const type = (s) => [...s].forEach((c) => { up.key("char", c); va.key("char", c); });
    if (id === "typing" || id === "nodict") type("zhong");
    if (id === "paging") { type("shi"); up.page(1); va.pageBy(1); }
    if (id === "assoc") { type("san"); up.select(0); va.pick(0); }
    if (id === "english") { up.key("lang"); va.key("lang"); type("bo"); }
    if (id === "upper") { up.key("lang"); up.key("lang"); va.key("lang"); va.key("shift"); type("bo"); }
    if (id === "symbols") { up.key("sym"); va.key("sym"); }
    if (id === "plain") { up.key("shift"); va.key("shift"); type("m"); up.key("shift"); va.key("shift"); type("etalio"); }
    this.draw();
  },
  screenHtml(kind) {
    const up = kind === "up";
    const e = up ? this.up : this.valet;
    const text = e.text;
    const field = up
      ? `<div class="u-search focus">${e.plain ? "" : shelfLens()}<span class="u-search-text">${text ? esc(text) : ""}<i class="u-caret"></i>${text ? "" : `<em>${e.plain ? "密码" : L("搜索全部书籍", "Search all books")}</em>`}</span>${text ? '<span class="u-clear"></span>' : ""}</div>`
      : `<div style="display:flex;align-items:center;gap:6px;margin:8px 10px;height:28px;border:1.5px solid #000;border-radius:4px;padding:0 8px;font-size:11px;font-weight:600">${text ? esc(text) : `<span style="color:#888;font-weight:400">${e.plain ? "密码" : "书名、作者或拼音首字母"}</span>`}<i style="width:1.5px;height:14px;background:#000"></i></div>`;
    const barHtml = `<div class="bar"><i class="sig"><b></b><b></b><b></b><b></b></i><span class="c">10:48</span><span class="right"><span class="pct">${state.battery}%</span><i class="batt" data-fill="3"></i></span></div>`;
    const head = up ? `<div class="shelf-head ime-head"><b>${e.plain ? "Metalio-Home" : L("我的书架", "My bookshelf")}</b></div>` : `<div class="ime-vhead">${e.plain ? "Metalio-Home" : "搜书"}</div>`;
    const kb = up ? imeUpstreamHtml(e, "view-up") : imeValetHtml(e, "view-valet");
    return `<div class="ime-screen-wrap"><p class="ime-label">${up ? "官方设计 · 2.0.90" : "新设计 · Valet 固件"}</p>
      <div class="ime-shell"><div class="panel ime-screen${up ? "" : " is-valet"}">${barHtml}${head}${field}${kb}</div></div><p class="ime-now">${esc(e.describe())}</p></div>`;
  },
  draw() {
    if (!this.el) return;
    this.el.querySelector("[data-ime-dict]").checked = state.imeDict;
    this.el.querySelectorAll("[data-ime-state]").forEach((b) => b.classList.toggle("on", b.dataset.imeState === this.current));
    this.el.querySelector(".ime-screens").innerHTML = this.screenHtml("up") + this.screenHtml("valet");
  },
  engine(host) { return host === "view-up" ? this.up : host === "view-valet" ? this.valet : host === "shelf" ? classicIme : host === "wifi-password" ? wifiIme : null; },
};
function imeRedraw() {
  if (ImeViewer.isOpen()) ImeViewer.draw();
  if (!isV2() && state.screen === "shelf" && state.shelfSearch) render();
}

// 按键：官方的字符键、空格、退格按下就上屏，切换和确认等松手（screen_keyboard.cc）。长按退格 = 清空。
let imeHold = null;
function imeApply(host, fn) {
  const e = ImeViewer.engine(host);
  if (!e) return;
  fn(e);
  if (host === "shelf" && e.confirmed) { e.confirmed = false; closeShelfSearch(true); return render(); }
  if (host === "wifi-password") {
    if (e.confirmed && e.text) {
      const ssid = closeWifiPassword();
      return toast(L(`已连接 ${ssid}（模拟）`, `Connected to ${ssid} (demo)`));
    }
    e.confirmed = false;
    return render();
  }
  e.confirmed = false;
  if (host === "shelf") render(); else ImeViewer.draw();
}
function imePress(target) {
  const host = target.dataset.ime;
  const key = target.dataset.imeKey;
  if (key) {
    const label = target.dataset.imeLabel || "";
    if (key === "bs") {
      imeApply(host, (e) => e.key("bs"));
      imeHold = setTimeout(() => { imeHold = null; imeApply(host, (e) => e.key("clear")); }, 400);
      return;
    }
    if (key === "char" || key === "space") return imeApply(host, (e) => e.key(key, label));
    return imeApply(host, (e) => e.key(key, label));
  }
  if (target.dataset.imeCand !== undefined) return imeApply(host, (e) => (e.select ? e.select(Number(target.dataset.imeCand)) : e.pick(Number(target.dataset.imeCand))));
  if (target.dataset.imePage !== undefined) return imeApply(host, (e) => (e.page instanceof Function ? e.page(Number(target.dataset.imePage)) : e.pageBy(Number(target.dataset.imePage))));
}
function imePointerDown(ev) {
  const t = ev.target.closest("[data-ime]");
  if (!t) return;
  ev.preventDefault();
  ev.stopPropagation();
  t.classList.add("down");
  imePress(t);
}
function imePointerUp() { if (imeHold) { clearTimeout(imeHold); imeHold = null; } }
// 设备屏幕上（书架搜索）和查看器里都用 pointerdown；吃掉 click，免得 touch.js 再处理一次。
panel.addEventListener("pointerdown", imePointerDown, true);
document.addEventListener("pointerdown", (ev) => { if (ImeViewer.isOpen() && ev.target.closest(".ime-viewer [data-ime]")) imePointerDown(ev); }, true);
document.addEventListener("pointerup", imePointerUp);
panel.addEventListener("click", (ev) => { if (ev.target.closest("[data-ime]")) { ev.stopImmediatePropagation(); ev.preventDefault(); } }, true);

// 电脑键盘：输入法开着时打字进输入法，不再当设备按键（A、W、S、P、M、← →）。
function imeActiveHosts() {
  if (ImeViewer.isOpen()) return ["view-up", "view-valet"];
  if (state.wifiPasswordSsid && !state.off && !state.standby) return ["wifi-password"];
  if (!isV2() && state.screen === "shelf" && state.shelfSearch && !state.off && !state.standby) return ["shelf"];
  return [];
}
const imeKeyTarget = simRoot === document ? window : simRoot;
imeKeyTarget.addEventListener("keydown", (ev) => {
  const hosts = imeActiveHosts();
  if (!hosts.length || ev.metaKey || ev.ctrlKey && ev.key !== "Backspace") return;
  if (ev.target.closest?.("input, textarea, select")) return;
  const k = ev.key;
  let handled = true;
  for (const host of hosts) {
    if (k === "Escape") { if (host === "shelf") closeShelfSearch(false); else if (host === "wifi-password") closeWifiPassword(); else ImeViewer.close(); break; }
    if (k === "Backspace") imeApply(host, (e) => e.key(ev.shiftKey || ev.altKey || ev.ctrlKey ? "clear" : "bs"));
    else if (k === "Enter") imeApply(host, (e) => e.key("ok"));
    else if (k === " ") imeApply(host, (e) => e.key("space"));
    else if (k === "Tab") imeApply(host, (e) => e.key(e.plain ? "shift" : "lang"));
    else if (k === "ArrowLeft" || k === "ArrowRight") imeApply(host, (e) => (e instanceof UpstreamIme ? e.page(k === "ArrowLeft" ? -1 : 1) : e.pageBy(k === "ArrowLeft" ? -1 : 1)));
    else if (/^[a-zA-Z]$/.test(k)) imeApply(host, (e) => e.key("char", e instanceof UpstreamIme ? (e.uppercase ? k.toUpperCase() : k.toLowerCase()) : k.toLowerCase()));
    else if (k.length === 1) imeApply(host, (e) => e.key("char", k));
    else handled = false;
  }
  if (handled) { ev.preventDefault(); ev.stopImmediatePropagation(); }
}, true);
imeKeyTarget.addEventListener("keyup", (ev) => {
  if (imeActiveHosts().length && (ev.key.length === 1 || ["Backspace", "Enter", "Tab", "ArrowLeft", "ArrowRight", "Escape"].includes(ev.key))) ev.stopImmediatePropagation();
}, true);

simRoot.querySelector("[data-ime-open]")?.addEventListener("click", () => ImeViewer.open(state.imeDict ? "empty" : "nodict"));
