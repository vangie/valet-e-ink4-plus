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
   // 测试页（2.0.89：测试模式六项 + 系统操作）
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

 // ── 原始设计 = 官方 2.0.89 ──
 {
  const page=await browser.newPage({viewport:{width:1100,height:1050}});
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await page.goto(SIM);
  await page.click('[data-design="classic"]');
  const ev=(f,a)=>page.evaluate(f,a);
  const text=()=>page.locator('#panel').innerText();
  assert.deepEqual(await ev(()=>({...UPSTREAM})),{sourceVersion:'2.0.89',sourceCommit:'4b607a161517022ec3994007ba69a91e6725b5f4',releaseVersion:'2.0.89',prototypeVersion:'2.0.89',prototypeBasis:'source-verified'});
  // 设置首页：四组、十五项，顺序照 ShowHome()；整屏翻，顶上再按上页离开设置
  await ev(()=>jumpTo('settings'));
  assert.deepEqual(await page.locator('.u-cap').allInnerTexts(),['连接','显示','使用偏好','系统']);
  assert.deepEqual(await page.locator('[data-u-tab]').evaluateAll(x=>x.map(b=>b.dataset.uTab)),['wifi','bt','cell','pager','theme','font','light','screen','haptic','keys','talk','power','lang','test','log','about']);
  await ev(()=>chin(1));assert.ok(await ev(()=>document.querySelector('[data-u-pane]').scrollTop>0),'settings home pages down');
  await ev(()=>chin(-1));assert.equal(await ev(()=>document.querySelector('[data-u-pane]').scrollTop),0);
  await ev(()=>chin(-1));assert.notEqual(await ev(()=>state.screen),'settings');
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
  // 正文：阅读设置 3×3、对齐方式、页内插图、底栏上下分栏、本章页码
  await ev(()=>jumpTo('reader'));
  assert.match(await page.locator('.read-info').innerText(),/第一回.*0\.3%.*1\/3/);
  await ev(()=>{state.sheet=true;state.sheetTab=3;state.readerSettingsPage='home';render()});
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
  await page.locator('[data-phone-action="call"]').click();
  assert.equal(await page.locator('[data-phone-action="call"]').innerText(),'挂断');
  await page.locator('[data-phone-action="call"]').click();
  await page.locator('[data-phone-tab="history"]').click();
  assert.equal(await page.locator('[data-phone-number="1"]').count(),1);

  // 书架：搜全部书籍，弹官方拼音键盘
  await ev(()=>{state.textAlign='justify';state.inlineImages=true;state.footerLayout='bottom';jumpTo('shelf')});
  await page.locator('[data-shelf-search-open]').click();assert.equal(await page.locator('.uk-root').count(),1);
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
 console.log('Upstream prototype 2.0.89: both tabs share providers/VCOM; classic settings home, power auto-off, key customisation + bindings, gestures, system font, reader typesetting/footer, shelf search IME, IME viewer PASS');
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
