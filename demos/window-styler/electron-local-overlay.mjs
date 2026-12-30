// Optional local-document bridge for Electron's native overlay. The main
// process owns all decisions. Never expose ipcRenderer or accept a window id.
import {electronTitleConstructor, installElectronTitle} from './dom-title-layout.mjs';

const channel = 'window-changer:local-caption:v1';
let sequence = 0;

// A trusted window factory owns one fixed entry. Snapshot its grants before
// any windows exist. Each instance retains its own command and reload state.
export function localOverlayConstructor(BrowserWindow, entry, {origin, fragments = []} = {}) {
  const url = new URL(entry).href;
  if (!Array.isArray(fragments)) throw TypeError('Expected literal fragments');
  const options = {fragments:fragments.slice()};
  return electronTitleConstructor(BrowserWindow, control => {
    if (origin === undefined) bindLocalOverlay(control, url, options);
    else bindPackagedOverlay(control, url, origin, options);
  });
}

export function bindLocalOverlay(control, entry, options) {
  return bindOverlay(control, entry, url => url.protocol === 'file:' && !url.host, options);
}

// Opt-in only for the host's own packaged, standard + secure scheme. The
// origin must be a main-process constant, independent of the requested URL.
// Electron's URL.origin may be "null" for these schemes, so pin both parts.
export function bindPackagedOverlay(control, entry, origin, options) {
  if (typeof origin !== 'string' || !/^[a-z][a-z0-9+.-]*:\/\/[a-z0-9][a-z0-9.-]*$/.test(origin))
    throw TypeError('Expected a fixed packaged origin');
  const base = new URL(origin);
  const scheme = base.protocol.slice(0,-1);
  if (['file','http','https','ws','wss','ftp','data','blob','about','javascript','chrome',
       'chrome-extension','devtools','filesystem'].includes(scheme) ||
      control.win.webContents.session.protocol.isProtocolHandled(scheme) !== true)
    throw TypeError('Expected a locally registered packaged scheme');
  return bindOverlay(control, entry, url => url.protocol === base.protocol && url.host === base.host &&
    !url.username && !url.password && url.pathname.startsWith('/'), options);
}

function bindOverlay(control, entry, accepts, {fragments = []} = {}) {
  // A route never authorizes a new document. Freeze the main process list
  // before loading, and compare the serialized path and query byte for byte.
  if (!Array.isArray(fragments)) throw TypeError('Expected a list of literal fragments');
  const routes = new Set(fragments);
  for (const fragment of routes) {
    if (typeof fragment !== 'string' || !fragment.startsWith('#') ||
        new URL(fragment, 'file:///').href !== 'file:///' + fragment)
      throw TypeError('Expected a serialized URL fragment');
  }
  const {win} = control;
  const wc = win.webContents;
  const ipc = wc.ipc;
  if (!ipc || typeof ipc.handle !== 'function') throw TypeError('Expected per-WebContents IPC');
  let page, reload, disposed = false;
  const undo = [];
  function clearCommit() {
    wc.removeListener('did-navigate', committed);
    wc.removeListener('did-stop-loading', clearCommit);
    wc.removeListener('did-fail-load', failed);
  }
  function failed(_event, code, _message, _url, mainFrame) {
    if (!mainFrame || code === -3) return; // ERR_ABORTED also covers a veto.
    // A failed load can replace the document with an error page that
    // retains the original URL. It must never claim or reveal the title.
    clearCommit();
    endReload();
    page.committed = page.ready = false;
    page.frame = null;
  }
  function committed(_event, url) {
    clearCommit();
    page.committed = url === page.url;
  }
  function endReload() {
    wc.removeListener('did-navigate', reloaded);
    wc.removeListener('did-stop-loading', cancelled);
    wc.removeListener('did-fail-load', failed);
    const old = reload;
    reload = undefined;
    return old;
  }
  function cancelled() {
    // Beforeunload can veto a reload. Keep the existing document and
    // release only a pending show that the host actually requested.
    const request = endReload();
    if (request && request.from.ready && live(request.from)) request.release();
  }
  function reloaded(_event, url) {
    const request = endReload();
    if (!request || disposed || request.from !== page) return;
    page = {url:page.url, urls:page.urls, id:++sequence, release:request.release, frame:null,
      committed:request.allowed && url === page.url, ready:false, revision:0, inPlace:request.inPlace};
  }
  function armReload(allowed) {
    const inPlace = win.isVisible() || win.isMinimized();
    const release = !allowed || inPlace ? () => true : control.deferShow();
    // A claimed title can reload before its initial reveal. If navigation
    // is vetoed, its original renderer still has to explicitly commit.
    if (allowed && !page.ready) page.release = release;
    reload = {from:page, allowed, inPlace, release};
    wc.once('did-navigate', reloaded);
    wc.once('did-stop-loading', cancelled);
    wc.on('did-fail-load', failed);
  }
  // location.reload() bypasses WebContents.reload(). Only the committed
  // main frame may replace itself at the exact same entry. A different
  // document retires the old grant even if Chromium reuses WebFrameMain.
  function navigationStarted(event) {
    if (disposed || !event.isMainFrame || event.isSameDocument) return;
    if (reload) {
      if (event.url !== page.url) reload.allowed = false;
      return;
    }
    if (!page.committed) return;
    armReload(event.url === page.url && event.frame === page.frame &&
      event.initiator === page.frame && live(page));
  }
  function prepare(url) {
    const target = new URL(url);
    if (!accepts(target) || disposed || win.isDestroyed() ||
        win.isVisible() || win.isMinimized()) throw TypeError('Expected a hidden window and trusted local page');
    endReload();
    const release = control.deferShow();
    // Until the next main document commits, the previous page can have the
    // same URL and WebFrameMain. It must not claim the new generation.
    clearCommit();
    const urls = new Set([target.href]);
    const base = target.href.split('#',1)[0];
    for (const fragment of routes) urls.add(base + fragment);
    page = {url:target.href, urls, id:++sequence, release, frame:null, committed:false, ready:false, revision:0};
    wc.once('did-navigate', committed);
    wc.once('did-stop-loading', clearCommit);
    wc.on('did-fail-load', failed);
  }
  function routed(_event, url, mainFrame) {
    if (!mainFrame || disposed || reload || !page.committed || wc.isDestroyed() ||
        win.isDestroyed() || wc.mainFrame.url !== url || (page.frame && page.frame !== wc.mainFrame)) return;
    page.suspended = !page.urls.has(url);
    if (!page.suspended) page.url = url;
    if (!page.frame) return;
    // Invalidate any press started on another route, including a round trip.
    ++page.revision;
    page.frame.send(channel, model(page));
  }
  function live(p) {
    return !disposed && p === page && !win.isDestroyed() && !wc.isDestroyed() &&
      !p.suspended && p.frame && p.frame === wc.mainFrame && p.frame.url === p.url;
  }
  function model(p) {
    const maximize = win.isMaximizable();
    const restoreOnly = !maximize && win.isMaximized();
    win.removeListener('unmaximize', refresh);
    if (restoreOnly) win.once('unmaximize', refresh);
    p.enabled = win.isEnabled();
    return {id:p.id, revision:p.revision, suspended:!!p.suspended || !p.enabled, close:win.isClosable(), zoomFactor:wc.getZoomFactor(),
      minimize:win.isMinimizable(), maximizeRestore:maximize || restoreOnly};
  }
  function syncEnabled() {
    if (live(page) && page.enabled !== win.isEnabled()) refresh();
  }
  function refresh() {
    if (!live(page)) return;
    ++page.revision;
    page.frame.send(channel, model(page));
  }
  function handle(event, verb, id, revision) {
    const p = page;
    if (disposed || reload || win.isDestroyed() || wc.isDestroyed() || event.sender !== wc ||
        !event.senderFrame || event.senderFrame !== wc.mainFrame ||
        p.suspended || event.senderFrame.url !== p.url) return false;
    if (verb === 'open') {
      if (!p.committed || p.frame || (!p.inPlace && win.isVisible())) return false;
      p.frame = event.senderFrame;
      return model(p);
    }
    if (!live(p) || id !== p.id || revision !== p.revision) return false;
    if (verb === 'ready') {
      if (!p.ready) p.ready = p.release();
      return p.ready;
    }
    if (!p.ready || !win.isVisible() || win.isMinimized() || !win.isEnabled()) return false;
    if (verb === 'close' && win.isClosable()) win.close();
    else if (verb === 'minimize' && win.isMinimizable()) win.minimize();
    else if (verb === 'maximizeRestore' && win.isMaximized()) win.unmaximize();
    else if (verb === 'maximizeRestore' && win.isMaximizable()) win.maximize();
    else return false;
    return true;
  }
  function dispose() {
    if (disposed) return;
    disposed = true;
    endReload();
    win.removeListener('unmaximize', refresh);
    win.removeListener('closed', dispose);
    clearCommit();
    wc.removeListener('did-start-navigation', navigationStarted);
    if (routes.size) wc.removeListener('did-navigate-in-page', routed);
    if (!wc.isDestroyed()) ipc.removeHandler(channel);
    for (const restore of undo.reverse()) restore();
  }
  function wrap(target, name, build) {
    const prior = Object.getOwnPropertyDescriptor(target, name);
    const wrapped = build(target[name]);
    Object.defineProperty(target,name,prior && !prior.configurable ? {value:wrapped} :
      {value:wrapped,writable:true,configurable:true,enumerable:prior?.enumerable ?? false});
    undo.push(() => {
      if (Object.getOwnPropertyDescriptor(target,name)?.value !== wrapped) return;
      if (prior) Object.defineProperty(target,name,prior);
      else delete target[name];
    });
  }
  ipc.handle(channel, handle);
  try {
    prepare(entry);
    if (control.onPresentation) undo.push(control.onPresentation(name => {
      if (name === 'modal') syncEnabled();
      else if (name === 'hide' || name === 'minimize') refresh();
    }));
    if (typeof win.setEnabled === 'function') {
      wrap(win,'setEnabled',method => function(...args) {
        const result = method.apply(win,args);
        syncEnabled();
        return result;
      });
    }
    // Electron's window property setters delegate to these same methods.
    for (const name of ['setZoomFactor','setZoomLevel']) {
      wrap(wc,name,method => function(...args) {
        const result = method.apply(wc,args);
        refresh();
        return result;
      });
    }
    for (const name of ['setClosable','setMinimizable','setMaximizable']) {
      wrap(win,name,method => function(...args) {
        const result = method.apply(win,args);
        refresh();
        return result;
      });
    }
    // BrowserWindow and loadFile delegate to WebContents. Only rearm
    // the exact local entry, including its query string and fragment.
    for (const name of ['reload','reloadIgnoringCache','loadURL']) {
      if (typeof wc[name] !== 'function') continue;
      wrap(wc,name,method => function(...args) {
        if ((name === 'loadURL' && (typeof args[0] !== 'string' ||
              URL.parse(args[0])?.href !== page.url)) ||
            reload || !live(page) || wc.isLoadingMainFrame())
          return method.apply(wc,args);
        armReload(true);
        try { return method.apply(wc,args); }
        catch (error) { cancelled(); throw error; }
      });
    }
    wc.on('did-start-navigation', navigationStarted);
    if (routes.size) wc.on('did-navigate-in-page', routed);
    win.once('closed',dispose);
  } catch (error) { dispose(); throw error; }
  return {prepare, refresh, dispose};
}

// Renderer entry. The host supplies the synchronous title commit instance
// and a locator for a single full-width <header> with a single rail or parallel business groups.
export async function installLocalOverlay(renderer, locate, methods) {
  return localTitle(renderer, locate, methods);
}

// Explicit handoff for a dedicated canvas. The page only identifies the
// surface and its tools. Window capabilities always come from the main frame.
export async function installLocalCanvasOverlay(renderer, locate, {resolve, suspend, methods}) {
  if (typeof resolve !== 'function' || typeof suspend !== 'function')
    throw TypeError('Expected a dedicated canvas resolver and suspension callback');
  return localTitle(renderer, locate, methods, {resolve, suspend});
}

async function localTitle(renderer, locate, methods, canvas) {
  const bridge = window.windowChangerCaption;
  if (window !== window.top || !bridge) throw TypeError('Missing isolated top-frame preload');
  let state, binding, pending, disposed = false;
  const unsubscribe = bridge.watch(next => {
    if (disposed) return;
    if (!state) { pending = next; return; }
    if (state.id !== next.id || state.revision >= next.revision) return;
    state = next;
    binding?.refresh();
  });
  function dispose() {
    if (disposed) return;
    disposed = true;
    unsubscribe();
    binding?.dispose();
  }
  try {
    state = await bridge.open();
    if (!state) throw Error('Local title is not authorized for this document');
    if (pending?.id === state.id && pending.revision > state.revision) state = pending;
    const close = () => bridge.close(state.id,state.revision);
    const minimize = () => bridge.minimize(state.id,state.revision);
    const zoom = () => bridge.maximizeRestore(state.id,state.revision);
    binding = installElectronTitle(renderer, locate, {
      kind:canvas ? 'canvas' : 'header', methods, suspend:canvas?.suspend,
      resolve(node) {
        let surface;
        if (canvas) {
          const data = canvas.resolve(node);
          if (data?.exclusive !== true) return;
          surface = {exclusive:true, tools:data.tools, title:data.title};
        } else {
          const rails = [...node.children].filter(el => el.localName !== 'window-changer-lights');
          surface = rails.length === 1 ? {rail:rails[0], overlayRemoved:true} : {rails, overlayRemoved:true};
        }
        return {...surface, revision:state.revision, zoomFactor:state.zoomFactor,
          close, minimize:state.minimize ? minimize : null, maximizeRestore:state.maximizeRestore ? zoom : null,
          disabled:{close:state.suspended || !state.close, minimize:state.suspended,
            maximizeRestore:state.suspended}};
      }
    });
    async function reveal() {
      if (disposed || !binding.ready()) return false;
      return bridge.ready(state.id,state.revision);
    }
    return {dispose, reveal, ready:binding.ready, refresh:binding.refresh};
  } catch (error) { dispose(); throw error; }
}

// Local native overlay only. Publish the one committed header before paint.
// React itself stays in the host, including when it replays effects.
export async function createReactLocalOverlay(React) {
  const {useRef, useLayoutEffect} = React ?? {};
  if (typeof useRef !== 'function' || typeof useLayoutEffect !== 'function')
    throw TypeError('Expected React layout hooks');
  const mounted = new Set();
  let disposed = false;
  const binding = await installLocalOverlay({render() {}},
    () => mounted.size === 1 ? mounted.values().next().value.current : null, ['render']);
  function useHeader() {
    const ref = useRef(null);
    useLayoutEffect(() => () => {
      if (mounted.delete(ref) && !disposed) binding.refresh();
    }, [ref]);
    useLayoutEffect(() => {
      if (disposed) return;
      mounted.add(ref);
      binding.refresh();
    });
    return ref;
  }
  return {...binding, useHeader, dispose() {
    if (disposed) return;
    disposed = true;
    mounted.clear();
    binding.dispose();
  }};
}
