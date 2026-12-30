// Isolated desktop only. One sandboxed parent, one owned renderer, no external pages.
const {app, BrowserWindow, ipcMain} = require('electron');
const {once} = require('node:events');
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const {pathToFileURL} = require('node:url');
const kit = process.argv.find(v=>v.startsWith('--kit=')).slice(6);
const workbench = process.argv.find(v=>v.startsWith('--workbench=')).slice(12);
const out = fs.mkdtempSync(path.resolve(__dirname, '../../out/electron05/commit-'));
app.setPath('userData',path.join(out,'profile'));
const report = {electron:process.versions.electron, events:[], pages:[]};
function finish(e) {
  report.error=e ? e.stack || String(e) : null;
  fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(report,null,2));
  app.exit(e?1:0);
}
process.on('unhandledRejection',finish);
process.on('uncaughtException',finish);
setTimeout(()=>finish(Error('timeout '+report.stage)),28000).unref();
let createElectronTitleWindow;
function create(parent) {
  const options={frame:true,show:true,titleBarStyle:'hidden',titleBarOverlay:{height:32},
    parent,width:860,height:510,webPreferences:{contextIsolation:true,nodeIntegration:false,
    sandbox:true,preload:path.join(__dirname,'preload.cjs')}};
  const control = createElectronTitleWindow(BrowserWindow,options);
  const {win} = control;
  win.on('close', e=>e.preventDefault());
  win.webContents.setWindowOpenHandler(()=>({action:'deny'}));
  win.webContents.on('will-navigate',e=>e.preventDefault());
  win.webContents.on('render-process-gone',(_,d)=>finish(Error(d.reason)));
  win.show();
  win.hide();
  win.showInactive();
  win.setTitleBarOverlay({color:'#111111'});
  assert.ok(!win.isVisible() && options.frame && options.show && options.titleBarOverlay.height===32);
  return control;
}
ipcMain.handle('fixture:command', async (e,action)=>{
  const win=BrowserWindow.fromWebContents(e.sender);
  assert.ok(win && e.senderFrame === e.sender.mainFrame && win.isVisible());
  assert.ok(['close','minimize','toggle'].includes(action));
  const name=action==='toggle' ? win.isMaximized()?'unmaximize':'maximize' : action;
  const wait=once(win,name);
  win[name]();
  await wait;
  report.events.push(name);
  if (name==='minimize') {
    const restored=once(win,'restore'); win.restore(); await restored;
    report.events.push('restore');
  }
  return name;
});
async function check(control, kind, reload=false) {
  report.stage=kind+(reload?'-reload':'');
  const {win}=control;
  const result= new Promise((resolve,reject)=>{
    const listener=(e,data)=>{
      if(e.sender!==win.webContents || e.senderFrame!==e.sender.mainFrame) return;
      if(data.error) {
        ipcMain.off('fixture:report',listener);
        return reject(Error(data.error));
      }
      if(data.ready) {
        assert.ok(control.ready() && win.isVisible());
        e.sender.executeJavaScript('window.runTitleChecks()').catch(reject);
        return;
      }
      ipcMain.off('fixture:report',listener);
      report.pages.push({kind,owned:!!win.getParentWindow(),reload,...data});
      resolve();
    };
    ipcMain.on('fixture:report',listener);
  });
  if (reload) win.reload();
  else {
    const file=path.join(out,kind+'.html');
    const css=kind==='index'?workbench:path.join(kit,'installed-'+kind+'.css');
    const page=fs.readFileSync(path.join(__dirname,kind+'.html'),'utf8')
      .replace('rel="stylesheet"', 'rel="stylesheet" href="'+pathToFileURL(css).href+'"')
      .replace(/<script type="module".*<\/script>/,'<script type="module" src="'+
        pathToFileURL(path.join(__dirname,'commit-renderer.mjs')).href+'"></script>');
    fs.writeFileSync(file,page);
    await win.loadFile(file,{query:{kind,role:win.getParentWindow()?'owned':'primary'}});
  }
  await result;
}
app.whenReady().then(async()=>{
  ({createElectronTitleWindow}=await import('../../dom-title-layout.mjs'));
  const main=create();
  if (process.argv.includes('--reserved-only')) {
    await check(main,'reserved');
    assert.deepEqual(report.events,['maximize','unmaximize','minimize','restore']);
    main.win.destroy();
    return finish();
  }
  await check(main,'header');
  const child=create(main.win);
  assert.equal(child.win.getParentWindow(),main.win);
  for(const name of ['dialog','split','rail','semantic','reserved','sliding','floating','tabs','canvas','index','header']) {
    child.win.setContentSize(name==='dialog'?400:860,510);
    await check(child,name);
  }
  child.win.destroy();
  assert.equal(child.ready(),false);
  await check(main,'header',true);
  main.win.destroy();
  const cycle=['maximize','unmaximize','minimize','restore'];
  assert.deepEqual(report.events,[...cycle,'close',...cycle,...cycle,...cycle,'close']);
  finish();
});
