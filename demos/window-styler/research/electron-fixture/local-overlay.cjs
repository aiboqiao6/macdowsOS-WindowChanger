// Self-contained local fixture. Only the isolated desktop runner launches it.
const {app, BrowserWindow} = require('electron');
const fs = require('node:fs'), path = require('node:path');
const {once} = require('node:events');
const {pathToFileURL} = require('node:url');
const assert = require('node:assert/strict');
const dir = path.resolve(__dirname,'../../out/electron05');
fs.mkdirSync(dir,{recursive:true});
const root = fs.mkdtempSync(path.join(dir,'local-'));
app.setPath('userData',path.join(root,'profile'));
const packaged = process.argv.includes('--packaged-title');
const origin = 'fixture-local://bundle';
if (packaged) require('electron').protocol.registerSchemesAsPrivileged([
  {scheme:'fixture-local',privileges:{standard:true,secure:true,supportFetchAPI:true,corsEnabled:true}}
]);
const modal = process.argv.includes('--modal-title');
const fullScreen = process.argv.includes('--full-screen-title');
const routes = process.argv.includes('--route-title');
const shellGrid = process.argv.includes('--shell-grid');
const clipped = process.argv.includes('--clipped-tabs');
const doubleOverlay = process.argv.includes('--double-overlay');
const balanced = doubleOverlay || process.argv.includes('--balanced-overlay');
const named = process.argv.includes('--named-overlay');
const reserved = process.argv.includes('--reserved-overlay');
const parallel = reserved || named || process.argv.includes('--parallel-overlay');
const canvasOverlay = process.argv.includes('--canvas-overlay');
const sharedScale = process.argv.includes('--shared-scale');
const scaleOnly = process.argv.includes('--scale-only');
const actionsOnly = process.argv.includes('--react-actions');
const labelRow = actionsOnly || process.argv.includes('--react-label');
const react = process.argv.includes('--react');
const reloadOnly = process.argv.includes('--reload-only');
const sameEntry = process.argv.includes('--same-entry');
const startupReload = process.argv.includes('--startup-reload');
const rendererReload = process.argv.includes('--renderer-reload');
const navigationOnly = process.argv.includes('--navigation-only');
const factory = process.argv.includes('--factory-title');
const result = {version:process.versions.electron, steps:[]};
function finish(error) {
  if ('passed' in result) return;
  result.passed = !error;
  if (error) result.error = error.stack || String(error);
  fs.writeFileSync(path.join(dir,factory ? 'factory-title.json' : shellGrid ? (packaged ? 'shell-packaged.json' : 'shell-grid.json') : actionsOnly ? (packaged ? 'actions-packaged.json' : 'react-actions.json') : clipped ? (packaged ? 'clipped-packaged.json' : 'clipped-tabs.json') : doubleOverlay ? (packaged ? 'double-packaged.json' : 'double-overlay.json') : labelRow ? (packaged ? 'react-label-packaged.json' : 'react-label.json') : modal ? 'modal-title.json' : balanced ? 'balanced-overlay.json' : fullScreen ? 'full-screen-title.json' : routes ? (packaged ? 'routes-packaged.json' : 'routes-file.json') : startupReload ? 'startup-reload.json' : rendererReload ? (packaged ? 'renderer-packaged.json' : 'renderer-reload.json') : reserved ? 'reserved-overlay.json' : named ? 'named-overlay.json' : parallel ? 'parallel-overlay.json' : packaged ? 'packaged-title.json' : canvasOverlay ? 'canvas-overlay.json' : sharedScale ? 'shared-scale.json' : scaleOnly ? 'scale-only.json' : react ? 'react-overlay.json' : sameEntry ? 'same-entry.json' : reloadOnly ? 'reload.json' : navigationOnly ? 'navigation.json' : 'local-overlay.json'),JSON.stringify(result,null,2));
  app.exit(error ? 1 : 0);
}
process.on('uncaughtException',finish);
process.on('unhandledRejection',finish);
setTimeout(()=>finish(Error('Title test timed out')),21000).unref();
app.whenReady().then(async()=>{
  const {createElectronTitleWindow} = await import('../../dom-title-layout.mjs');
  const {localOverlayConstructor,bindLocalOverlay,bindPackagedOverlay} = await import('../../electron-local-overlay.mjs');
  const file = path.join(root,'view.html');
  const original = fs.readFileSync(path.join(__dirname,'open-child.html'),'utf8');
  fs.writeFileSync(file,original.replace('<header>',actionsOnly ? '<header data-actions>' : doubleOverlay ? '<header data-double>' : reserved ? '<header data-reserved>' : named ? '<header data-named>' : '<header>').replace('open-child.mjs','title.mjs'));
  for (const name of ['dom-title-layout.mjs','electron-local-overlay.mjs'])
    fs.copyFileSync(path.join(__dirname,'../../',name),path.join(root,name));
  fs.writeFileSync(path.join(root,'title.mjs'),`
    import {installLocalOverlay} from './electron-local-overlay.mjs';
    window.MutationObserver = window.ResizeObserver = class {constructor(){throw Error('Unexpected observer')}};
    const header = () => document.querySelector('header');
    const rail = document.querySelector('nav');
    window.keys = () => [...(document.querySelector('window-changer-lights')?.shadowRoot.children || [])];
    window.view = {render() {
      const clone = header().cloneNode(false);
      clone.append(rail);
      header().replaceWith(clone);
    }, applyTheme() { document.documentElement.dir = 'rtl'; }};
    window.start = async () => {
      const title = await installLocalOverlay(view,header);
      window.titleSession = title;
      if (!title.ready() || navigator.windowControlsOverlay?.visible) throw Error('No title before reveal');
      if (typeof require !== 'undefined') throw Error('Renderer isolation lost');
      return keys().length;
    };
    window.swap = () => {
      const old = keys()[0];
      view.applyTheme(); view.render(); old.click();
      return titleSession.ready() && document.querySelector('nav') === rail && keys()[0] !== old;
    };
  `);
  if (labelRow) fs.copyFileSync(path.join(dir,actionsOnly ? 'react-actions.mjs' : 'react-label.mjs'),path.join(root,'title.mjs'));
  if (react) fs.copyFileSync(path.join(dir,'react-overlay.mjs'),path.join(root,'title.mjs'));
  if (clipped || shellGrid) fs.copyFileSync(path.join(__dirname,shellGrid ? 'shell-grid.mjs' : 'clipped-tabs.mjs'),path.join(root,'title.mjs'));
  if (balanced) fs.copyFileSync(path.join(__dirname,'balanced-overlay.mjs'),path.join(root,'title.mjs'));
  if (parallel) fs.copyFileSync(path.join(__dirname,'parallel-overlay.mjs'),path.join(root,'title.mjs'));
  if (canvasOverlay) fs.copyFileSync(path.join(__dirname,'canvas-overlay.mjs'),path.join(root,'title.mjs'));
  if (packaged) {
    const assets = new Map(['view.html','title.mjs','dom-title-layout.mjs','electron-local-overlay.mjs']
      .map(name=>['/'+name,fs.readFileSync(path.join(root,name))]));
    require('electron').protocol.handle('fixture-local',request=>{
      const {hostname,pathname}=new URL(request.url);
      if (!['bundle','other'].includes(hostname) || !assets.has(pathname))
        return new Response(null,{status:404});
      return new Response(assets.get(pathname),{headers:{
        'Content-Type':pathname.endsWith('.html')?'text/html':'text/javascript'}});
    });
  }
  if (factory) {
    const entry = packaged ? origin+'/view.html' : pathToFileURL(file).href;
    const Window = localOverlayConstructor(BrowserWindow, entry, packaged ? {origin} : {});
    const prefs = {contextIsolation:true,nodeIntegration:false,sandbox:true,
      preload:path.resolve(__dirname,'../../electron-local-preload.cjs')};
    const windows = [];
    for (const titleBarOverlay of [true, {height:36}]) {
      const win = new Window({parent:windows[0],show:true,titleBarStyle:'hidden',
        titleBarOverlay,webPreferences:prefs});
      assert.ok(win instanceof BrowserWindow && !win.isVisible());
      assert.equal(win.getParentWindow(),windows[0] ?? null);
      win.setTitleBarOverlay({height:44});
      await win.loadURL(entry);
      assert.equal(await win.webContents.executeJavaScript('start()'),3);
      assert.ok(!win.isVisible());
      assert.ok(await win.webContents.executeJavaScript('titleSession.reveal()'));
      assert.ok(win.isVisible());
      assert.ok(await win.webContents.executeJavaScript('swap()'));
      windows.push(win);
      result.steps.push('overlay replaced before first show, theme and header restored');
    }
    const plain = new Window({show:false,webPreferences:prefs});
    assert.ok(plain instanceof BrowserWindow && !plain.isVisible());
    plain.destroy();
    for (const win of windows.reverse()) win.destroy();
    result.steps.push('ordinary window passed through, child and parent closed');
    return finish();
  }
  let serial = 0;
  async function make(parent,n) {
    const url = (packaged ? origin+'/view.html' : pathToFileURL(file).href) + '?' + (++serial);
    const control = createElectronTitleWindow(BrowserWindow,{parent,modal:modal && !!parent,show:true,frame:false,
      ...(fullScreen ? {fullscreen:n===3,kiosk:n===2} : {}),
      titleBarStyle:'hidden',titleBarOverlay:true,minimizable:n>=2,maximizable:n===3,
      webPreferences:{contextIsolation:true,nodeIntegration:false,sandbox:true,
        ...(labelRow || doubleOverlay || clipped || shellGrid ? {backgroundThrottling:false} : {}),
        preload:path.resolve(__dirname,'../../electron-local-preload.cjs')}});
    const w = control.win, wc = w.webContents;
    const enable = w.setEnabled, old = w.setClosable, reload = wc.reload, uncached = wc.reloadIgnoringCache;
    const load = wc.loadURL;
    const factor = wc.setZoomFactor, level = wc.setZoomLevel;
    if (packaged) {
      assert.throws(()=>bindLocalOverlay(control,url),TypeError);
      for (const bad of ['https://bundle','file://bundle','missing://bundle','fixture-local://bundle:1'])
        assert.throws(()=>bindPackagedOverlay(control,bad+'/view.html',bad),TypeError);
    }
    const bind = options => packaged ? bindPackagedOverlay(control,url,origin,options) :
      bindLocalOverlay(control,url,options);
    if (routes && packaged && n===3) {
      for (const fragments of ['#home',[null],['/other'],['#has space'],['#bad\nname']])
        assert.throws(()=>bind({fragments}),TypeError);
    }
    const fragments = ['#/home','#/settings'];
    const binding = bind(routes ? {fragments} : undefined);
    fragments.push('#/unlisted'); // must not mutate the live grant
    const state = {w,wc,load,binding,enable,factor,level,control,url,old,reload,uncached,veto:0,run:code=>wc.executeJavaScript(code)};
    w.on('close',e=>{ e.preventDefault(); ++state.veto; });
    wc.on('preload-error',(_,path,e)=>finish(e));
    wc.on('console-message',(_,level,message)=>{if (level>=3) (result.console ??= []).push(message);});
    assert.equal(w.getParentWindow(),parent || null);
    if (fullScreen) {
      let shows=0,leaves=0;
      w.on('show',()=>++shows);
      w.on('leave-full-screen',()=>++leaves);
      if (n===1) w.setFullScreen(true);
      assert.ok(w.isFullScreen() && !w.isVisible());
      if (n===3) w.setFullScreen(false);
      if (n===2) w.kiosk=false;
      if (n===1) w.fullScreen=false;
      assert.ok(!w.isFullScreen() && !w.isKiosk() && !w.isVisible() && !leaves);
      if (n===2) w.hide();
      if (n===1) { w.setKiosk(true); assert.ok(w.isFullScreen()); }
      await w.loadURL(url);
      assert.equal(await state.run('start()'),n);
      assert.ok(await state.run('swap()'));
      assert.ok(!w.isVisible() && !shows && !leaves);
      assert.ok(await state.run('titleSession.reveal()'));
      if (n===2) {
        assert.ok(!w.isVisible() && !leaves);
        w.showInactive();
      }
      assert.ok(w.isVisible() && shows===1);
      assert.equal(w.isFullScreen(),n===1);
      assert.equal(leaves,n===1?0:1);
      result.steps.push('startup '+n+' keys / '+shows+' show / '+leaves+' exits');
      return state;
    }
    await w.loadURL(url);
    if (routes && packaged && n===3) {
      await state.run('history.replaceState(null,"","#/settings")');
      w.showInactive();
      assert.ok(!w.isVisible());
    }
    assert.equal(await state.run('start()'),n);
    assert.ok(!w.isVisible() && await state.run('swap()'));
    if (startupReload) {
      let shows=0;
      w.on('show',()=>++shows);
      const cancelled=n===1;
      if (cancelled) wc.once('will-navigate',event=>event.preventDefault());
      const load=once(wc,cancelled?'did-stop-loading':'did-finish-load');
      if(n===2) wc.reloadIgnoringCache();
      else await state.run('location.reload(); void 0');
      w.showInactive();
      assert.ok(!w.isVisible());
      await load;
      assert.equal(shows,0);
      if (!cancelled) assert.equal(await state.run('start()'),n);
      assert.ok(!w.isVisible() && await state.run('titleSession.ready() && swap()'));
      assert.equal(shows,0);
      assert.ok(await state.run('titleSession.reveal()') && w.isVisible());
      assert.equal(shows,1);
      assert.equal(state.veto,0);
      result.steps.push('startup '+n+' keys, '+(cancelled?'cancelled':n===2?'main reload':'page reload')+', shows '+shows);
      return state;
    }
    assert.ok(await state.run('titleSession.reveal()') && w.isVisible());
    assert.equal(state.veto,0);
    result.steps.push('hidden, isolated, rebuilt and revealed '+n);
    return state;
  }
  const main = await make(undefined,3);
  async function enabled(state,n,expected) {
    assert.equal(state.w.isEnabled(),expected);
    assert.deepEqual(await state.run('keys().map(k=>!k.disabled)'),Array(n).fill(expected));
    assert.equal(await state.run('document.querySelectorAll("window-changer-lights").length'),1);
  }
  if (modal) {
    await main.run('window.savedKey=keys()[0]; window.states=[]; window.stopWatch=windowChangerCaption.watch(s=>states.push(s)); void 0');
    main.w.setEnabled(false);
    await enabled(main,3,false);
    main.w.setEnabled(false);
    main.w.setEnabled(true);
    await enabled(main,3,true);
    assert.deepEqual(await main.run('states.map(s=>s.suspended)'),[true,false]);
    assert.ok(await main.run('savedKey===keys()[0]'));
    result.steps.push('explicit disable, repeated write, enable, stable keys');
  }
  if (navigationOnly) {
    const {wc,w,binding,url,run} = main;
    const baseline = wc.listenerCount('did-navigate');
    w.hide();
    const arm = () => {
      binding.prepare(url);
      assert.equal(wc.listenerCount('did-navigate'),baseline+1);
      w.show();
      assert.ok(!w.isVisible());
    };
    arm(); arm();
    assert.equal(await run('windowChangerCaption.open()'),false);
    assert.equal(await run('titleSession.reveal()'),false);
    await wc.loadURL(url+'-other');
    assert.equal(wc.listenerCount('did-navigate'),baseline);
    assert.equal(await run('windowChangerCaption.open()'),false);
    await wc.loadURL(url);
    assert.equal(await run('windowChangerCaption.open()'),false);
    result.steps.push('superseded, old and unexpected documents refused');
    arm();
    await wc.loadURL(url);
    assert.equal(await run('start()'),3);
    assert.ok(!w.isVisible() && await run('titleSession.reveal()') && w.isVisible());
    assert.equal(wc.listenerCount('did-navigate'),baseline);
    result.steps.push('same URL reload authorized once after commit');
    w.hide(); arm(); binding.dispose();
    assert.equal(wc.listenerCount('did-navigate'),baseline);
    result.steps.push('pending navigation detached');
    return finish();
  }
  const child = await make(main.w,2);
  const tool = await make(child.w,1);
  if (startupReload) {
    for (const s of [tool,child,main]) {
      await click(s,0,'close');
      assert.equal(s.veto,1);
      s.binding.dispose();
    }
    return finish();
  }
  if (fullScreen) {
    for (const [s,n] of [[tool,1],[child,2],[main,3]]) {
      const {w,wc,binding,control,run}=s;
      if (n===3) w.maximize();
      w.setFullScreen(true);
      w.hide();
      let exposed=0,shows=0;
      const snapshot=()=>{ if (w.isVisible()) ++exposed; };
      w.on('show',()=>++shows);
      w.on('leave-full-screen',snapshot);
      const done=once(wc,'did-finish-load');
      wc.reloadIgnoringCache();
      if (n===1) w.setKiosk(false);
      else w.fullScreen=false;
      assert.ok(!w.isVisible() && !w.isFullScreen());
      w.showInactive();
      await done;
      assert.equal(await run('start()'),n);
      assert.ok(!w.isVisible() && !shows && !exposed);
      if (n===2) w.once('leave-full-screen',()=>w.hide());
      assert.ok(await run('titleSession.reveal()'));
      if (n===2) {
        assert.ok(!w.isVisible() && !shows);
        w.show();
      }
      assert.ok(w.isVisible() && !w.isFullScreen());
      assert.equal(w.isMaximized(),n===3);
      assert.equal(shows,1);
      await click(s,0,'close');
      assert.equal(s.veto,1);
      result.steps.push('reload '+n+' keys / '+shows+' show / zoom '+w.isMaximized());
      await run('titleSession.dispose()');
      binding.dispose();
      w.hide();
      const expired=control.deferShow();
      w.setFullScreen(true);
      w.setFullScreen(false);
      w.show();
      const latest=control.deferShow();
      assert.ok(!expired() && !w.isVisible());
      control.dispose();
      assert.ok(!latest() && !w.isVisible());
      for (const name of ['setFullScreen','setKiosk','isFullScreen','isKiosk'])
        assert.equal(w[name],BrowserWindow.prototype[name]);
      w.destroy();
      result.steps.push('cancel '+n+' stale / dispose / restore');
    }
    return finish();
  }
  if (routes) {
    for (const [s,n] of [[main,3],[child,2],[tool,1]]) {
      const {w,wc,run,binding,url} = s;
      let shows = 0, hides = 0;
      w.on('show',()=>++shows);
      w.on('hide',()=>++hides);
      const baseline = wc.listenerCount('did-navigate-in-page');
      const navigate = async (js,target) => {
        const step = once(wc,'did-navigate-in-page');
        await run(js+'; void 0');
        const [,actual,top] = await step;
        assert.ok(top);
        assert.equal(actual,target);
      };
      await run('window.originalKey=keys()[0]; void 0');
      await navigate('location.hash="/home"',url+'#/home');
      assert.ok(await run('titleSession.ready()'));
      assert.ok(await run('titleSession.reveal()'));
      assert.ok(await run('originalKey===keys()[0]'));
      await click(s,0,'close');
      assert.equal(s.veto,1);
      await navigate('history.pushState(null,"","#/settings")',url+'#/settings');
      assert.ok(await run('swap()'));
      w.setClosable(false);
      assert.ok(await run('keys()[0].disabled'));
      w.setClosable(true);
      assert.ok(await run('!keys()[0].disabled'));
      await navigate('history.replaceState(null,"","#/unlisted")',url+'#/unlisted');
      assert.equal(await run('titleSession.reveal()'),false);
      assert.ok(await run('keys().every(k=>k.disabled)'));
      await navigate('history.back()',url+'#/home');
      assert.ok(await run('titleSession.reveal()'));
      assert.equal(await run('keys().length'),n);
      assert.ok(await run('keys().every(k=>!k.disabled)'));
      assert.deepEqual([shows,hides],[0,0]);
      if (n===2) w.hide();
      if (n===1) { const minimized=once(w,'minimize'); w.minimize(); await minimized; }
      shows=hides=0;
      const loaded = once(wc,'did-finish-load');
      if (n===3) await run('location.reload(); void 0');
      else if (n===2) { wc.reloadIgnoringCache(); w.showInactive(); }
      else wc.reload();
      await loaded;
      assert.equal(wc.getURL(),url+'#/home');
      assert.equal(await run('start()'),n);
      if (n===2) assert.ok(!w.isVisible());
      assert.equal(w.isMinimized(),n===1);
      assert.ok(await run('titleSession.reveal()'));
      assert.deepEqual([shows,hides],[n===2?1:0,0]);
      if (n===1) {const back=once(w,'restore'); w.restore(); await back;}
      await navigate('location.hash="/settings"',url+'#/settings');
      await click(s,0,'close');
      assert.equal(s.veto,2);
      if (packaged) {
        await navigate('history.pushState(null,"","?foreign#/home")',url.split('?')[0]+'?foreign#/home');
        assert.equal(await run('titleSession.reveal()'),false);
        assert.ok(await run('keys().every(k=>k.disabled)'));
        await navigate('history.back()',url+'#/settings');
        assert.ok(await run('titleSession.reveal()'));
      }
      await run('titleSession.dispose()');
      assert.equal(await run('keys().length'),0);
      binding.dispose();
      assert.equal(wc.listenerCount('did-navigate-in-page'),baseline-1);
      if (packaged && n===1) {
        w.hide();
        const strict = bindPackagedOverlay(s.control,url,origin);
        await wc.loadURL(url);
        assert.equal(await run('start()'),1);
        await navigate('location.hash="/settings"',url+'#/settings');
        assert.equal(await run('titleSession.reveal()'),false);
        assert.ok(!w.isVisible());
        strict.dispose();
        result.steps.push('default binding still requires exact URL');
      }
      result.steps.push('routes '+n+' keys, veto, refresh, visibility, history, detach');
    }
    return finish();
  }
  if (rendererReload) {
    for (const [state,n] of [[main,3],[child,2],[tool,1]]) {
      const {w,wc,run,binding,url} = state;
      if(n===2) w.hide();
      if(n===1) {const min=once(w,'minimize'); w.minimize(); await min;}
      let shows=0, hides=0;
      w.on('show',()=>++shows);
      w.on('hide',()=>++hides);
      const listeners=()=>['did-start-navigation','did-navigate','did-stop-loading','did-fail-load']
        .map(key=>wc.listenerCount(key));
      const baseline=listeners();
      if(packaged && n===3) {
        await run(`new Promise(resolve=>{
          const child=document.createElement('iframe');
          child.onload=()=>resolve(true);
          child.src='view.html?embed';
          document.body.append(child);
        })`);
        assert.ok(await run('titleSession.ready()'));
        assert.deepEqual(listeners(),baseline);
        result.steps.push('embedded document leaves top title active');
      }
      const loaded=once(wc,'did-finish-load');
      const starting=once(wc,'did-start-navigation');
      await run('location.reload(); void 0');
      await starting;
      if(n===2) { w.showInactive(); assert.ok(!w.isVisible()); }
      await loaded;
      assert.equal(wc.getURL(),url);
      assert.equal(await run('start()'),n);
      assert.equal(w.isMinimized(),n===1);
      if(n===2) assert.ok(!w.isVisible());
      assert.ok(await run('titleSession.reveal()'));
      assert.deepEqual([shows,hides],[n===2?1:0,0]);
      if(n===1) { const restored=once(w,'restore'); w.restore(); await restored; }
      assert.ok(w.isVisible() && await run('swap()'));
      await click(state,0,'close');
      assert.equal(state.veto,1);
      result.steps.push('renderer reload '+n+' keys, shows '+shows);
      assert.deepEqual(listeners(),baseline);
      if (n===3) {
        if(packaged) w.hide();
        wc.once('will-navigate', event=>{
          if (packaged) {w.showInactive(); assert.ok(!w.isVisible());}
          event.preventDefault();
        });
        const stopped=once(wc,'did-stop-loading');
        await run('location.reload(); void 0');
        await stopped;
        assert.deepEqual(listeners(),baseline);
        assert.ok(w.isVisible() && await run('titleSession.ready()'));
        await click(state,0,'close');
        assert.equal(state.veto,2);
        result.steps.push('veto preserves the original title and commands');
      }
      if (n===2) {
        w.hide();
        const away=once(wc,'did-finish-load');
        await run('location.search = "?other"; void 0');
        await away;
        assert.equal(await run('windowChangerCaption.open()'),false);
        await wc.loadURL(url);
        assert.equal(await run('windowChangerCaption.open()'),false);
        const again=once(wc,'did-finish-load');
        await run('location.reload(); void 0');
        await again;
        assert.equal(await run('windowChangerCaption.open()'),false);
        assert.deepEqual(listeners(),baseline);
        result.steps.push('other query, return and reload cannot reclaim the old grant');
      }
      if (packaged && n===1) {
        const leaving=once(wc,'did-finish-load');
        await run('location.assign("fixture-local://other/view.html?3"); void 0');
        await leaving;
        assert.equal(await run('windowChangerCaption.open()'),false);
        assert.deepEqual(listeners(),baseline);
        result.steps.push('different packaged host has no commands');
      }
      binding.dispose();
      assert.deepEqual(listeners(),[baseline[0]-1,...baseline.slice(1)]);
    }
    return finish();
  }
  if (sharedScale) {
    const contexts = [main,child,tool];
    const sample = async s => s.run('[devicePixelRatio,keys()[0].getBoundingClientRect().width,keys().length]');
    const initial = await Promise.all(contexts.map(sample));
    for (const [source,factor] of [[child,1.4],[tool,0.9],[main,1]]) {
      source.wc.setZoomFactor(factor);
      await source.run('true');
      const values = await Promise.all(contexts.map(sample));
      result.steps.push({factor,observed:contexts.map(s=>s.wc.getZoomFactor()),values});
      values.forEach(([ratio,width,n],i)=>{
        assert.equal(n,3-i);
        assert.ok(Math.abs(width*ratio/initial[i][0]-20)<0.1);
      });
    }
    return finish();
  }
  if (scaleOnly) {
    for (const state of [main,child,tool]) {
      const {wc,run} = state;
      const inspect = async () => run(`(() => {
        const key = keys()[0], rail = document.querySelector("nav"), host = key.getRootNode().host;
        const dot = getComputedStyle(key,"::before");
        return [devicePixelRatio, key.getBoundingClientRect().width, parseFloat(dot.width),
          parseFloat(getComputedStyle(host).zoom), getComputedStyle(rail).zoom, keys().length];
      })()`);
      const [dpi,,,,,n] = await inspect();
      for (const zoom of [1.25,1.5,0.8,1]) {
        if (zoom === 1.5 || zoom === 1) wc.setZoomLevel(Math.log(zoom)/Math.log(1.2));
        else wc.setZoomFactor(zoom);
        await run('true');
        const [dpr,width,dot,correction,rail,count] = await inspect();
        result.steps.push({n,zoom,dpr,width,dot,correction,rail,count});
        assert.equal(count,n);
        assert.ok(Math.abs(dpr/dpi-zoom)<0.01);
        assert.ok(Math.abs(width*dpr/dpi-20)<0.1);
        assert.ok(Math.abs(dot*correction*dpr/dpi-12)<0.1);
        assert.equal(rail,'1');
        assert.ok(await run('swap()'));
      }
      await run('titleSession.dispose()');
      state.binding.dispose();
      assert.equal(wc.setZoomFactor,state.factor);
      assert.equal(wc.setZoomLevel,state.level);
    }
    return finish();
  }
  async function click(s,i,event) {
    const done = once(s.w,event);
    await s.run('keys()['+i+'].click()');
    await done;
    result.steps.push(event+' slot '+i);
  }
  async function captureTitle(state,name) {
    const dimensions = await state.run('keys().map(k=>[parseFloat(getComputedStyle(k).width),parseFloat(getComputedStyle(k,"::before").width)])');
    assert.deepEqual(dimensions,Array(dimensions.length).fill([20,12]));
    const image = await state.wc.capturePage({x:0,y:0,width:state.w.getContentSize()[0],height:36});
    assert.ok(!image.isEmpty());
    fs.writeFileSync(path.join(dir,'modal-'+name+'.png'),image.toPNG());
    result.steps.push({name,dimensions});
  }
  if (modal) {
    await enabled(main,3,false);
    await enabled(child,2,false);
    await enabled(tool,1,true);
    await captureTitle(main,'blocked');
    await captureTitle(tool,'tool');
    child.w.setClosable(false);
    await click(tool,0,'close');
    await enabled(child,2,false);
    assert.equal(tool.veto,1);
    assert.ok(await child.run('swap()'));
    await enabled(child,2,false);
    result.steps.push('nested modal, veto, disabled owner rebuilt');
    tool.w.hide();
    assert.deepEqual(await child.run('keys().map(k=>k.disabled)'),[true,false]);
    child.w.setClosable(true);
    await enabled(child,2,true);
    await captureTitle(child,'child');
    await enabled(main,3,false);
    tool.w.show();
    await enabled(child,2,false);
    tool.w.destroy();
    await enabled(child,2,true);
    await enabled(main,3,false);
    result.steps.push('hide, reshow and destroy affect direct owner only');
    child.w.hide();
    await enabled(main,3,true);
    assert.equal(await main.run('windowChangerCaption.close(states[1].id,states[1].revision)'),false);
    assert.equal(main.veto,0);
    assert.ok(await main.run('savedKey===keys()[0]'));
    child.w.show();
    await enabled(main,3,false);
    child.w.destroy();
    await enabled(main,3,true);
    await captureTitle(main,'restored');
    for (const hide of ['hide','minimize']) {
      const previous = await main.run('states.at(-1)');
      if (hide==='hide') { main.w.hide(); main.w.show(); }
      else {
        await click(main,1,'minimize');
        const back=once(main.w,'restore');
        main.w.restore(); await back;
      }
      await enabled(main,3,true);
      assert.equal(await main.run('windowChangerCaption.close('+previous.id+','+previous.revision+')'),false);
      assert.equal(main.veto,0);
      result.steps.push(hide+' and resume reject earlier command');
    }
    await click(main,0,'close');
    assert.equal(main.veto,1);
    await main.run('stopWatch(); titleSession.dispose()');
    main.binding.dispose();
    assert.equal(main.w.setEnabled,main.enable);
    result.steps.push('old command rejected, fresh close once, methods restored');
    return finish();
  }
  if (parallel || balanced || labelRow || clipped || shellGrid) {
    for (const [s,n] of [[main,3],[child,2],[tool,1]]) {
      const {w,wc,run}=s;
      const dpi=await run('devicePixelRatio');
      if (clipped || shellGrid) {
        // The last value sets the optional separator width or tab count.
        for (const [dir,reverse,factor,count] of shellGrid ? [
          ['ltr',false,1,0],['rtl',true,1.25,48],['rtl',false,0.8,0],
          ['ltr',true,1.75,16],['ltr',false,1,24]] : [['ltr',false,1,2],['rtl',true,1.25,12],
          ['rtl',false,0.8,30],['ltr',true,1.75,22],['ltr',false,1,5]]) {
          wc.setZoomFactor(factor);
          await run('true');
          const sample=await run('sample(...'+JSON.stringify([dir,reverse,count])+')');
          result.steps.push({n,dir,reverse,factor,...(shellGrid?{spacer:count}:{count}),sample});
          assert.ok(sample.ready && sample.focus && sample.command && sample.stable && sample.count===n);
          assert.ok(Math.abs(sample.left*factor-8)<0.04 && sample.separate && sample.filled);
          assert.ok(Math.abs(sample.width*factor-20)<0.1 && Math.abs(sample.dot*factor-12)<0.1);
          if (shellGrid) assert.ok(sample.hit);
          else if (count>=12) assert.ok(sample.overflow && sample.ends);
        }
        await run('new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(()=>r(true))))');
        const frame=await wc.capturePage({x:0,y:0,width:w.getContentSize()[0],height:36});
        assert.ok(!frame.isEmpty());
        fs.writeFileSync(path.join(dir,(shellGrid?'shell-grid-':'clipped-tabs-')+n+'.png'),frame.toPNG());
        assert.ok(await run(shellGrid?'replaceEdge()':'switchRail()'));
        assert.equal(s.veto,0);
        result.steps.push((shellGrid?'replace edge ':'tabs to grid and back ')+n);
      } else if (labelRow) {
        for (const [mode,dir,reverse,padded,dark,factor] of actionsOnly ? [
          ['actions','ltr',false,true,false,1],['many','rtl',false,true,true,1.25],
          ['both','rtl',true,true,false,0.8],['actions','ltr',true,false,false,1.5],
          ['single','rtl',false,true,true,1.25],['many','ltr',false,true,n===3,1]] : [
          ['both','ltr',false,true,false,1],['paired','ltr',false,true,true,1.25],['long','rtl',false,true,true,1.25],
          ['heading','rtl',true,true,false,1.25],['level','ltr',false,true,true,1],
          ['alone','ltr',true,false,false,0.8],['trailing','rtl',true,true,false,1.5],
          ['both','rtl',false,false,true,1],['both','ltr',false,true,n===3,1]]) {
          wc.setZoomFactor(factor);
          await run('true');
          const sample=await run('sample(...'+JSON.stringify([mode,dir,reverse,padded,dark])+')');
          result.steps.push({n,mode,dir,reverse,padded,dark,factor,sample});
          assert.ok(sample.ready && sample.stable && sample.focus && sample.action && sample.count===n);
          assert.ok(sample.full && sample.separate && sample.truncate && Math.abs(sample.left*factor-Math.max(8,sample.padding*factor))<0.04);
          assert.ok(Math.abs(sample.width*factor-20)<0.1 && Math.abs(sample.dot*factor-12)<0.1);
        }
        // Occluded windows on the isolated desktop may still expose the
        // previous zoom frame. Explicitly present the last theme before capture.
        await run('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))');
        const frame=await wc.capturePage({x:0,y:0,width:w.getContentSize()[0],height:36});
        assert.ok(!frame.isEmpty());
        const bitmap=frame.toBitmap();
        assert.deepEqual([...bitmap.subarray(0,3)],n===3?[44,39,37]:[247,245,244]);
        fs.writeFileSync(path.join(dir,(actionsOnly ? 'react-actions-' : 'react-label-')+n+'.png'),frame.toPNG());
      } else if (balanced) {
        for (const [dir,reverse,factor] of [['ltr',false,1],['rtl',true,1.25],['rtl',false,0.8],...(doubleOverlay ? [['ltr',false,1.75]] : []),['ltr',true,1]]) {
          wc.setZoomFactor(factor);
          await run('true');
          const sample=await run('sample(...'+JSON.stringify([dir,reverse,factor])+')');
          result.steps.push({n,dir,reverse,factor,sample});
          assert.ok(sample.ready && sample.focus && sample.command && sample.stable && sample.count===n);
          assert.ok(Math.abs(sample.left*factor-8)<0.04 && Math.abs(sample.shift)<0.02 && sample.separate);
          assert.ok(Math.abs(sample.width*factor-20)<0.1 && Math.abs(sample.dot*factor-12)<0.1);
        }
      } else for (const [mode,dir,side,explicit,factor] of named ? [
        ['named','ltr','both',false,1],['named','rtl','both',true,1.25],
        ['named','ltr','start',true,0.8],['named','rtl','end',false,1.5],
        ['named','ltr','both',true,1],['grid','rtl','both',true,1],['named','ltr','both',false,1]
      ] : [
        ['grid','ltr','both',true,1.25],['grid','rtl','both',false,0.8],
        ...(reserved ? [['named','ltr','both',true,1],['named','rtl','start',true,1.25]] : []),
        ['grid','ltr','start',false,1],['grid','rtl','end',true,1.5],
        ['flex','rtl','start',false,1],['reverse','rtl','both',false,0.9],
        ['reverse','ltr','end',false,1.25],['flex','ltr','both',false,1]]) {
        wc.setZoomFactor(factor);
        await run('true');
        const value=await run('sample(...'+JSON.stringify([mode,dir,side,explicit])+')');
        result.steps.push({n,mode,dir,side,explicit,factor,value});
        const {ready,ratio,left,width,dot,count,focus,command,stable,dots,separate,sheet}=value;
        assert.ok(ready && focus && command && stable && separate && sheet && count===n);
        assert.ok(Math.abs(left*factor-8)<0.04 && Math.abs(ratio/dpi-factor)<0.01 &&
          Math.abs(width*ratio/dpi-20)<0.1 && Math.abs(dot*ratio/dpi-12)<0.1);
        assert.equal(typeof value.windowFocused,'boolean');
        assert.deepEqual(dots,value.windowFocused ?
          ['rgb(255, 95, 87)','rgb(255, 189, 46)','rgb(40, 200, 64)'].slice(0,n) :
          Array(n).fill('rgb(181, 181, 181)'));
      }
      if (balanced) {
        if (doubleOverlay) {
          assert.ok(await run('verifySpace()'));
          await run('new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(()=>r(true))))');
          const frame = await wc.capturePage({x:0,y:0,width:w.getContentSize()[0],height:36});
          assert.ok(!frame.isEmpty());
          fs.writeFileSync(path.join(dir,'double-overlay-'+n+'.png'),frame.toPNG());
        } else if (n===3) {
          const frame = await wc.capturePage({x:0,y:0,width:w.getContentSize()[0],height:36});
          if (!frame.isEmpty()) fs.writeFileSync(path.join(dir,'balanced-overlay.png'),frame.toPNG());
        }
        assert.ok(await run('swap() && narrow()'));
      }
      if (reserved) {
        const widths=await run('checkWidth()');
        result.steps.push({n,widths});
        assert.ok(widths && widths.restored && widths.filled && widths.updated);
        const frame=await wc.capturePage({x:0,y:0,width:w.getContentSize()[0],height:36});
        assert.ok(!frame.isEmpty());
        fs.writeFileSync(path.join(dir,'reserved-overlay-'+n+'.png'),frame.toPNG());
      }
      if (named) {
        assert.ok(await run('checkAreas()'));
        const image = await wc.capturePage({x:0,y:0,width:w.getContentSize()[0],height:36});
        assert.ok(!image.isEmpty());
        fs.writeFileSync(path.join(dir,'named-overlay-'+n+'.png'),image.toPNG());
      }
      if (parallel && !named && !reserved && n === 3) {
        assert.ok(await run('navigation()'));
        result.steps.push('inline navigation LTR RTL');
      }
      assert.ok(await run('swap() && refuse()'));
      const loaded=once(wc,'did-finish-load');
      w.reload();
      await loaded;
      assert.equal(await run('start()'),n);
      assert.ok(w.isVisible() && await run('titleSession.reveal()'));
      result.steps.push('reload '+n);
    }
    await click(tool,0,'close');
    tool.w.setClosable(false);
    assert.ok(await tool.run('keys()[0].disabled'));
    tool.w.setClosable(true);
    await click(child,1,'minimize');
    const restored=once(child.w,'restore');
    child.w.restore(); await restored;
    await click(main,2,'maximize');
    await click(main,2,'unmaximize');
    for (const s of [tool,child,main]) {
      assert.ok(await s.run('detach()'));
      s.binding.dispose();
      assert.equal(s.wc.setZoomFactor,s.factor);
      s.control.dispose();
      s.w.destroy();
    }
    assert.deepEqual([main.veto,child.veto,tool.veto],[0,0,1]);
    result.steps.push('permissions, veto, rejection, recovery and teardown');
    return finish();
  }
  if (packaged) {
    for (const [s,n] of [[main,3],[child,2],[tool,1]]) {
      const {w,wc,run,binding,url} = s;
      w.hide();
      for (const bad of [url.replace('bundle','other'),url.replace('bundle','bundle:123'),
          url.replace('bundle','other@bundle'),pathToFileURL(file).href])
        assert.throws(()=>binding.prepare(bad),TypeError);
      binding.prepare(url);
      w.showInactive();
      assert.ok(!w.isVisible());
      await wc.loadURL(url.replace('bundle','other'));
      assert.equal(await run('windowChangerCaption.open()'),false);
      assert.ok(!w.isVisible());
      binding.prepare(url);
      await wc.loadURL(url);
      assert.equal(await run('start()'),n);
      assert.ok(await run('titleSession.reveal()') && w.isVisible());
      const loaded = once(wc,'did-finish-load');
      wc.reloadIgnoringCache();
      await loaded;
      assert.equal(await run('start()'),n);
      assert.ok(await run('swap()'));
      assert.ok(await run('titleSession.reveal()'));
      await click(s,0,'close');
      assert.equal(s.veto,1);
      result.steps.push('packaged document, foreign origin refusal, reload and veto '+n);
    }
    await click(child,1,'minimize');
    const restored=once(child.w,'restore');
    child.w.restore(); await restored;
    await click(main,2,'maximize');
    await click(main,2,'unmaximize');
    for (const s of [tool,child,main]) {
      await s.run('titleSession.dispose()');
      s.binding.dispose();
      assert.equal(s.wc.loadURL,s.load);
      assert.equal(s.w.setClosable,s.old);
      assert.equal(await s.run('keys().length'),0);
      s.control.dispose();
      s.w.destroy();
    }
    return finish();
  }
  if (canvasOverlay) {
    for (const [s,n] of [[main,3],[child,2],[tool,1]]) {
      const {w,wc,run}=s;
      const dpi = await run('devicePixelRatio');
      for (const [factor,layout,dir] of [[0.8,'grid','ltr'],[1.25,'flex','rtl'],[1.5,'grid','rtl'],[1,'flex','ltr']]) {
        wc.setZoomFactor(factor);
        await run('true');
        const value = await run('sample("'+layout+'","'+dir+'",36)');
        result.steps.push({n,factor,layout,dir,value});
        const [ready,ratio,width,dot,count,held,rail,zoom]=value;
        assert.ok(ready && held && rail && count===n && zoom==='1');
        assert.ok(Math.abs(ratio/dpi-factor)<0.01 && Math.abs(width*ratio/dpi-20)<0.1 && Math.abs(dot*ratio/dpi-12)<0.1);
        if (factor===0.8) {
          assert.deepEqual(await run('sample("flex","ltr",21)'),[false,true,false]);
          assert.equal((await run('sample("flex","ltr",36)'))[0],true);
        }
        assert.ok(await run('swap()'));
      }
      const loaded=once(wc,'did-finish-load');
      w.reload();
      await loaded;
      assert.equal(await run('start()'),n);
      assert.ok(w.isVisible() && await run('titleSession.reveal()'));
      result.steps.push('reload '+n);
    }
    await click(tool,0,'close');
    tool.w.setClosable(false);
    assert.ok(await tool.run('keys()[0].disabled'));
    tool.w.setClosable(true);
    await click(child,1,'minimize');
    const back=once(child.w,'restore');
    child.w.restore(); await back;
    await click(main,2,'maximize');
    await click(main,2,'unmaximize');
    child.w.setMaximizable(true);
    assert.equal(await child.run('keys().length'),3);
    child.w.setMinimizable(false);
    assert.equal(await child.run('keys().length'),2);
    for (const s of [tool,child,main]) {
      assert.ok(await s.run('detachCanvas()'));
      s.binding.dispose();
      assert.equal(s.wc.setZoomFactor,s.factor);
    }
    assert.deepEqual([main.veto,child.veto,tool.veto],[0,0,1]);
    result.steps.push('permission changes, veto, mixed-surface refusal, restoration');
    return finish();
  }
  if (sameEntry) {
    for (const [s,n,load] of [[main,3,()=>main.w.loadURL(main.url)],
        [child,2,()=>child.w.loadFile(file,{search:'?2'})],[tool,1,()=>tool.wc.loadURL(tool.url)]]) {
      const {w,wc,run,binding,url}=s;
      const counts=()=>['did-navigate','did-stop-loading','did-fail-load'].map(k=>wc.listenerCount(k));
      const baseline=counts();
      let reveals=0;
      if (n!==3) w.hide();
      w.on('show',()=>++reveals);
      const loaded=load();
      if (n!==3) w.showInactive();
      assert.equal(w.isVisible(),n===3);
      await loaded;
      assert.equal(wc.getURL(),url);
      assert.deepEqual(counts(),baseline);
      assert.equal(await run('start()'),n);
      assert.equal(w.isVisible(),n===3);
      assert.ok(await run('titleSession.reveal()') && w.isVisible());
      assert.equal(reveals,n===3?0:1);
      await click(s,0,'close');
      assert.equal(s.veto,1);
      result.steps.push('exact entry '+n+' keys, shows '+reveals);
      w.hide();
      if(n===1) {
        const markup=fs.readFileSync(file);
        fs.unlinkSync(file);
        try {
          const stopped=once(wc,'did-stop-loading');
          const missing=wc.loadURL(url);
          w.show();
          await assert.rejects(missing);
          await stopped;
          assert.ok(!w.isVisible());
          assert.deepEqual(counts(),baseline);
        } finally { fs.writeFileSync(file,markup); }
        await wc.loadURL(url);
        assert.equal(await run('windowChangerCaption.open()'),false);
        binding.prepare(url);
        await wc.loadURL(url);
        assert.equal(await run('start()'),n);
        assert.ok(!w.isVisible() && await run('titleSession.reveal()') && w.isVisible());
        result.steps.push('failed load stayed hidden, explicit retry revealed once');
      } else {
        await wc.loadURL(url+'0');
        assert.equal(await run('windowChangerCaption.open()'),false);
        await wc.loadURL(url);
        assert.equal(await run('windowChangerCaption.open()'),false);
        result.steps.push('different query and implicit return refused');
      }
      binding.dispose();
      assert.equal(wc.loadURL,s.load);
      assert.deepEqual(counts(),baseline);
    }
    return finish();
  }
  if (reloadOnly) {
    for (const [state, invoke, n] of [[main,()=>main.w.reload(),3],
        [child,()=>child.wc.reloadIgnoringCache(),2],[tool,()=>tool.wc.reload(),1]]) {
      const {wc,w,run,binding} = state;
      const listeners = () => ['did-navigate','did-stop-loading'].map(k=>wc.listenerCount(k));
      const baseline = listeners();
      const hide = n===2;
      if (hide) w.hide();
      let shown = 0, hidden = 0;
      w.on('show',()=>++shown);
      w.on('hide',()=>++hidden);
      const loaded = once(wc,'did-finish-load');
      invoke();
      if (hide) w.showInactive();
      assert.equal(w.isVisible(),!hide);
      await loaded;
      assert.deepEqual(listeners(),baseline);
      assert.equal(await run('start()'),n);
      assert.equal(w.isVisible(),!hide);
      assert.ok(await run('titleSession.reveal()') && w.isVisible());
      assert.deepEqual([shown,hidden],[hide?1:0,0]);
      await click(state,0,'close');
      assert.equal(state.veto,1);
      result.steps.push('reloaded '+n+' keys, show/hide '+shown+'/'+hidden);
      if (n === 3) {
        w.closable = false;
        assert.ok(await run('keys()[0].disabled'));
        w.closable = true;
        await click(state,2,'maximize');
        const before = w.listenerCount('unmaximize');
        w.maximizable = false;
        assert.equal(await run('keys().length'),3);
        assert.equal(w.listenerCount('unmaximize'),before+1);
        await click(state,2,'unmaximize');
        assert.equal(await run('keys().length'),2);
        assert.equal(w.listenerCount('unmaximize'),before);
        result.steps.push('property writes and restore-only permission retired');
      }
      if (n === 1) {
        await wc.executeJavaScript('window.onbeforeunload = () => false; void 0',true);
        const veto = once(wc,'will-prevent-unload');
        const stopped = once(wc,'did-stop-loading');
        w.hide();
        invoke();
        w.show();
        await veto;
        result.steps.push("veto reached");
        await stopped;
        assert.deepEqual(listeners(),baseline);
        assert.ok(w.isVisible() && await run('titleSession.ready()'));
        await click(state,0,'close');
        assert.equal(state.veto,2);
        await run('window.onbeforeunload = null');
        result.steps.push('veto retained original document and released pending show');
      }
      binding.dispose();
      assert.equal(wc.reload,state.reload);
      assert.equal(wc.reloadIgnoringCache,state.uncached);
    }
    return finish();
  }
  await click(tool,0,'close');
  assert.deepEqual([main.veto,child.veto,tool.veto],[0,0,1]);
  tool.w.setClosable(false);
  assert.ok(await tool.run('keys()[0].disabled'));
  tool.w.setClosable(true);
  assert.ok(await tool.run('!keys()[0].disabled'));
  await click(tool,0,'close');
  tool.w.destroy();
  await click(child,1,'minimize');
  const back = once(child.w,'restore');
  child.w.restore(); await back;
  child.w.setMaximizable(true);
  assert.equal(await child.run('keys().length'),3);
  await click(child,2,'maximize');
  await click(child,2,'unmaximize');
  child.w.setMinimizable(false);
  child.w.setMaximizable(false);
  assert.equal(await child.run('keys().length'),1);
  result.steps.push('permission writes 2-3-1');
  child.w.destroy();
  main.w.hide();
  main.binding.prepare(main.url);
  assert.equal(await main.run('windowChangerCaption.open()'),false);
  main.w.showInactive();
  assert.ok(!main.w.isVisible());
  await main.wc.loadURL(main.url+'wrong');
  assert.equal(await main.run('windowChangerCaption.open()'),false);
  assert.ok(!main.w.isVisible());
  main.binding.prepare(main.url);
  await main.wc.loadURL(main.url);
  assert.equal(await main.run('start()'),3);
  assert.ok(await main.run('titleSession.reveal()'));
  assert.equal(await main.run('windowChangerCaption.close(1,0)'),false);
  assert.equal(main.veto,0);
  result.steps.push('wrong URL and old generation denied');
  await click(main,0,'close');
  assert.equal(main.veto,1);
  await main.run('titleSession.dispose()');
  assert.equal(await main.run('keys().length'),0);
  main.binding.dispose(); main.binding.dispose();
  assert.equal(main.w.setClosable,main.old);
  main.control.dispose();
  result.steps.push('detached and original method restored');
  finish();
});
