const { chromium } = require('playwright');
const assert = require('node:assert/strict');

(async () => {
  const browser = await chromium.launch({ headless: true, executablePath: process.env.VALET_CHROME });
  try {
    const page = await browser.newPage();
    const errors = [];
    page.on('pageerror', (error) => errors.push(error.message));
    await page.goto(process.env.VALET_SIM_URL || 'http://127.0.0.1:8898/?demo=pdf');
    const row = (label) => page.locator('[data-opds-entry]').filter({ hasText: label });
    const details = page.getByRole('dialog');
    const close = () => details.locator('[data-lib-detail-close]').click();
    await row('PDF 示例书').click();
    await details.getByRole('button', { name: '转换为 EPUB 并下载' }).click();
    await details.getByRole('button', { name: '正在转换 PDF…' }).waitFor();
    await close();
    await row('PDF 示例书').click();
    await details.getByRole('button', { name: '转换为 EPUB 并下载' }).click();
    await details.getByRole('button', { name: /下载中/ }).waitFor();
    await details.getByRole('button', { name: '开始阅读' }).waitFor();
    await close();
    const result = row('PDF 示例书');
    assert.match(await result.innerText(), /EPUB\s*·\s*180 KB\s*·\s*已在本机/);
    const meta = result.locator('.v-opds-meta span');
    assert.equal((await meta.first().boundingBox()).y, (await meta.last().boundingBox()).y);
    await row('PDF 扫描示例').click();
    await details.getByRole('button', { name: '转换为 EPUB 并下载' }).click();
    await details.getByRole('button', { name: /没有可提取的文字/ }).waitFor();
    await close();
    await row('PDF 普通书源示例').click();
    assert.ok(await details.getByRole('button', { name: '设备读不了这个格式' }).isDisabled());
    await close();
    await row('PDF 示例书').click();
    await details.getByRole('button', { name: '开始阅读' }).click();
    assert.equal(await page.evaluate(() => state.screen), 'reader');
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})().catch((error) => { console.error(error); process.exitCode = 1; });
