// Run only under IsolatedDesktopRunner --inactive. No third-party pages.
const {app, BrowserWindow, ipcMain} = require('electron');
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const {pathToFileURL} = require('node:url');
const base = path.resolve(__dirname, '../../out/electron05');
const out = fs.mkdtempSync(path.join(base, 'early-'));
app.setPath('userData', path.join(out, 'profile'));
const results = {electron:process.versions.electron, cases:[]};
function finish(error) {
  if (error) results.error = error.stack || String(error);
  fs.writeFileSync(path.join(out,'result.json'), JSON.stringify(results,null,2));
  fs.copyFileSync(path.join(out,'result.json'), path.join(base,'first-state.json'));
  app.exit(error ? 1 : 0);
}
process.on('unhandledRejection',finish);
process.on('uncaughtException',finish);
setTimeout(()=>finish(Error('timeout')),18000).unref();
app.on('window-all-closed',()=>{});
app.whenReady().then(async()=>{
  const {createElectronTitleWindow} = await import('../../dom-title-layout.mjs');
  const html = path.join(out,'title.html');
  const renderer = pathToFileURL(path.join(__dirname,'commit-renderer.mjs')).href;
  fs.writeFileSync(html,fs.readFileSync(path.join(__dirname,'header.html'),'utf8')
    .replace('header-check.mjs',renderer));
  const make = (parent,show) => createElectronTitleWindow(BrowserWindow, {
    parent,show,titleBarOverlay:true,webPreferences:{sandbox:true,nodeIntegration:false,
      contextIsolation:true,preload:path.join(__dirname,'preload.cjs')}
  });
  async function page(win) {
    const done = new Promise((resolve,reject)=>{
      function verify(e,data) {
        if (e.sender!==win.webContents || e.senderFrame!==e.sender.mainFrame) return;
        ipcMain.off('fixture:report',verify);
        if (!data.ready) reject(Error(data.error));
        else resolve();
      }
      ipcMain.on('fixture:report',verify);
    });
    await win.loadFile(html,{query:{kind:'header',role:win.getParentWindow()?'owned':'primary'}});
    await done;
  }
  let parent;
  for (const [label,seq,expected] of [
    ['primary','show maximize','zoom'],
    ['child restore','restore','normal'],
    ['child maximize','maximize','zoom'],
    ['restore zoom','maximize minimize restore','zoom'],
    ['cancel zoom','maximize unmaximize','normal'],
    ['minimized','show minimize','min'],
    ['cancel show','maximize hide','hidden'],
    ['inactive','minimize showInactive','normal']
  ]) {
    results.stage=label;
    const c=make(parent,!parent);
    const {win}=c;
    let shows=0;
    win.on('show',()=>++shows);
    for (const op of seq.split(' ')) win[op]();
    win.setTitleBarOverlay({height:38});
    assert.ok(!shows && !win.isVisible() && !win.isMinimized());
    await page(win);
    assert.ok(!shows && !win.isVisible() && !win.isMinimized());
    assert.ok(c.ready() && c.ready());
    assert.equal(win.isMaximized(),expected==='zoom');
    assert.equal(win.isMinimized(),expected==='min');
    assert.equal(win.isVisible(),expected==='zoom'||expected==='normal');
    assert.ok(shows<=1);
    results.cases.push(label);
    if (!parent) { parent=win; continue; }
    assert.equal(win.getParentWindow(),parent);
    assert.ok(parent.isMaximized());
    if (label==='child restore') {
      assert.throws(()=>c.deferShow());
      win.hide();
      const old=c.deferShow();
      win.show();
      const current=c.deferShow();
      win.maximize();
      assert.ok(!c.ready() && !old() && !win.isVisible());
      await page(win);
      assert.ok(!old() && !win.isVisible() && current() && win.isMaximized());
      assert.equal(shows,2);
      win.hide();
      const late=c.deferShow();
      win.restore();
      win.destroy();
      assert.ok(!late());
      results.cases.push('reused child / stale and destroyed callbacks');
    } else win.destroy();
    assert.ok(!c.ready());
  }
  parent.destroy();
  finish();
});
