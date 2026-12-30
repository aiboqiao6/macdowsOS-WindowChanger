// Local Electron split-pane template. Read only the package directory,
// page script references and literal image-role declarations, never run
// the installed application's JavaScript in this process.
import {openSync, readSync, closeSync, fstatSync} from 'node:fs';
import {createHash} from 'node:crypto';

function readRenderer(archive, inspect) {
  const fd = openSync(archive, 'r');
  try {
    const size = fstatSync(fd).size;
    function bytes(start, length) {
      if (!Number.isSafeInteger(start) || start < 0 || !Number.isSafeInteger(length) ||
          length < 1 || length > 16 * 1024 * 1024 || start + length > size)
        throw Error('Invalid ASAR entry');
      const buffer = Buffer.alloc(length);
      if (readSync(fd, buffer, 0, length, start) !== length) throw Error('Short ASAR read');
      return buffer;
    }
    const prefix = bytes(0, 16), base = prefix.readUInt32LE(4) + 8;
    const length = prefix.readUInt32LE(12);
    if (prefix.readUInt32LE(0) !== 4 || base < 16 + length || base > 19 + length)
      throw Error('Invalid ASAR header');
    const pages = JSON.parse(bytes(16, length)).files?.dist?.files;
    function read(item) {
      if (item?.unpacked || item?.link || !/^\d+$/.test(item?.offset)) throw Error('Expected packed renderer');
      const data = bytes(base + Number(item.offset), item.size);
      if (item.integrity && (item.integrity.algorithm !== 'SHA256' ||
          createHash('sha256').update(data).digest('hex') !== item.integrity.hash))
        throw Error('Renderer entry changed');
      return data.toString('utf8');
    }
    return inspect(pages, read);
  } finally { closeSync(fd); }
}

export function splitTemplate(archive) {
  return readRenderer(archive, (pages, read) => {
    const matches = [];
    for (const [page, file] of Object.entries(pages ?? {})) {
      if (!/^[\w-]+\.html$/.test(page) || file.size > 512 * 1024) continue;
      const html = read(file);
      for (const [, script] of html.matchAll(/<script\s+src=["']?\/dist\/([\w-]+\.[\da-f]{8,64}\.js)["']?>/gi)) {
        if (!script.startsWith(page.slice(0,-5) + '.')) continue;
        const bundle = read(pages.dist?.files?.[script]);
        // Require explicit component types with commands AND the same
        // module's two-entry role table. A filename alone has no authority.
        if (!['close','minimize'].every(name => bundle.includes('type:"'+name+'",onClick:'))) continue;
        const tables = [...bundle.matchAll(/\{minimize:[\w$.]+\.createElement\("img",\{[^{}]{0,100}src:\w+\("(\w+)"\),alt:""\}\),close:[\w$.]+\.createElement\("img",\{[^{}]{0,100}src:\w+\("(\w+)"\),alt:""\}\)\}/g)];
        if (tables.length !== 1) continue;
        const images = new Map();
        for (const [,id,name] of bundle.matchAll(/(?:[,{])(\w+):function\(\w+,\w+\)\{\w+\.exports="\.\.\/dist\/([\w-]+\.[\da-f]+\.svg)"\}/g))
          images.set(id,name);
        const [,min,red] = tables[0], close = images.get(red), minimize = images.get(min);
        if (!close || !minimize || close === minimize || !pages.dist.files[close] || !pages.dist.files[minimize]) continue;
        matches.push({page:'/'+page, script:'/dist/'+script, close:'/dist/'+close, minimize:'/dist/'+minimize});
      }
    }
    if (matches.length !== 1) throw Error('Expected one packaged split-title component');
    return matches[0];
  });
}

// Serialized into the local renderer. Only the original two title commands
// are delegated. Do not inspect form controls or page text.
export function mountSplit(template, moduleFactory) {
  if (window !== top || location.protocol !== 'http:' || location.hostname !== '127.0.0.1' ||
      !location.port || location.pathname !== template.page) return;
  const key = Symbol.for('WindowChanger.Workbench.v1');
  if (window[key]) return;
  const same = (url, path) => url === location.origin + path;
  const observer = new MutationObserver(connect);
  let slot, binding, install;
  function resolveSplitTitle(title) {
    if (title.childElementCount !== 2 || title.parentNode !== slot) return;
    const [brand,tools] = title.children;
    const heading = brand.firstElementChild?.firstElementChild;
    const strip = tools.firstElementChild;
    const group = strip && [...strip.children].find(n => n.localName !== 'window-changer-lights');
    if (!heading || !group) return;
    const pending = {heading, strip, pendingGroup:group};
    if (group.children.length !== 2) return pending;
    const refs = {heading,strip};
    for (const button of group.children) {
      const img = button.firstElementChild;
      if (button.children.length !== 1 || !(img instanceof HTMLImageElement) || img.srcset ||
          !button.matches('div,span') || button.hasAttribute('tabindex')) return pending;
      if (same(img.src, template.close)) refs.close = button;
      else if (same(img.src, template.minimize)) refs.minimize = button;
      else return pending;
    }
    if (!refs.close || !refs.minimize) return pending;
    const covers = [...slot.children].filter(n => n !== title &&
      ['fixed','absolute'].includes(getComputedStyle(n).position));
    if (covers.length > 1) return;
    return {...refs, mask:covers[0]};
  }
  function connect() {
    const root = document.body?.firstElementChild;
    if (!root || ![...document.scripts].some(s => same(s.src, template.script))) {
      if (slot) { binding?.dispose(); binding = slot = undefined; }
      if (document.readyState !== 'loading' && !install) dispose();
      return;
    }
    if (root === slot) return;
    binding?.dispose();
    slot = root;
    observer.disconnect();
    observer.observe(document.body, {childList:true});
    install ??= moduleFactory();
    binding = install(slot, {resolveSplitTitle, splitFamily:observer});
  }
  function dispose() {
    observer.disconnect();
    document.removeEventListener('DOMContentLoaded', connect);
    binding?.dispose();
    window.removeEventListener('pagehide', dispose);
    delete window[key];
  }
  Object.defineProperty(window,key,{configurable:true,value:{dispose}});
  window.addEventListener('pagehide',dispose,{once:true});
  document.addEventListener('DOMContentLoaded',connect,{once:true});
  observer.observe(document,{childList:true,subtree:true});
  connect();
}

// Resolve a webpack dialog header using the command keys and SVG symbol
// references declared together in one chunk. Never run vendor scripts here.
export function slidingTemplate(archive) {
  return readRenderer(archive, (pages, read) => {
    const files = pages?.dist?.files;
    if (!pages?.['index.html'] || !files) throw Error('No packaged renderer');
    const matches = [];
    const html = read(pages['index.html']);
    for (const [,file] of html.matchAll(/<script\s+src=["']?\/dist\/([\w-]+\.[\da-f]{8,64}\.js)["']?>/gi)) {
      const entry = read(files[file]);
      const tabRows = [];
      const named = new Map();
      for (const [,map] of entry.matchAll(/\(\{((?:\d+:"[\w-]+",?)+)\}\[\w+=\w+\]\|\|\w+\)\+"\."\+\{/g))
        for (const [,id,name] of map.matchAll(/(\d+):"([\w-]+)"/g)) named.set(id,name);
      for (const [,key,hash] of entry.matchAll(/(?:\{|,)(\d{1,6}):"([a-f0-9]{8,64})"(?=[,}])/g)) {
        const name = named.get(key)+'.'+hash+'.js';
        if (!named.has(key) || !files[name]) continue;
        const source = read(files[name]);
        if (!source.includes('closeOtherTabs:') || !source.includes('switchTab:')) continue;
        const bars = [...source.matchAll(/className:"([\w-]+)",style:[^;]{1,290}closeOtherTabs:[\w$]+,closeTab:[\w$]+,tabs:[\w$]+,switchTab:[\w$]+[^;]{0,130}createElement\("div",\{className:"([\w-]+)",ref:\w+\}/g)];
        if (bars.length !== 1) continue;
        const group = [...source.matchAll(/className:"([\w-]+)"\},[\w$.]+\.createElement\("div",\{className:"([\w-]+)",onClick:\(\)=>\{window\.[\w$.]+\.getFocusedWindow\(\)/g)];
        if (group.length !== 1 || group[0].index < bars[0].index) continue;
        const block = source.slice(group[0].index, group[0].index + 1500);
        const roles = [...block.matchAll(/className:"([\w -]+)",onClick:\(\)=>\{window\.[\w$.]+\.getFocusedWindow\(\)[^;]{0,260}?existingWindowId:[^;]{1,150}?createElement\([\w$.]+,\{href:(?:\w+\?)?"([\w-]+)"(?::"([\w-]+)")?\}/g)];
        if (roles.length !== 3 || !roles.every(m=>m[1].split(' ')[0]===group[0][2])) continue;
        tabRows.push({chunk:'/dist/'+name, header:bars[0][1], strip:bars[0][2], group:group[0][1],
          command:group[0][2], icons:roles.flatMap(m=>m.slice(2).filter(Boolean))});
      }
      const chunks = new Set();
      for (const [,key,hash] of entry.matchAll(/(?:\{|,)(\d{1,6}):"([a-f0-9]{8,64})"(?=[,}])/g)) {
        const name = key+'.'+hash+'.js';
        if (files[name]) chunks.add(name);
      }
      for (const name of chunks) {
        const js = read(files[name]);
        if (!js.includes('role:"dialog"') || !js.includes('handleMinimize:') ||
            !js.includes('handleMaximize:') || !js.includes('isWinMax:')) continue;
        const commands = [...js.matchAll(/key:"(min|max|close)"[^{}]{0,240}\},[\w$.]+\.createElement\("div",\{className:"([\w -]+)",onClick:\w+\},[\w$.]+\.createElement\([\w$.]+,\{href:(?:\w+\?)?"([\w-]+)"(?::"([\w-]+)")?\}/g)];
        if (commands.length !== 3 || commands.map(x=>x[1]).join() !== 'min,max,close' ||
            !commands.every(x=>x[2] === commands[0][2]) || commands[2].index - commands[0].index > 1600) continue;
        const [min,max,red] = commands;
        const icons = [min[3],max[3],max[4],red[3]];
        if (min[4] || red[4] || new Set(icons).size !== 4 ||
            !icons.every(id=>id && entry.includes('<symbol id="'+id+'"'))) continue;
        const root = /className:"([\w -]+)",ref:\w+\},[\w$.]+\.createElement\("div",\{className:"([\w -]+)",role:"dialog"\}/g;
        const pairs = [...js.matchAll(root)].filter(pair =>
          pair[1].split(' ').some(token=>js.includes('.classList.add("'+token+'-hide")')));
        if (pairs.length !== 1) continue;
        const [,parent,slot] = pairs[0];
        const hide = parent.split(' ').find(token=>js.includes('.classList.add("'+token+'-hide")'))+'-hide';
        const linked = tabRows.filter(tab=>tab.icons.length===4 && icons.every(id=>tab.icons.includes(id)));
        const tabs = linked.length===1 ? linked[0] : undefined;
        matches.push({script:'/dist/'+file, tabs, chunk:'/dist/'+name, parent, slot, hide, command:min[2], icons});
      }
    }
    if (matches.length !== 1) throw Error('Expected one packaged sliding window header');
    return matches[0];
  });
}

export function mountSliding(template, moduleFactory) {
  if (!template || window !== top || location.protocol !== 'http:' || location.hostname !== '127.0.0.1' ||
      !location.port || !['/', '/index.html'].includes(location.pathname)) return;
  const key = Symbol.for('WindowChanger.Workbench.v1');
  if (window[key]) return;
  const has = (node, classes) => !!node && classes.split(' ').every(name=>node.classList.contains(name));
  const same = (script,path) => script instanceof HTMLScriptElement && script.src === location.origin+path;
  const selector = '[role=dialog].'+template.slot.split(' ').map(CSS.escape).join('.');
  const header = template.tabs && '.'+CSS.escape(template.tabs.header);
  let slot, binding, install, mode;
  const loaded = new Set();
  const events = new AbortController();
  function iconRole(button) {
    const uses = button.querySelectorAll('svg > use');
    if (uses.length !== 1) return;
    const link = uses[0].getAttribute('href') ?? uses[0].getAttributeNS('http://www.w3.org/1999/xlink','href');
    const index = template.icons.findIndex(icon=>link==='#'+icon);
    return ['minimize','maximizeRestore','maximizeRestore','close'][index];
  }
  function resolveTabTitle(row) {
    if (!row.matches(header) || navigator.windowControlsOverlay?.visible) return;
    const parts = template.tabs;
    const children = [...row.children].filter(n=>n.localName !== 'window-changer-lights');
    const group = children.at(-1);
    if (!has(group,parts.group)) return;
    const tabs = children.at(-2);
    if (!has(tabs,parts.strip)) return;
    const refs = {tabs};
    for (const button of group.children) {
      if (!has(button,parts.command)) return;
      const role = iconRole(button);
      if (!role || refs[role]) return;
      refs[role] = button;
    }
    return refs;
  }
  function resolveSlidingTitle(row) {
    if (!has(slot,template.slot) || !has(slot.parentElement,template.parent) ||
        slot.getAttribute('role') !== 'dialog' || navigator.windowControlsOverlay?.visible) return;
    const [heading,group] = [...row.children].filter(n=>n.localName !== 'window-changer-lights');
    if (!heading || !group) return;
    const refs = {heading, group, retracted:slot.parentElement.classList.contains(template.hide)};
    let commands = false;
    for (const item of group.children) {
      const button = has(item,template.command) ? item : item.childElementCount === 1 ? item.firstElementChild : null;
      if (!has(button,template.command)) {
        if (commands) return;
        if (item.matches('div:empty,span:empty') && item.classList.contains(template.command.split(' ')[0]))
          refs.separator = item;
        continue;
      }
      commands = true;
      const role = iconRole(button);
      if (!role || refs[role]) return;
      refs[role] = button;
    }
    if (refs.separator && refs.close && refs.minimize) return refs;
  }
  function connect() {
    const dialogs = loaded.has(template.chunk) ?
      [...document.querySelectorAll(selector)].filter(n=>has(n.parentElement,template.parent)) : [];
    const rows = !dialogs.length && header && loaded.has(template.tabs.chunk) ?
      [...document.querySelectorAll(header)].filter(row=>row === row.parentElement.firstElementChild) : [];
    const next = dialogs.length === 1 ? dialogs[0] : rows.length === 1 ? rows[0].parentElement : null;
    const kind = dialogs.length ? 'dialog' : 'tabs';
    if (slot === next && kind === mode) return;
    binding?.dispose();
    binding = undefined;
    slot = next;
    mode = kind;
    if (slot) {
      install ??= moduleFactory();
      const resolve = kind === 'tabs' ? {resolveTabTitle} : {resolveSlidingTitle};
      binding = install(slot, {...resolve,splitFamily:observer});
    }
  }
  const watched = header ? selector+','+header : selector;
  const observer = new MutationObserver(records=>{
    if (slot && !slot.isConnected) return connect();
    for (const record of records) {
      for (const list of [record.addedNodes,record.removedNodes])
        for (const node of list)
          if (node.nodeType === 1 && (node.matches(watched) || node.querySelector(watched))) return connect();
    }
  });
  const chunks = [template.chunk,template.tabs?.chunk].filter(Boolean);
  function start(event) {
    if (!document.body || (event?.type === 'load' && !chunks.some(path=>same(event.target,path)))) return;
    const scripts = [...document.scripts];
    if (!scripts.some(s=>same(s,template.script))) return;
    const count = loaded.size;
    for (const path of chunks)
      if (same(event?.target,path) || scripts.some(s=>same(s,path))) loaded.add(path);
    if (count === loaded.size) return;
    if (loaded.size === chunks.length) document.removeEventListener('load', start, true);
    if (!count) observer.observe(document.body,{childList:true,subtree:true});
    connect();
  }
  function dispose() {
    events.abort();
    observer.disconnect();
    binding?.dispose();
    delete window[key];
  }
  Object.defineProperty(window,key,{configurable:true,value:{dispose}});
  window.addEventListener('pagehide',dispose,{once:true,signal:events.signal});
  document.addEventListener('load',start,{capture:true,signal:events.signal});
  document.addEventListener('DOMContentLoaded',start,{once:true,signal:events.signal});
  start();
}
