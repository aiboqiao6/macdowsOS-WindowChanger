// Inactive desktop only. All documents and commands belong to this fixture.
const {app,BrowserWindow,ipcMain} = require('electron');
const {once} = require('node:events');
const assert = require('node:assert/strict');
const {pathToFileURL} = require('node:url');
const path = require('node:path');
const fs = require('node:fs');
const base = path.resolve(__dirname,'../../out/electron05');
fs.mkdirSync(base,{recursive:true});
const profile = fs.mkdtempSync(path.join(base,'open-'));
app.setPath('userData',profile);
const report = {electron:process.versions.electron, created:[], pages:[], events:[], denied:0};
const file = path.join(__dirname,'open-child.html');
const url = role => pathToFileURL(file).href + '?' + role;
const parents = {dialog:'main', editor:'main', tool:'editor'};
const controls = new Map();
const prefs = {contextIsolation:true, nodeIntegration:false, sandbox:true,
               preload:path.join(__dirname,'preload.cjs')};
let finished = false;
function finish(error) {
  if (finished) return;
  finished = true;
  if (error) report.error = error.stack || String(error);
  report.passed = !error;
  fs.writeFileSync(path.join(base,'open-child.json'), JSON.stringify(report,null,2));
  app.exit(error ? 1 : 0);
}
process.on('uncaughtException',finish);
process.on('unhandledRejection',finish);
setTimeout(()=>finish(Error('title child timed out')),18000).unref();

app.whenReady().then(async()=>{
  const {electronTitleConstructor,electronTitleChild} = await import('../../dom-title-layout.mjs');
  const deny = Object.freeze({action:'deny'});
  assert.equal(electronTitleChild(BrowserWindow,deny),deny);
  assert.throws(()=>electronTitleChild(BrowserWindow,{},()=>{}));
  assert.throws(()=>electronTitleChild(BrowserWindow,{action:'allow',createWindow(){}},()=>{}));
  function attach(role, control) {
    const {win} = control;
    const content = win.webContents;
    assert.equal(win.getParentWindow(), controls.get(parents[role])?.win ?? null);
    assert.ok(!controls.has(role) && !win.isVisible());
    const state = {control, win, ready:control.ready, shows:0, closes:0, committed:false};
    controls.set(role,state);
    report.created.push(role);
    win.on('show',()=>{ assert.ok(state.committed); ++state.shows; });
    win.on('close',e=>{ e.preventDefault(); ++state.closes; });
    content.on('render-process-gone',(_,d)=>finish(Error(d.reason)));
    content.on('will-navigate',(e,target)=>{ if (target !== url(role)) e.preventDefault(); });
    content.on('did-fail-load',(_,code,reason,target)=>finish(Error(role+' '+code+' '+reason+' '+target)));
    content.on('console-message',(_,level,message)=>{ if (level >= 3) (report.console ??= []).push([role,message]); });
    content.setWindowOpenHandler(details=>{
      const child = Object.keys(parents).find(k=>parents[k] === role && url(k) === details.url);
      if (!child || controls.has(child)) {
        ++report.denied;
        return electronTitleChild(BrowserWindow,deny);
      }
      const decision = Object.freeze({action:'allow',outlivesOpener:false,overrideBrowserWindowOptions:{
        parent:win, show:child !== 'tool', frame:true, titleBarOverlay:{height:36},
        minimizable:child !== 'dialog', maximizable:child === 'editor', webPreferences:prefs
      }});
      const result = electronTitleChild(BrowserWindow,decision,c=>attach(child,c));
      assert.equal(result.overrideBrowserWindowOptions,decision.overrideBrowserWindowOptions);
      assert.equal(result.outlivesOpener,false);
      return result;
    });
    win.setTitleBarOverlay({height:38});
    if (role === 'editor') win.maximize();
    if (role === 'dialog') { win.hide(); win.showInactive(); }
    assert.ok(!win.isVisible() && !state.shows);
  }
  function source(e) {
    const entry = [...controls].find(([,s])=>s.win.webContents === e.sender);
    assert.ok(entry && e.senderFrame === e.sender.mainFrame && e.senderFrame.url === url(entry[0]));
    return entry;
  }
  ipcMain.handle('fixture:command',async (e,command)=>{
    const [role,s] = source(e);
    if (command === 'ready') {
      assert.ok(!s.committed && !s.win.isVisible());
      const before = s.shows;
      s.committed = true;
      assert.ok(s.ready() && s.ready());
      if (role === 'tool') {
        assert.ok(!s.win.isVisible());
        s.win.showInactive();
      }
      assert.ok(s.win.isVisible() && s.shows === before+1);
      assert.equal(s.win.isMaximized(),role === 'editor');
    } else if (command === 'zoom' || command === 'minimize') {
      assert.ok(s.committed && s.win.isVisible());
      const zoom = command === 'zoom';
      assert.equal(role,zoom ? 'editor' : 'tool');
      const event = zoom ? (s.win.isMaximized() ? 'unmaximize' : 'maximize') : 'minimize';
      const done = once(s.win,event);
      s.win[event]();
      await done;
      report.events.push([role,event]);
      if (!zoom) {
        assert.ok(s.win.isMinimized());
        const back = once(s.win,'restore');
        s.win.restore();
        await back;
        report.events.push([role,'restore']);
        assert.ok(!s.win.isMinimized());
      } else assert.equal(s.win.isMaximized(),event === 'maximize');
      return event;
    } else {
      assert.equal(command,'close');
      const before = s.closes;
      s.win.close();
      assert.ok(s.win.isVisible() && s.closes === before+1);
    }
    return role;
  });
  ipcMain.on('fixture:report',(e,data)=>{
    const [role,s] = source(e);
    if (data.error) throw Error(data.error);
    assert.ok(data.done && data.role === role && s.closes === s.shows);
    report.pages.push(data);
    if (report.pages.length === 4) {
      assert.equal(report.denied,1);
      assert.equal(new Set(report.pages.map(p=>p.role)).size,4);
      const dialog = controls.get('dialog');
      dialog.win.hide();
      dialog.committed = false;
      const stale = dialog.control.deferShow();
      dialog.ready = dialog.control.deferShow();
      dialog.win.showInactive();
      assert.ok(!stale() && !dialog.control.ready() && !dialog.win.isVisible());
      dialog.win.reload();
    } else if (report.pages.length === 5) {
      assert.equal(role,'dialog');
      for (const name of ['tool','editor','dialog','main']) {
        const {win,control} = controls.get(name);
        assert.ok(win.isVisible());
        win.destroy();
        assert.ok(!control.ready());
      }
      finish();
    }
  });
  const TitleWindow = electronTitleConstructor(BrowserWindow, control => attach('main',control));
  const primary = new TitleWindow({titleBarOverlay:true,webPreferences:prefs});
  assert.ok(primary instanceof BrowserWindow && primary instanceof TitleWindow);
  assert.equal(primary,controls.get('main').win);
  await primary.loadFile(file,{search:'main'});
});
