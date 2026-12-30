import {installWorkbenchTitleLayout} from './dom-title-layout.js';

// The workbench creates its own window, title, toolbar and handlers. This
// observer supplies no command implementation or fake application state.
const log = data => console.log('TitleCheck '+JSON.stringify(data));
const require = (condition, phase) => { if (!condition) throw Error(phase); };
const frame = () => new Promise(done => requestAnimationFrame(done));
const delay = ms => new Promise(done => setTimeout(done, ms));
const query = name => document.querySelector(name);
const buttons = row => row.querySelector('window-changer-lights')?.shadowRoot.querySelectorAll('button');

function until(name, root, predicate, timeout = 6000) {
  if (predicate()) return Promise.resolve();
  return new Promise((done, fail) => {
    const timer = setTimeout(() => { observer.disconnect(); fail(Error('missing '+name)); }, timeout);
    const observer = new MutationObserver(() => {
      if (!predicate()) return;
      clearTimeout(timer);
      observer.disconnect();
      done();
    });
    observer.observe(root, {childList:true,attributes:true,subtree:true});
  });
}

async function test() {
  const binding = installWorkbenchTitleLayout();
  await until('original commands',document.body,
    () => query('.part.titlebar .window-controls-container .window-max-restore'),14000);
  const group = query('.part.titlebar .window-controls-container');
  const row = group.closest('.titlebar-container'), slot = row.closest('.split-view-view');
  const drag = row.querySelector('.titlebar-drag-region');
  const max = group.querySelector('.window-max-restore');
  const hits = [];
  group.addEventListener('click',e => hits.push(e.target.classList.contains('window-minimize') ? 'minimize' :
    e.target === max ? 'toggle' : e.target.classList.contains('window-close') ? 'close' : 'unknown'),true);
  const ready = phase => {
    const host = row.querySelector('window-changer-lights');
    const rect = host?.getBoundingClientRect();
    const keys = buttons(row);
    log({phase,left:rect?.left,top:rect?.top,width:rect?.width,client:row.clientWidth,scale:devicePixelRatio,
      originalWidth:group.offsetWidth,inert:group.inert,controls:keys?.length,overlay:!!navigator.windowControlsOverlay?.visible});
    require(host && host.parentElement === row && keys?.length === 3 && group.inert &&
      getComputedStyle(group).display === 'none' && !group.offsetWidth && !group.offsetHeight, phase+' layout');
    require(Math.abs(rect.left)*devicePixelRatio < 1 && Math.abs(rect.top)*devicePixelRatio < 1 &&
      rect.width>0 && getComputedStyle(drag).webkitAppRegion === 'drag', phase+' edge');
    for (const key of keys) {
      const r = key.getBoundingClientRect();
      require(document.elementFromPoint(r.left+r.width/2,r.top+r.height/2) === host, phase+' hit');
    }
    return host;
  };
  await frame();
  const lights = ready('first-title-frame');
  await until('command center',row,() => row.querySelector('.command-center-center'));
  await document.fonts.ready;
  await delay(450);
  ready('settled');
  log({shot:'mounted',height:row.clientHeight});
  await delay(180);
  const menu = row.querySelector('.menubar-menu-button');
  const center = row.querySelector('.command-center-center');
  require(menu && menu.checkVisibility() && center.checkVisibility(), 'menu and command center');
  const search = center.querySelector('.action-label') || center;
  search.click();
  const input = () => query('.quick-input-widget input');
  await until('original search input',document.body,() => input()?.checkVisibility());
  // Let the quick picker finish initializing its query before editing.
  await frame();
  const editor = input();
  editor.value = 'Title selection';
  editor.dispatchEvent(new InputEvent('input',{bubbles:true,inputType:'insertText',data:editor.value}));
  await frame();
  editor.setSelectionRange(2,7);
  const recordInput = phase => log({phase,editor:editor === input(),selection:[editor.selectionStart, editor.selectionEnd],
    preserved:editor.value === 'Title selection',menu:menu.isConnected,focus:document.activeElement === editor});
  recordInput('before change');
  require(!hits.length,'search isolation');
  slot.style.top = '5px';
  await frame();
  require(!buttons(row) && !group.inert && group.checkVisibility(),'withdraw on displaced pane');
  slot.style.top = '0px';
  await frame();
  ready('recovered');
  recordInput('after change');
  require(editor === input() && editor.value === 'Title selection', 'search value');
  require(editor.selectionStart === 2 && editor.selectionEnd === 7, 'selection');
  require(row.querySelector('.menubar-menu-button')?.checkVisibility(), 'menu still available');
  editor.blur();
  await frame();
  const fileMenu = row.querySelector('.menubar-menu-button');
  for (const type of ['mousedown','mouseup'])
    fileMenu.dispatchEvent(new MouseEvent(type,{bubbles:true,cancelable:true,view:window,button:0}));
  await until('original menu',document.body,() => query('.menubar-menu-items-holder [role=menuitem]')?.checkVisibility());
  require(hits.length === 0, 'menu isolation');
  document.body.dispatchEvent(new MouseEvent('mousedown',{bubbles:true,view:window,button:0}));
  log({phase:'search and menu',hits,retired:!lights.isConnected});
  const toggled = state => max.classList.contains('codicon-chrome-'+state);
  buttons(row)[2].click();
  await until('maximize',max,() => toggled('restore'));
  await frame();
  ready('maximized');
  buttons(row)[2].click();
  await until('restore',max,() => toggled('maximize'));
  await frame();
  ready('unmaximized');
  buttons(row)[1].click();
  await delay(650);
  await frame();
  ready('after-minimize');
  require(hits.join(',') === 'toggle,toggle,minimize','one click per command');
  const host = row.querySelector('window-changer-lights');
  const retired = buttons(row)[0];
  let writes=0;
  const observer = new MutationObserver(records => { writes+=records.length; });
  observer.observe(host,{attributes:true,childList:true});
  observer.observe(host.shadowRoot,{attributes:true,childList:true,subtree:true});
  observer.observe(group,{attributes:true,attributeFilter:['inert','data-window-changer-original']});
  await delay(550);
  observer.disconnect();
  log({phase:'idle',writes});
  require(writes===0,'idle title mutations');
  binding.dispose();
  await frame();
  require(!buttons(row) && !group.inert && group.checkVisibility() && group.offsetWidth &&
    max.parentElement === group && drag.parentElement === row && row.querySelector('.menubar-menu-button')?.checkVisibility(),'restored title');
  retired.click();
  require(hits.length === 3,'retired command');
  await frame();
  await delay(180);
  log({shot:'restored',height:row.clientHeight,originalWidth:group.offsetWidth});
  await delay(220);
  installWorkbenchTitleLayout();
  ready('before-close');
  buttons(row)[0].click();
  require(hits.join(',')==='toggle,toggle,minimize,close','close');
  log({pass:true,hits});
}
test().catch(error => log({pass:false,failure:String(error),trace:error.stack?.split('\n').slice(0,3)}));
