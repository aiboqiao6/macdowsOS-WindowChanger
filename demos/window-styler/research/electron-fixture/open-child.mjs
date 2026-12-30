import {installElectronTitle} from '../../dom-title-layout.mjs';

function check(value, label) { if (!value) throw Error(label); }
const role = location.search.slice(1);
const header = () => document.querySelector('header');
const keys = () => document.querySelector('window-changer-lights')?.shadowRoot.children;
const children = {main:['dialog','editor'], editor:['tool']};
const counts = {main:3, dialog:1, editor:3, tool:2};
const renderer = {
  applyTheme(dir) { document.documentElement.dir = dir; },
  refresh() {
    const next = header().cloneNode(false);
    next.append(document.querySelector('nav'));
    header().replaceWith(next);
  }
};

try {
  window.MutationObserver = window.ResizeObserver = class {
    constructor() { throw Error('Unexpected title observer'); }
  };
  const actions = {close:() => { ++calls; command = fixture.command('close'); }};
  let command, calls = 0;
  if (role !== 'dialog') actions.minimize = () => { command = fixture.command('minimize'); };
  if (counts[role] === 3) actions.maximizeRestore = () => { command = fixture.command('zoom'); };
  if (role === 'editor') {
    header().style.display = 'grid';
    header().style.gridTemplateColumns = 'auto minmax(0,1fr)';
    document.querySelector('nav').style.gridColumn = '2';
  }
  const binding = installElectronTitle(renderer, header, {
    kind:'header', resolve:() => ({rail:document.querySelector('nav'),overlayRemoved:true,...actions})
  });
  check(!!window.opener === (role !== 'main'), 'opener');
  check(!navigator.windowControlsOverlay?.visible, 'native overlay');
  check(binding.ready() && keys().length === counts[role], 'role count');
  check(!header().hasAttribute('data-tauri-drag-region'),'native CSS header');
  header().style.webkitAppRegion = 'no-drag';
  binding.refresh();
  check(!binding.ready() && !keys(),'withdraw drag');
  header().style.webkitAppRegion = 'drag';
  binding.refresh();
  check(binding.ready() && keys().length === counts[role],'resume drag');
  const business = document.querySelector('nav');
  const old = keys()[0];
  renderer.applyTheme('rtl');
  function verifyMirror() {
    check(binding.ready() && keys()?.length === counts[role], 'RTL lights '+header().computedStyleMap().get('grid-template-columns'));
    if (role === 'editor') check(getComputedStyle(business).gridColumnStart === '1','RTL business rail');
  }
  verifyMirror();
  renderer.refresh();
  verifyMirror();
  renderer.applyTheme('ltr');
  if (role === 'editor') check(getComputedStyle(business).gridColumnStart === '2','restore business rail');
  old.click();
  check(!calls && business === document.querySelector('nav') && binding.ready(), 'rebuild');
  check(keys().length === counts[role] && keys()[0] !== old, 'unique replacement');
  check([...keys()].every(k => getComputedStyle(k).width === '20px' &&
    getComputedStyle(k,'::before').width === '12px'), 'light sizes');
  await fixture.command('ready');
  if (role === 'main') window.open('?blocked', '_blank');
  for (const child of children[role] ?? [])
    check(window.open('?' + child, '_blank', 'width=560,height=350') !== null, 'open '+child);
  if (role === 'editor') {
    business.style.gridColumn = 'auto';
    renderer.applyTheme('rtl');
    verifyMirror();
    check(document.adoptedStyleSheets.length === 1,'one mirror sheet');
    for (const state of ['unmaximize','maximize']) {
      keys()[2].click();
      check(await command === state,'editor '+state);
    }
  }
  if (role === 'tool') {
    keys()[1].click();
    check(await command === 'minimize','tool minimize/restore');
  }
  keys()[0].click();
  check(calls === 1 && await command === role, 'close veto');
  const data = {role, keys:keys().length, layout:getComputedStyle(header()).display,
                dragRestored:true, rtlRebuild:true, done:true};
  binding.dispose();
  check(!keys() && !document.adoptedStyleSheets.length,'release title and sheets');
  if (role === 'editor') check(getComputedStyle(business).gridColumnStart === 'auto','restore auto rail');
  fixture.report(data);
} catch (error) { fixture.report({role, error:error.stack}); }
