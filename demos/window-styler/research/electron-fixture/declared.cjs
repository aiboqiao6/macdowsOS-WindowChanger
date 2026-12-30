const {app, BrowserWindow, ipcMain} = require('electron');
const fs = require('node:fs'), path = require('node:path');
const {once} = require('node:events');
const {pathToFileURL} = require('node:url');
const assert = require('node:assert/strict');
const root = path.resolve(__dirname,'../../out/electron05');
fs.mkdirSync(root,{recursive:true});
const page = fs.mkdtempSync(path.join(root,'declared-'));
app.setPath('userData',path.join(page,'profile'));
const scale = process.argv.includes('--declared-scale');
const react = process.argv.includes('--react');
const report = {version:process.versions.electron,events:[],pages:[]};
function finish(error) {
  if ('passed' in report) return;
  report.passed = !error;
  if (error) report.error = error.stack || String(error);
  fs.writeFileSync(path.join(root,scale ? 'declared-scale.json' : react ? 'react-declared.json' : 'declared.json'),JSON.stringify(report,null,2));
  app.exit(error ? 1 : 0);
}
process.on('uncaughtException',finish);
process.on('unhandledRejection',finish);
setTimeout(()=>finish(Error('Page timed out')),16000).unref();
app.whenReady().then(async()=>{
  const {createElectronTitleWindow} = await import('../../dom-title-layout.mjs');
  fs.copyFileSync(react ? path.join(root,'react-declared.mjs') : path.join(__dirname,'../tauri-title/declared.js'),path.join(page,'check.js'));
  fs.copyFileSync(path.join(__dirname,'../../dom-title-layout.mjs'),path.join(page,'dom-title-layout.mjs'));
  const file = path.join(page,'index.html');
  fs.writeFileSync(file,`<!doctype html><meta charset="utf-8">
    <meta http-equiv="Content-Security-Policy" content="default-src 'self'; style-src 'unsafe-inline'">
    <style>body{margin:0}.controls{display:flex}.controls button{width:36px}</style>
    <div id="slot"></div><main><input value="Business"></main><script type="module" src="./check.js"></script>`);
  const entries = new Map();
  async function make(parent) {
    const child = !!parent;
    const control = createElectronTitleWindow(BrowserWindow,{parent,titleBarOverlay:true,
      width:child ? 540 : 780,height:380,minimizable:!child,maximizable:!child,
      webPreferences:{zoomFactor:scale?(child?0.8:1.25):1,contextIsolation:true,sandbox:true,nodeIntegration:false,preload:path.join(__dirname,'preload.cjs')}});
    const {win} = control;
    const url = pathToFileURL(file).href + (child?'?dialog':'?main');
    const state = {win,child,control,url,shown:false,committed:false};
    win.on('show',()=>{assert.ok(state.committed);state.shown=true;});
    win.on('close',e=>e.preventDefault());
    entries.set(win.webContents,state);
    win.webContents.setWindowOpenHandler(()=>({action:'deny'}));
    win.webContents.on('will-navigate',e=>e.preventDefault());
    assert.equal(win.getParentWindow(),parent??null);
    await win.loadURL(url);
  }
  function source(e) {
    const entry = entries.get(e.sender);
    assert.ok(entry && e.sender.mainFrame === e.senderFrame && e.senderFrame.url === entry.url);
    return entry;
  }
  ipcMain.handle('fixture:command',async(e,name)=>{
    const entry = source(e);
    const {win,child,control} = entry;
    if (name === 'ready') {
      assert.ok(!entry.shown && !win.isVisible());
      entry.committed = true;
      assert.ok(control.ready() && entry.shown && win.isVisible());
      return;
    }
    assert.ok(entry.shown && win.isVisible());
    assert.ok(name==='close'||(!child&&['maximize','maximize-restore','minimize'].includes(name)));
    const action = name.startsWith('maximize') ? win.isMaximized()?'unmaximize':'maximize' : name;
    const done = once(win,action);
    win[action]();
    await done;
    report.events.push((child?'dialog':'main')+' '+action);
    if (action==='minimize') {
      const back = once(win,'restore');
      win.restore();
      await back;
      report.events.push('main restore');
    }
  });
  ipcMain.on('fixture:report',async(e,data)=>{
    const {win,child} = source(e);
    if (data.error) throw Error(data.error);
    assert.ok(win.isVisible() && data.child === child && data.helps===3 && data.calls===(child?1:4));
    if (scale) assert.ok(Math.abs(data.zoom-(child?0.8:1.25))<0.001);
    report.pages.push(data);
    if (!child) return make(win);
    assert.deepEqual(report.events,['main maximize','main unmaximize','main minimize','main restore','main close','dialog close']);
    win.destroy();
    finish();
  });
  await make();
});
