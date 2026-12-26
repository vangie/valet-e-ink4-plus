const {chromium}=require('playwright');
const path=require('node:path');
const {pathToFileURL}=require('node:url');
const assert=require('node:assert/strict');
const SIM=pathToFileURL(path.resolve(__dirname,'../../sim/index.html')).href;
(async()=>{
 const browser=await chromium.launch({...(process.env.VALET_CHROME ? {executablePath:process.env.VALET_CHROME} : {}),headless:true});
 try {
 // ── 两个页签共用的官方能力：云服务只有官方 + 自建、黑色深度回退、VCOM ──
 for(const design of ['classic','v2']) {
  const page=await browser.newPage({viewport:{width:1100,height:1050}});
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await page.goto(SIM);
  await page.click(`[data-design="${design}"]`);
  await page.evaluate(()=>{state.screen='settings';state.settingsScreen='talk';state.settingsTab='talk';render()});
  if (design === 'classic') assert.match(await page.locator('#panel').innerText(), /百问AI/);
  else assert.match(await page.locator('#panel').innerText(), /助理/);
  await page.evaluate(()=>{state.lang='en';render()});
  assert.match(await page.locator('#panel').innerText(), design === 'classic' ? /Baiwen AI/ : /assistant/i);
  await page.evaluate(()=>{state.lang='zh';state.settingsScreen='screen';state.settingsTab='screen';render()});
  assert.equal(await page.locator('[data-black-depth]').count(),3);
  await page.locator('[data-refresh-count="20"]').click();
  assert.equal(await page.evaluate(()=>Number(state.refreshCount)),20);
  await page.locator('[data-black-depth="deep"]').click();
  assert.equal(await page.evaluate(()=>state.blackDepth),'deep');
  if (design === 'v2') {
   await page.evaluate(()=>{state.settingsScreen='read';state.settingsTab='read';render()});
   assert.equal(await page.locator('[data-shake-turn="on"]').count(),1);
   await page.locator('[data-shake-turn="on"]').click();
   await page.locator('[data-shake-level="5"]').click();
   assert.equal(await page.evaluate(()=>state.shakeTurn),true);
   assert.equal(await page.evaluate(()=>state.shakeLevel),5);
   await page.evaluate(()=>{state.vcomRead=true;state.settingsScreen='screen';state.settingsTab='screen';render()});
  } else {
   // 测试页（2.0.85 起：测试模式六项 + 系统操作）
   await page.evaluate(()=>{state.settingsTab='test';render()});
   assert.deepEqual(await page.locator('[data-diagnostic]').evaluateAll(x=>x.map(b=>b.dataset.diagnostic)),['auto','touch','battery','aging','display','margin']);
   await page.locator('[data-diagnostic="auto"]').click();
   assert.match(await page.locator('#panel').innerText(),/蓝牙芯片版本/);
   await page.locator('[data-vcom-query]').click();assert.equal(await page.evaluate(()=>state.vcomRead),true);
   await page.locator('[data-wifi-test]').click();assert.equal(await page.evaluate(()=>state.wifiTest),true);
   await page.evaluate(()=>chin(-1));assert.equal(await page.evaluate(()=>state.wifiTest),false);
   assert.equal(await page.evaluate(()=>state.diagnostic),'auto');
   await page.locator('[data-diagnostic="ui"]').click();assert.equal(await page.evaluate(()=>state.diagnostic),'ui');
   await page.locator('[data-diagnostic-close]').click();
   await page.locator('[data-device-off]').click();assert.equal(await page.evaluate(()=>state.off),true);
   await page.evaluate(()=>powerOn());await page.waitForTimeout(1000);
   assert.equal(await page.evaluate(()=>state.off),false);
   await page.evaluate(()=>{state.screen='settings';state.settingsTab='test';render()});
   await page.locator('[data-device-restart]').click();await page.waitForTimeout(1000);
   assert.equal(await page.evaluate(()=>state.screen),'home');
   await page.evaluate(()=>{state.screen='settings';state.settingsTab='screen';render()});
  }
  assert.equal(await page.locator('[data-black-depth]').count(),0);assert.match(await page.locator('#panel').innerText(),/1200 mV/);
  await page.waitForTimeout(500);
  if(process.env.VALET_SCREENSHOTS) await page.screenshot({path:path.join(process.env.VALET_SCREENSHOTS,`upstream-${design}.png`)});
  assert.deepEqual(errors,[]);await page.close();
 }

 // ── 原始设计 = 官方 2.0.90 ──
 {
  const page=await browser.newPage({viewport:{width:1100,height:1050}});
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await page.goto(SIM);
  await page.click('[data-design="classic"]');
  const ev=(f,a)=>page.evaluate(f,a);
  const text=()=>page.locator('#panel').innerText();
  assert.deepEqual(await ev(()=>({...UPSTREAM})),{sourceVersion:'2.0.94',sourceCommit:'8c3359f45a3ce88080d84ea584dce69afa112ff4',releaseVersion:'2.0.95',prototypeVersion:'2.0.94',prototypeBasis:'source-verified',awaitingSource:['2.0.95']});
  // 设置首页：四组、十八项，顺序照 ShowHome()；整屏翻，顶上再按上页离开设置
  await ev(()=>jumpTo('settings'));
  assert.deepEqual(await page.locator('.u-cap').allInnerTexts(),['连接','显示','使用偏好','系统']);
  // 2.0.93：设置首页 tab 顺序，来电标签名改为「来电与通知」
  assert.deepEqual(await page.locator('[data-u-tab]').evaluateAll(x=>x.map(b=>b.dataset.uTab)),['wifi','bt','cell','pager','theme','font','light','screen','haptic','incoming','keys','talk','power','lang','datetime','test','log','about']);
  assert.match(await page.locator('[data-u-tab="incoming"]').innerText(),/来电与通知/,'2.0.93 renames incoming tab');
  await ev(()=>chin(1));assert.ok(await ev(()=>document.querySelector('[data-u-pane]').scrollTop>0),'settings home pages down');
  await ev(()=>chin(-1));assert.equal(await ev(()=>document.querySelector('[data-u-pane]').scrollTop),0);
  await ev(()=>chin(-1));assert.notEqual(await ev(()=>state.screen),'settings');
  // 日期与时间（2.0.90）：自动校准开着不能手动改；关掉后加减，越界绕回；时区列表滚到当前一项
  await ev(()=>jumpTo('settings'));await page.locator('[data-u-tab="datetime"]').click();
  assert.match(await text(),/2026年11月17日 10:48/);assert.match(await text(),/UTC\+08:00 \(北京时间\)/);
  await page.locator('[data-dt-open="time"]').click();assert.equal(await ev(()=>state.toast),'关闭自动校准后可设置');assert.equal(await ev(()=>state.dtView),'');
  await page.locator('[data-dt-auto]').click();assert.equal(await page.locator('[data-dt-auto]').getAttribute('aria-checked'),'false');
  await page.locator('[data-dt-open="time"]').click();assert.equal(await page.locator('[data-dt-step]').count(),10);
  await page.locator('[data-dt-step="1:1"]').click();await page.locator('[data-dt-step="1:1"]').click();
  assert.deepEqual(await page.locator('[data-dt-field]').allInnerTexts(),['2026','01','17','10','48'],'month wraps 12 → 1');
  await page.locator('[data-dt-step="2:-1"]').click();await page.locator('[data-dt-step="1:1"]').click();await page.locator('[data-dt-step="2:1"]').click();
  await ev(()=>{state.dtUtc=Date.UTC(2026,0,31,2,48)});await page.locator('[data-dt-step="1:1"]').click();
  assert.equal(await page.locator('[data-dt-field="2"]').innerText(),'28','day clamps to the end of February');
  await page.locator('[data-u-back]').click();assert.equal(await ev(()=>[state.settingsTab,state.dtView].join()),'datetime,');
  await page.locator('[data-dt-sync]').click();assert.equal(await ev(()=>state.toast),'校准时间成功');
  await page.locator('[data-dt-open="tz"]').click();assert.equal(await page.locator('[data-dt-tz]').count(),38);
  assert.ok(await ev(()=>document.querySelector('[data-u-pane]').scrollTop>0),'time zone list scrolls to the current row');
  await page.locator('[data-dt-tz="540"]').click();assert.equal(await page.locator('.u-radio.on').innerText(),'UTC+09:00');
  await ev(()=>chin(-1));assert.equal(await ev(()=>state.dtView),'tz','previous key pages the long list first');
  await page.locator('[data-u-back]').click();assert.match(await text(),/2026年11月17日 11:48/,'local time follows the time zone');
  await page.locator('[data-dt-open="tz"]').click();await page.locator('[data-dt-tz="480"]').click();
  await page.locator('[data-u-back]').click();await page.locator('[data-u-back]').click();assert.equal(await ev(()=>state.settingsTab),'home');
  // 来电设置（2.0.90）：两个开关、铃声列表；首页右侧写当前铃声
  await page.locator('[data-u-tab="incoming"]').click();
  assert.deepEqual(await page.locator('.u-toggle').evaluateAll(x=>x.map(b=>b.getAttribute('aria-checked'))),['true','true']);
  await page.locator('[data-ring-open]').click();assert.equal(await page.locator('.u-head b').innerText(),'来电铃声');
  assert.deepEqual(await page.locator('[data-ring]').allInnerTexts(),['无','Marimba','Old Phone']);
  await page.locator('[data-ring="Marimba.mp3"]').click();await page.locator('[data-u-back]').click();
  assert.equal(await page.locator('.u-head b').innerText(),'来电');assert.match(await text(),/Marimba/);
  await page.locator('[data-ring-vibe]').click();assert.equal(await ev(()=>state.ringVibe),false);
  await page.locator('[data-u-back]').click();assert.match(await page.locator('[data-u-tab="incoming"]').innerText(),/Marimba/);
  // 电源：待机自动关机四档，默认 30 分钟
  await ev(()=>{state.link='wifi';jumpTo('settings')});await page.locator('[data-u-tab="wifi"]').click();
  await page.locator('[data-wjoin]').first().click();
  await page.locator('[data-ime="wifi-password"][data-ime-label="a"]').dispatchEvent('pointerdown');
  assert.equal(await page.locator('.sim-wifi-password p').innerText(), '•');
  await page.locator('[data-ime="wifi-password"][data-ime-key="ok"]').dispatchEvent('pointerdown');
  assert.equal(await page.locator('.sim-wifi-password').count(), 0);
  await ev(()=>jumpTo('settings'));await page.locator('[data-u-tab="power"]').click();
  assert.deepEqual(await page.locator('[data-u-standbyoff]').evaluateAll(x=>x.map(b=>b.dataset.uStandbyoff)),['1800','3600','10800','86400']);
  assert.equal(await page.locator('[data-u-standbyoff].on').getAttribute('data-u-standbyoff'),'1800');
  await page.locator('[data-u-standbyoff="86400"]').click();assert.equal(await ev(()=>state.standbyOff),86400);
  assert.match(await text(),/充电电流/);
  await page.locator('[data-u-back]').click();assert.equal(await ev(()=>state.settingsTab),'home');
  // 按键与手势
  await page.locator('[data-u-tab="keys"]').click();
  assert.equal(await page.locator('[data-u-gesture]').getAttribute('aria-checked'),'true');
  assert.deepEqual(await page.locator('[data-u-keyedit]').evaluateAll(x=>x.map(b=>b.dataset.uKeyedit)),['volUp','volDown','boot','power','prev','next','home']);
  await page.locator('[data-u-keyedit="boot"]').click();assert.equal(await ev(()=>state.screen),'keyedit');
  const on=()=>page.locator('.u-opt.on[data-u-act]').evaluateAll(x=>x.map(b=>b.textContent.trim()));
  assert.deepEqual(await on(),['阅读设置','打断播报']);
  assert.equal(await page.locator('[data-u-act="21"]').innerText(),'拒接来电','2.0.90 adds the reject-call action');
  assert.equal(await page.locator('[data-u-act="15"]').getAttribute('aria-disabled'),'true','hold to record needs a long press');
  await page.locator('[data-u-press="long"]').click();assert.deepEqual(await on(),['快捷进入AI应用','按住录音']);
  await ev(()=>back());assert.equal(await ev(()=>state.screen),'settings');assert.equal(await ev(()=>state.settingsTab),'keys');
  // 必留：电源键短按去掉退出待机 → 提示，不改
  await page.locator('[data-u-keyedit="power"]').click();await page.locator('[data-u-act="11"]').click();
  assert.equal(await ev(()=>state.toast),'请先将退出待机绑定到其它实体按键');
  assert.equal(await ev(()=>keyGet('power',false)),await ev(()=>KEY_DEFAULTS.power[0]));
  await ev(()=>back());
  // 别的键在用 → 问要不要共用
  await page.locator('[data-u-keyedit="volUp"]').click();await page.locator('[data-u-act="2"]').click();
  assert.match(await text(),/功能已被其他按键使用，是否共用？/);
  await page.locator('[data-u-dialog="cancel"]').click();
  // 换成全刷，实体键马上按新功能走
  await page.locator('[data-u-act="1"]').click();assert.deepEqual(await on(),['全刷']);
  await ev(()=>goHome());await page.locator('[data-key="vol-up"]').click();
  assert.equal(await ev(()=>state.toast),'全刷');
  await ev(()=>{jumpTo('settings');openUTab('keys')});await page.locator('[data-u-keyreset]').click();
  await page.locator('[data-u-dialog="keyreset"]').click();assert.equal(await ev(()=>state.keyBindings),null);
  await page.locator('[data-u-gesture]').click();assert.equal(await ev(()=>state.gestures),false);
  await page.locator('[data-u-gesture]').click();
  await page.locator('[data-u-keyhelp]').click();assert.match(await text(),/全局与局部功能可同时设置/);
  await ev(()=>menuClick());assert.equal(await ev(()=>state.uKeyHelp),false);
  // 系统字体：列表 → 预览 → 应用，整个界面换字体
  await ev(()=>classicSettingsBack());await page.locator('[data-u-tab="font"]').click();
  assert.deepEqual(await page.locator('[data-u-font]').evaluateAll(x=>x.map(b=>b.dataset.uFont)),['','LXGWWenKai.ttf','SourceHanSerifSC.ttf','Inter-Regular.ttf']);
  await page.locator('[data-u-font="LXGWWenKai.ttf"]').click();assert.equal(await page.locator('.u-head b').innerText(),'LXGWWenKai');
  await page.locator('[data-u-font-apply]').click();assert.equal(await ev(()=>state.systemFont),'LXGWWenKai.ttf');
  assert.match(await ev(()=>panel.style.fontFamily),/Kaiti/);
  await ev(()=>{state.systemFont='';render()});
  // 补全官方字体说明（2.0.90）
  await page.locator('[data-u-fontguide]').click();assert.match(await text(),/extended-fonts\.fontpack/);assert.match(await text(),/AP 传输/);
  await ev(()=>menuClick());assert.equal(await ev(()=>state.uFontGuide),false);assert.equal(await ev(()=>state.settingsTab),'font');
  // 正文：阅读设置 3×3、对齐方式、页内插图、底栏上下分栏、本章页码
  await ev(()=>jumpTo('reader'));
  assert.match(await page.locator('.read-info').innerText(),/第一回.*0\.3%.*1\/3/);
  // 2.0.93 听书 tab (index 2) 存在，书签右移到 3，阅读设置右移到 4
  await ev(()=>{state.sheet=true;render()});
  assert.equal(await page.locator('[data-sheet]').count(),5);
  await ev(()=>{state.sheet=true;state.sheetTab=2;render()});
  assert.equal(await page.locator('[data-ab-toggle]').count(),1,'audiobook tab has a toggle');
  await page.locator('[data-ab-speed="+"]').click();assert.equal(await ev(()=>state.audiobookSpeed),1.1);
  await page.locator('[data-ab-voice-open]').click();assert.equal(await page.locator('[data-ab-voice]').count(),6,'6 demo voices');
  await page.locator('[data-ab-voice="晓晓"]').click();assert.equal(await ev(()=>state.audiobookVoice),'晓晓');
  await ev(()=>{state.sheetTab=4;state.readerSettingsPage='home';render()});
  assert.equal(await page.locator('[data-rs-page]').count(),9);
  await page.locator('[data-rs-page="writing"]').click();
  assert.equal(await page.locator('[data-rs-align="justify"]').getAttribute('class'),'rs-opt on');
  await page.locator('[data-rs-align="left"]').click();
  assert.equal(await ev(()=>document.querySelector('.read-body p').style.textAlign),'left');
  assert.equal(await page.locator('.read-fig').count(),1);
  await page.locator('[data-rs-images]').click();assert.equal(await page.locator('.read-fig-off').innerText(),'[插图]');
  await ev(()=>menuClick());assert.equal(await ev(()=>state.readerSettingsPage),'home');
  await page.locator('[data-rs-page="footer"]').click();await page.locator('[data-rs-footlayout="split"]').click();
  assert.equal(await page.locator('.read-info.top').count(),1);
  await page.locator('[data-rs-footlayout="custom"]').click();
  await page.locator('[data-rs-position="32"]').selectOption('tc');
  assert.equal(await page.locator('.read-info.top span').nth(1).innerText(),'1/3');
  await ev(()=>{goHome();state.homePage=1;render()});
  await page.locator('[data-go="phone"]').click();
  await page.locator('[data-phone-digit="1"]').click();
  // 2.0.90：去电也是整屏通话页（号码、状态、结束 + 拨号键盘），接通后计时，键盘上按的键显示在上面
  await page.locator('[data-phone-action="call"]').click();
  assert.equal(await page.locator('.sim-call').count(),1);assert.equal(await page.locator('[data-call-status]').innerText(),'正在呼叫…');
  assert.deepEqual(await page.locator('[data-call]').evaluateAll(x=>x.map(b=>b.dataset.call)),['end','keypad']);
  await page.waitForFunction(()=>phoneDemo.connected);assert.match(await page.locator('[data-call-status]').innerText(),/^00:0\d$/);
  await page.locator('[data-call="keypad"]').click();await page.locator('[data-call-dtmf="5"]').click();await page.locator('[data-call-dtmf="#"]').click();
  assert.equal(await page.locator('.sim-call-pad output').innerText(),'5#');assert.equal(await page.locator('[data-call="keypad"]').innerText(),'收起键盘');
  await ev(()=>chin(-1));assert.equal(await ev(()=>state.screen),'phone','page keys do nothing on the call page');
  await page.locator('[data-call="end"]').click();assert.equal(await page.locator('.sim-call').count(),0);
  await page.locator('[data-phone-tab="history"]').click();
  assert.equal(await page.locator('[data-phone-number="1"]').count(),1);
  // 来电：别的页面上来电，电话页顶上来；接听 → 通话；挂断后回到原来那一屏
  await ev(()=>{jumpTo('settings');phoneIncomingDemo()});
  assert.equal(await ev(()=>state.screen),'phone');assert.equal(await page.locator('[data-call-status]').innerText(),'来电');
  assert.deepEqual(await page.locator('[data-call]').allInnerTexts(),['拒接','接听']);assert.equal(await page.locator('.sim-call-number').innerText(),'138 0013 8000');
  await page.locator('[data-call="answer"]').click();assert.equal(await page.locator('[data-call-status]').innerText(),'正在接听…');
  await page.waitForFunction(()=>phoneDemo.connected);await page.locator('[data-call="end"]').click();
  assert.equal(await ev(()=>state.screen),'settings');assert.equal(await ev(()=>phoneDemo.history[0].kind),'in');
  // 拒接：屏上按钮，或绑了「拒接来电」的键（默认电源键）；「拒接后保持唤醒」关着就进待机
  await ev(()=>phoneIncomingDemo());await page.locator('[data-call="reject"]').click();
  assert.equal(await ev(()=>state.toast),'已拒接');assert.equal(await ev(()=>state.screen),'settings');
  await ev(()=>phoneIncomingDemo());await page.locator('[data-key="power"]').click();
  assert.equal(await ev(()=>[phoneDemo.calling,state.standby].join()),'false,false','power key rejects and stays awake');
  await ev(()=>{state.rejectAwake=false;phoneIncomingDemo()});await page.locator('[data-key="power"]').click();
  assert.equal(await ev(()=>[phoneDemo.calling,state.standby].join()),'false,true');
  await ev(()=>{state.rejectAwake=true;state.standby=false;jumpTo('phone')});await page.locator('[data-phone-tab="history"]').click();
  await page.locator('[data-phone-filter="missed"]').click();assert.equal(await page.locator('.sim-phone-row').count(),3,'three declined calls are listed as missed');
  // 阅读首页「上传进度」、应用商店「反馈 / 更新」（2.0.90）
  await ev(()=>{goHome();go('detail')});await page.locator('[data-read-sync]').click();assert.match(await text(),/本地进度上传云端中/);
  await page.locator('[data-read-sync-cancel]').click();assert.equal(await ev(()=>state.readSync),false);
  await page.locator('[data-read-sync]').click();await page.waitForFunction(()=>state.toast==='本地进度上传云端成功');
  await ev(()=>{goHome();go('store')});await page.locator('[data-app="天气"]').click();
  assert.deepEqual(await page.locator('.dialog button').allInnerTexts(),['反馈','更新','关闭']);
  await page.locator('[data-app-feedback]').click();await page.locator('[data-app-feedback-send]').click();assert.equal(await ev(()=>state.toast),'请先输入反馈内容');
  await page.locator('[data-app-feedback-text]').fill('打开后白屏');await page.locator('[data-app-feedback-send]').click();
  assert.equal(await ev(()=>[state.toast,state.storeFeedback].join()),'反馈已提交,');
  await page.locator('[data-app="天气"]').click();await page.locator('[data-app-primary]').click();assert.equal(await ev(()=>state.toast),'应用已更新');
  await page.locator('[data-app="天气"]').click();assert.deepEqual(await page.locator('.dialog button').allInnerTexts(),['反馈','打开','关闭']);
  await page.locator('[data-app-close]').click();

  // 书架：搜全部书籍，弹官方拼音键盘
  await ev(()=>{state.textAlign='justify';state.inlineImages=true;state.footerLayout='bottom';jumpTo('shelf')});
  await page.locator('[data-shelf-search-open]').click();assert.equal(await page.locator('.uk-root').count(),1);
  assert.deepEqual(await page.locator('.uk-key').evaluateAll(x=>x.slice(-4).map(b=>b.dataset.imeKey)),['sym','space','ret','ok'],'2.0.90 keyboard has a return key');
  await page.locator('[data-ime="shelf"][data-ime-key="ret"]').dispatchEvent('pointerdown');assert.equal(await ev(()=>state.shelfSearch),true,'return does nothing in a one-line box');
  for (const k of 'zhong') await page.keyboard.press(k);
  assert.equal(await ev(()=>state.screen),'shelf','typing letters must not press device keys');
  assert.equal(await page.locator('[data-ime-cand]').first().innerText(),'中');
  await page.keyboard.press('Escape');assert.equal(await ev(()=>state.shelfSearch),false);assert.equal(await ev(()=>state.shelfQuery),'');
  await page.locator('[data-shelf-search-open]').click();
  await page.keyboard.press('Tab');for (const k of 'pride') await page.keyboard.press(k);
  await page.keyboard.press('Enter');
  assert.equal(await ev(()=>state.shelfQuery),'pride');assert.match(await text(),/Pride and Prejudice/);
  await page.locator('[data-shelf-clear]').click();
  await page.locator('[data-shelf-dir="外国文学"]').click();assert.match(await text(),/小王子/);
  await ev(()=>menuClick());assert.equal(await ev(()=>state.shelfDir),'');assert.equal(await ev(()=>state.screen),'shelf');
  // 2.0.90 标题左边的返回箭头：子目录里回上一级，根目录离开书架
  await page.locator('[data-shelf-dir="外国文学"]').click();await page.locator('[data-shelf-back]').click();
  assert.equal(await ev(()=>[state.shelfDir,state.screen].join()),',shelf');
  await page.locator('[data-shelf-back]').click();assert.notEqual(await ev(()=>state.screen),'shelf');await ev(()=>jumpTo('shelf'));
  await ev(()=>{state.imeDict=false});await page.locator('[data-shelf-search-open]').click();
  assert.equal(await ev(()=>classicIme.toast),'中文词表不可用，请检查词表');
  await page.keyboard.press('z');await page.keyboard.press('h');
  assert.deepEqual(await page.locator('[data-ime-cand]').allInnerTexts(),['zh']);
  await page.keyboard.press('Escape');await ev(()=>{state.imeDict=true});
  // 输入法查看器
  await page.locator('[data-ime-open]').click();assert.equal(await page.locator('.ime-viewer').isVisible(),true);
  assert.deepEqual(await page.locator('[data-ime-state]').evaluateAll(x=>x.map(b=>b.dataset.imeState)),['empty','typing','paging','assoc','english','upper','symbols','nodict','plain']);
  const up=(sel)=>page.locator(`.ime-screen:not(.is-valet) ${sel}`);
  const va=(sel)=>page.locator(`.ime-screen.is-valet ${sel}`);
  await page.locator('[data-ime-state="typing"]').click();
  assert.equal(await up('[data-ime-cand]').first().innerText(),'中');assert.match(await up('[data-ime-cand]').last().innerText(),/中国/);
  await page.locator('[data-ime-state="paging"]').click();assert.equal(await ev(()=>ImeViewer.up.pages.length),2);
  await page.locator('[data-ime-state="assoc"]').click();
  assert.equal(await up('.uk-cands').count(),0,'upstream has no association');assert.equal(await ev(()=>ImeViewer.valet.title()),'联想');
  await page.locator('[data-ime-state="english"]').click();assert.equal(await up('[data-ime-cand]').first().innerText(),'bo');
  await page.locator('[data-ime-state="upper"]').click();assert.equal(await up('[data-ime-cand]').first().innerText(),'BO');
  await page.locator('[data-ime-state="symbols"]').click();assert.equal(await up('[data-ime-label="#+="]').count(),1);
  await page.locator('[data-ime-state="nodict"]').click();assert.deepEqual(await up('[data-ime-cand]').allInnerTexts(),['zhong']);
  assert.equal(await page.locator('[data-ime-dict]').isChecked(),false);
  await page.locator('[data-ime-dict]').check();assert.equal(await up('[data-ime-cand]').first().innerText(),'中');
  await page.locator('[data-ime-state="plain"]').click();assert.equal(await up('[data-ime-key="shift"]').count(),1);assert.equal(await va('[data-ime-key="lang"]').count(),0);
  // 点键盘：字母直接进输入框，空格选当前一组第一个
  await page.locator('[data-ime-state="empty"]').click();
  for (const k of 'han') await up(`[data-ime-label="${k}"]`).dispatchEvent('pointerdown');
  assert.equal(await ev(()=>ImeViewer.up.text),'han');
  await up('[data-ime-key="space"]').dispatchEvent('pointerdown');assert.equal(await ev(()=>ImeViewer.up.text),'汉');
  await page.keyboard.press('Escape');assert.equal(await page.locator('.ime-viewer').isVisible(),false);
  assert.deepEqual(errors,[]);await page.close();
 }
 {
  const page=await browser.newPage({viewport:{width:1100,height:1050}});
  await page.goto(SIM+'#design=v2&screen=phone&homePage=1');
  await page.evaluate(()=>{state.link='wifi';state.linkMode='wifi';state.sim='int';render()});
  await page.locator('[data-phone-digit="1"]').click();
  const call=page.locator('[data-phone-action="call"]');
  assert.equal(await call.isDisabled(),true,'internal SIM is blocked before any network change');
  await page.evaluate(()=>{state.sim='ext';render()});
  await call.click();
  assert.match(await page.locator('.v-phone [role="status"]').innerText(),/切换到 4G/);
  await call.click();
  assert.equal(await page.evaluate(()=>phoneDemo.history.length),0,'cancel before dialing leaves no call record');
  assert.equal(await page.evaluate(()=>state.link),'wifi');
  await call.click();
  await page.waitForFunction(()=>state.link==='4G' && phoneDemo.connected);
  await call.click();
  assert.deepEqual(await page.evaluate(()=>[state.link,state.linkMode,phoneDemo.history.length]),['wifi','wifi',1]);
  // 新设计：去电还是 Valet 自己的拨号页；只有来电用官方的整屏通话页
  await page.evaluate(()=>{state.link='4G';state.linkMode='4G';render()});await call.click();
  assert.equal(await page.locator('.v-phone-in-call').count(),1);assert.equal(await page.locator('.sim-call').count(),0);
  await call.click();
  await page.evaluate(()=>{jumpTo('settings');phoneIncomingDemo()});
  assert.deepEqual(await page.locator('[data-call]').allInnerTexts(),['拒接','接听']);
  await page.locator('[data-call="answer"]').click();await page.waitForFunction(()=>phoneDemo.connected);
  await page.locator('[data-call="end"]').click();assert.equal(await page.evaluate(()=>state.screen),'settings');
  // 新设计的设置：日期与时间在「设备」，来电在「声音与蓝牙」（要外置 SIM）；页面内容和官方同一份，返回逐级退
  await page.evaluate(()=>openSetting('device'));
  assert.deepEqual(await page.locator('.v-rows [data-setting]').evaluateAll(x=>x.map(b=>b.dataset.setting)),['power','storage','lang','datetime','keys','diag','about']);
  await page.locator('[data-setting="datetime"]').click();assert.equal(await page.locator('.v-title b').innerText(),'日期与时间');
  await page.locator('[data-dt-open="tz"]').click();await page.locator('[data-dt-tz="0"]').click();
  await page.evaluate(()=>back());assert.match(await page.locator('#panel').innerText(),/UTC\+00:00/);
  await page.evaluate(()=>back());assert.equal(await page.evaluate(()=>state.settingsScreen),'device');
  await page.evaluate(()=>openSetting('sound'));await page.locator('[data-setting="incoming"]').click();
  await page.locator('[data-ring-open]').click();assert.equal(await page.locator('.v-title b').innerText(),'来电铃声');
  await page.locator('[data-ring="Old Phone.mp3"]').click();await page.evaluate(()=>{back();back()});
  assert.match(await page.locator('[data-setting="incoming"]').innerText(),/来电铃声：Old Phone · 振动/);
  await page.evaluate(()=>{state.sim='int';render()});assert.equal(await page.locator('[data-setting="incoming"]').count(),0,'no incoming-call settings without a voice SIM');
  await page.evaluate(()=>openSetting('sysfont'));await page.locator('[data-u-fontguide]').click();
  assert.match(await page.locator('#panel').innerText(),/补全官方字体/);await page.evaluate(()=>back());assert.equal(await page.evaluate(()=>state.settingsScreen),'sysfont');
    // 2.0.91 短信 / 2.0.92 文件管理应用（新设计入口）
  await page.evaluate(()=>go('sms'));assert.equal(await page.evaluate(()=>state.screen),'sms','SMS screen loads');
  assert.match(await page.locator('#panel').innerText(),/短信/);await page.evaluate(()=>back());
  await page.evaluate(()=>go('files'));assert.equal(await page.evaluate(()=>state.screen),'files','Files screen loads');
  assert.match(await page.locator('#panel').innerText(),/文件管理/);await page.evaluate(()=>back());
  // 2.0.93 下拉面板余额进度条（4G 时显示）
  await page.evaluate(()=>{state.link='4G';state.planBalance=72;state.quick=true;render()});
  assert.equal(await page.locator('.q-balance').count(),1,'balance bar visible in 4G mode');
  assert.match(await page.locator('.q-balance-pct').innerText(),/72%/);
  await page.evaluate(()=>{state.quick=false;state.link='wifi';render()});
  assert.equal(await page.locator('.q-balance').count(),0,'balance bar hidden in Wi-Fi mode');
  await page.evaluate(()=>{goHome();go('store')});await page.locator('[data-app="天气"]').click();
  assert.deepEqual(await page.locator('.v-sheet button').allInnerTexts(),['反馈','更新','卸载','关闭']);
  await page.close();
 }
 {
  const page=await browser.newPage({viewport:{width:1280,height:1000}});
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await page.goto(SIM+'?demo=ime&state=assoc');await page.waitForTimeout(100);
  assert.equal(await page.locator('.ime-viewer').isVisible(),true);
  assert.equal(await page.evaluate(()=>ImeViewer.current),'assoc');
  assert.deepEqual(errors,[]);await page.close();
 }
 console.log('Upstream prototype 2.0.94 (source 2.0.94, 2.0.95 awaiting source): both tabs share providers/VCOM, date & time, incoming-call settings/call page, audiobook tab, store feedback/update, font guide; classic settings home, power auto-off, key customisation + bindings, gestures, system font, reader typesetting/footer, upload progress, shelf back + search IME, IME viewer PASS');
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
