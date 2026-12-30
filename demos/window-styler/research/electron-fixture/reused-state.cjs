// Run only under IsolatedDesktopRunner --inactive. No third-party pages.
const {app, BrowserWindow, ipcMain} = require('electron');
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const {pathToFileURL} = require('node:url');
const base = path.resolve(__dirname, '../../out/electron05');
const out = fs.mkdtempSync(path.join(base, 'reuse-'));
app.setPath('userData', path.join(out, 'profile'));
const results = {electron:process.versions.electron, cases:[]};
function finish(error) {
  if (error) results.error = error.stack || String(error);
  fs.writeFileSync(path.join(out,'result.json'), JSON.stringify(results,null,2));
  fs.copyFileSync(path.join(out,'result.json'), path.join(base,'reused-state.json'));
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
  const anchor=new BrowserWindow({frame:false,show:true});
  for (const parent of [undefined,anchor]) {
    const c=make(parent,false), {win}=c;
    await page(win);
    c.ready();
    for (const [sequence,zoom,visible] of [
      ['restore',false,true],['unmaximize',false,true],
      ['showInactive',true,true],['minimize showInactive',true,true],
      ['minimize show',false,true],['minimize restore',true,true],
      ['restore hide',true,false],['restore maximize',true,true]
    ]) {
      results.stage=(parent?'owned ':'primary ')+sequence;
      win.maximize();
      win.hide();
      anchor.focus();
      assert.ok(win.isMaximized() && !win.isVisible());
      const events=[];
      const capture=()=>events.push(win.isMaximized());
      win.on('show',capture);
      const old=c.deferShow();
      const release=c.deferShow();
      for (const name of sequence.split(' ')) win[name]();
      await page(win);
      assert.ok(!old() && !win.isVisible() && win.isMaximized() && !events.length);
      assert.ok(release() && release());
      assert.equal(win.isVisible(),visible);
      assert.equal(win.isMaximized(),zoom);
      if (sequence.endsWith('showInactive')) assert.ok(!win.isFocused());
      assert.ok(events.length<=1 && events.every(state=>state===zoom));
      assert.equal(win.getParentWindow(),parent||null);
      win.removeListener('show',capture);
      results.cases.push(results.stage);
    }
    win.destroy();
  }
  anchor.destroy();

  finish();
});
