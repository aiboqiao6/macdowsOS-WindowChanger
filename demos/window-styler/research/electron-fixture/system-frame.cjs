const {app,BrowserWindow,Menu}=require('electron');
const fs=require('node:fs'), path=require('node:path');
const out=path.resolve(__dirname,'../../out/electron05');
const dir=fs.mkdtempSync(path.join(out,'system-'));
app.setPath('userData',path.join(dir,'profile'));
const inspect=require(path.join(out,'system-frame.node'));
const mode=process.argv.find(x=>x.startsWith('--mode=')).slice(7);
const result=[];
const assert=require('node:assert/strict');
const pause=()=>new Promise(resolve=>setTimeout(resolve,110));
const file=path.join(out,'frame-'+mode+'.jsonl');
fs.writeFileSync(file,'');
function record(...args) { fs.appendFileSync(file,JSON.stringify(args)+'\n'); }
app.on('window-all-closed',()=>{});
async function run() {
  Menu.setApplicationMenu(null);
  const parent=new BrowserWindow({show:false});
  const fixture=path.join(dir,'page.html');
  fs.writeFileSync(fixture,'<!doctype html><title>Local fixture</title><input value="editor">');
  const variants=[
    ['main',{}],['owned',{parent}],['close',{parent,resizable:false,minimizable:false,maximizable:false}],
    ['min',{parent,maximizable:false}],['max',{parent,minimizable:false}],['modal',{parent,modal:true}],
    ['hidden',{titleBarStyle:'hidden'}],['overlay',{titleBarStyle:'hidden',titleBarOverlay:true}],
    ['frameless',{frame:false}],['transparent',{frame:false,transparent:true}],['tool',{type:'toolbar'}],
  ];
  if (mode!=='inspect') {
    const all = new Map(variants);
    all.set('existing',{});
    all.set('rebuild',{parent,maximizable:false});
    all.set('nested',{parent});
    all.set('nav',{parent});
    all.set('fullscreen',{});
    all.set('release-fullscreen',{parent,minimizable:false});
    all.set('change-fullscreen',{parent});
    all.set('policy',{});
    all.set('native-menu',{});
    all.set('multi',{parent});
    all.set('maximized',{});
    all.set('inert',{focusable:false});
    all.set('fixed',{resizable:false});
    all.set('fixed-max',{resizable:false,minimizable:false});
    all.set('zero-controls',{parent,closable:false,minimizable:false,maximizable:false});
    all.set('pinned',{alwaysOnTop:true});
    all.set('no-close',{closable:false});
    const rejected=['hidden','overlay','frameless','transparent','inert'];
    const subset = mode==='positive' ? ['main','owned','close','min','max','modal','tool','existing','nested','rebuild'] :
      mode==='negative' ? rejected :
      mode==='options' ? ['maximized','fixed','fixed-max','pinned','no-close','zero-controls','nav','policy','native-menu','multi'] :
      mode==='handoff' ? ['fullscreen','release-fullscreen','change-fullscreen'] : mode.split(',');
    for(const name of subset) {
      const opts=all.get(name);
      assert.ok(opts);
      const win=new BrowserWindow({show:false,...opts});
      let closes=0;
      win.on('close',e=>{e.preventDefault();closes++});
      const call=op=>inspect(win.getNativeWindowHandle(),op);
      const state=()=>call(0);
      const shown=name==='existing' || name==='maximized';
      const before=state();
      if(name!=='main') await win.loadFile(fixture);
      if(shown) {win.show(); if(name==='maximized') win.maximize();await pause();}
      if(name==='main') assert.equal(call(2),'1/50');
      const canMin=win.isMinimizable(),canMax=win.isMaximizable();
      const status=call(1);
      record(name,'attach',status,before,state());
      if(rejected.includes(name)) {
        assert.equal(status,'0/50');
        assert.equal(state(),before);
        win.destroy();
        continue;
      }
      const ids='110-efa0'+(!canMin && name!=='tool'?'':'-efa1')+
                (!canMax && name!=='tool'?'':'-efa2')+'-efa3';
      assert.equal(status,'1/0');
      assert.equal(state(),ids);
      if(name==='main') await win.loadFile(fixture);
      if(!shown) win.show();
      await pause();
      record(name,'shown',state(),win.isMaximized(),win.isMinimized());
      assert.equal(state(),ids);
      assert.equal(await win.webContents.executeJavaScript('document.querySelector("input").value'),'editor');
      assert.equal(call(4),ids);
      assert.equal(state(),ids);
      if(name==='tool') {
        assert.equal(call(5),'inert');
        call(11);call(12);await pause();
        assert.ok(!win.isMinimized() && !win.isMaximized() && closes===0);
        assert.equal(state(),ids);
        record(name,'disabled pair',call(5));
      }
      if(name==='main' || name==='max' || name==='maximized') {
        if(!win.isMaximized()) {call(12);await pause();assert.ok(win.isMaximized());assert.equal(state(),ids);}
        call(12);await pause();assert.ok(!win.isMaximized());assert.equal(state(),ids);
      }
      if(name==='main' || name==='min') {
        call(11);await pause();assert.ok(win.isMinimized());
        win.restore();await pause();assert.equal(state(),ids);
      }
      if(name==='nav') {
        const {once}=require('node:events');
        const ready=once(win.webContents,'did-finish-load');
        win.reload();
        await ready;
        win.setTitle('Refreshed title'); await pause();
        assert.equal(state(),ids);
        await win.loadFile(fixture,{hash:'other'});
        assert.equal(state(),ids);
      }
      if(name.endsWith('fullscreen')) {
        const {once}=require('node:events');
        const enter=once(win,'enter-full-screen');
        win.setFullScreen(true);
        await enter;await pause();
        record('fullscreen',state(),inspect(win.getNativeWindowHandle()));
        assert.ok(!state().includes('-efa'));
        if(name==='release-fullscreen') assert.equal(call(3),'restored');
        if(name==='change-fullscreen') win.setMinimizable(false);
        const leave=once(win,'leave-full-screen');
        win.setFullScreen(false);
        await leave;await pause();
        record('restored',state(),inspect(win.getNativeWindowHandle()),win.isMinimizable());
        if(name==='release-fullscreen') {
          assert.equal(state(),before);
          win.destroy();
          record(name,'pass');
          continue;
        }
        if(name==='change-fullscreen' && !win.isMinimizable()) {
          assert.equal(state(),'110-efa0-efa2-efa3');
          win.setMinimizable(true);
          await pause();
        }
        assert.equal(state(),ids);
      }
      if(name==='policy') {
        win.setClosable(false);await pause();
        assert.equal(win.isClosable(),false);
        call(10);await pause();
        assert.equal(closes,0);
        win.setClosable(true);await pause();
        assert.equal(win.isClosable(),true);
      }
      if(name==='native-menu') {
        const menu=Menu.buildFromTemplate([{label:'Edit',submenu:[{label:'Keep',click(){}}]}]);
        win.setMenu(menu);
        win.setMenuBarVisibility(false);
        win.setMenuBarVisibility(true);
        await pause();
        assert.equal(win.isMenuBarVisible(),true);
        assert.equal(state(),ids);
      }
      if(name==='multi') {
        const {WebContentsView}=require('electron');
        const view=new WebContentsView();
        win.contentView.addChildView(view);
        await view.webContents.loadFile(fixture);
        await pause();
        assert.equal(state(),ids);
        win.contentView.removeChildView(view);
        view.webContents.close();
        assert.equal(state(),ids);
      }
      if(name==='rebuild') {
        win.setMaximizable(true);
        await pause();
        assert.equal(state(),'110-efa0-efa1-efa2-efa3');
        win.setMinimizable(false);
        await pause();
        assert.equal(state(),'110-efa0-efa2-efa3');
        win.setMaximizable(false);win.setMinimizable(true);
        win.hide();win.show();await pause();
        assert.equal(state(),ids);
      }
      if(name==='nested') {
        const sub=new BrowserWindow({parent:win,show:false,modal:true,resizable:false,minimizable:false,maximizable:false});
        await sub.loadFile(fixture);
        const send=op=>inspect(sub.getNativeWindowHandle(),op);
        assert.equal(send(1),'1/0');
        sub.show();await pause();
        assert.equal(send(0),'110-efa0-efa3');
        assert.equal(state(),ids);
        assert.equal(sub.getParentWindow(),win);
        assert.equal(win.isEnabled(),false);
        sub.destroy();await pause();
        assert.equal(win.isEnabled(),true);
        assert.equal(state(),ids);
      }
      call(10);await pause();
      assert.equal(closes,opts.closable===false ? 0 : 1);
      assert.equal(state(),ids);
      assert.equal(call(3),'restored');
      assert.equal(state(),before);
      if(opts.parent) assert.equal(win.getParentWindow(),opts.parent);
      win.destroy();
      record(name,'pass');
    }
    parent.destroy();
    return;
  }
  for (const [name,opts] of variants) {
    const win=new BrowserWindow({show:false,...opts});
    const check=()=>inspect(win.getNativeWindowHandle());
    result.push([name,'created',check()]);
    await win.loadFile(fixture);
    result.push([name,'loaded',check()]);
    win.show();
    await new Promise(resolve=>setTimeout(resolve,90));
    result.push([name,'shown',check()]);
    win.destroy();
  }
  parent.destroy();
}
app.whenReady().then(run).then(()=>finish(),finish);
function finish(err) {
  if(err) record(String(err.stack||err));
  else record('pass');
  if(mode==='inspect') fs.writeFileSync(path.join(out,'frame-'+mode+'.json'),result.map(x=>JSON.stringify(x)).join('\n')+'\n');
  app.exit(err?1:0);
}
