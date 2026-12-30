import {installTitleLayout} from '../../dom-title-layout.mjs';
const slot = document.querySelector('#slot');
const query = new URLSearchParams(location.search);
const role = query.get('role');
const report = {checks:[]};
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const select = selector => slot.querySelector(selector);
const host = () => select('window-changer-lights');
const buttons = () => host().shadowRoot.querySelectorAll('button');
const original = () => select('.window-controls-container');
const row = () => select('.titlebar-container');
let pending, menus = 0, settings = 0;

function assert(ok, message) {
  if (!ok) throw Error(message);
}
function rebuild() {
  slot.replaceChildren(document.querySelector('#title').content.cloneNode(true));
  select('.titlebar-left button').onclick = () => ++menus;
  select('.titlebar-right button').onclick = () => ++settings;
  for (const [index, name] of ['minimize','toggle','close'].entries()) {
    original().children[index].onclick = () => { pending = window.fixture.command(name); };
  }
}
function verify(name) {
  const group = original();
  assert(slot.querySelectorAll('window-changer-lights').length === 1 &&
    host().parentElement === row() && group.inert && getComputedStyle(group).display === 'none',
    name + ': missing layout ' + [slot.clientWidth, row().clientWidth, document.documentElement.clientWidth,
      getComputedStyle(row()).justifyContent, getComputedStyle(slot.firstElementChild).position]);
  // Measurements are test assertions only. The adapter does not read positions.
  const rect = host().getBoundingClientRect();
  if (rect.left || rect.top) (report.edgeOffsets ??= []).push({name, left:rect.left, top:rect.top, scale:devicePixelRatio});
  assert(Math.abs(rect.left) * devicePixelRatio < 1 && Math.abs(rect.top) * devicePixelRatio < 1 &&
    rect.width > 0, name + ': ' + JSON.stringify(rect));
  for (const button of buttons()) {
    const r = button.getBoundingClientRect();
    assert(document.elementFromPoint(r.left + r.width/2, r.top + r.height/2) === host(),
      name + ': hit testing');
  }
  assert(getComputedStyle(select('.titlebar-drag-region')).webkitAppRegion === 'drag', 'drag');
  report.checks.push(name);
}
function untouched(name) {
  assert(!host() && !original().inert && getComputedStyle(original()).display === 'flex', name);
  report.checks.push(name);
}
async function command(index, expected) {
  pending = null;
  buttons()[index].click();
  assert(await pending === expected, expected);
}

async function run() {
  const stylesheet = document.querySelector('#framework');
  await new Promise((resolve, reject) => {
    stylesheet.onload = resolve;
    stylesheet.onerror = () => reject(Error('framework stylesheet'));
    stylesheet.href = query.get('css');
  });
  rebuild();
  const layout = installTitleLayout(slot);
  await frame();
  verify('first-title-frame');
  if (role === 'main') {
    if (document.hidden) await new Promise(resolve =>
      document.addEventListener('visibilitychange', resolve, {once:true}));
    const input = select('input');
    input.focus();
    input.value = 'keep selection';
    input.setSelectionRange(2, 7);
    document.body.dir = 'rtl';
    document.body.classList.add('vs-dark');
    await frame();
    verify('rtl-dark');
    assert(document.activeElement === input && input.selectionStart === 2 && input.selectionEnd === 7, 'focus');
    select('.titlebar-left button').click();
    select('.titlebar-right button').click();
    assert(menus === 1 && settings === 1, 'secondary commands');
    original().children[1].setAttribute('aria-disabled', 'true');
    await frame();
    assert(buttons()[2].disabled, 'disabled capability');
    buttons()[2].click();
    assert(!pending, 'disabled invoked');
    original().children[1].removeAttribute('aria-disabled');
    row().style.flexDirection = 'row-reverse';
    await frame();
    verify('reverse');
    await command(2, 'maximize');
    await command(2, 'unmaximize');
    await command(1, 'minimize');
    await command(0, 'close');
    slot.style.position = 'relative';
    slot.style.left = '10%';
    await frame();
    untouched('shifted-title-slot');
    slot.style.left = '';
    slot.style.position = '';
    row().style.justifyContent = 'center';
    await frame();
    verify('center');
    const strip = host();
    for (const child of row().querySelectorAll('.titlebar-left,.titlebar-center,.titlebar-right'))
      child.style.flex = 'none';
    row().style.flexDirection = 'row';
    input.focus();
    input.setSelectionRange(2, 7);
    await frame();
    verify('compact-rtl');
    assert(host() === strip && document.activeElement === input && input.selectionEnd === 7, 'compact focus');
    select('.titlebar-left button').click();
    select('.titlebar-right button').click();
    assert(menus === 2 && settings === 2, 'compact tools');
    row().style.justifyContent = 'space-evenly';
    document.body.dir = 'ltr';
    await frame();
    verify('compact-spaced');
    for (const [dir, flow, align] of [
      ['ltr','row','flex-end'], ['rtl','row','normal'],
      ['ltr','row-reverse','flex-start'], ['rtl','row-reverse','safe right'],
      ['ltr','row','end'], ['rtl','row','start'],
    ]) {
      document.body.dir = dir;
      row().style.flexDirection = flow;
      row().style.justifyContent = align;
      await frame();
      verify([dir,flow,align].join('-'));
      assert(host() === strip && document.activeElement === input && input.selectionEnd === 7, 'end focus');
    }
    document.body.dir = 'ltr';
    row().style.flexDirection = 'row';
    for (const child of row().querySelectorAll('.titlebar-left,.titlebar-center,.titlebar-right'))
      child.style.flex = '';
    row().style.justifyContent = '';
    await frame();
    assert(host() === strip && !host().style.marginRight, 'normal spacing restored');
    verify('compact-return');
    row().style.justifyContent = '';
    slot.style.width = '50%';
    await frame();
    untouched('half');
    slot.style.width = '';
    original().append(document.createElement('button'));
    await frame();
    untouched('extra-control');
    original().lastElementChild.remove();
    original().classList.add('wco-enabled');
    await frame();
    untouched('system-overlay');
    original().classList.remove('wco-enabled');
    await frame();
    verify('recovered');
    select('.titlebar-left').style.order = '15';
    select('.titlebar-right').style.order = '-8';
    await frame();
    verify('custom-order');
    const conflict = new CSSStyleSheet();
    conflict.replaceSync('window-changer-lights {visibility:hidden}');
    document.adoptedStyleSheets.push(conflict);
    layout.refresh();
    untouched('invisible-replacement');
    document.adoptedStyleSheets = document.adoptedStyleSheets.filter(s => s !== conflict);
    layout.refresh();
    const old = original();
    rebuild();
    await frame();
    assert(!old.inert, 'detached controls');
    verify('new-title');
    original().inert = false;
    original().removeAttribute('data-window-changer-original');
    await frame();
    verify('reassert');
    slot.replaceChildren(slot.firstElementChild.cloneNode(true));
    await frame();
    verify('clone');
    original().hidden = true;
    await frame();
    assert(!host() && !original().inert, 'hidden group');
    original().hidden = false;
    await frame();
    verify('show');
    rebuild();
    await frame();
    let writes = 0;
    const idle = new MutationObserver(list => { writes += list.length; });
    idle.observe(slot, {attributes:true, childList:true, subtree:true});
    await new Promise(resolve => setTimeout(resolve, 500));
    idle.disconnect();
    report.idleWrites = writes;
    assert(!writes, 'idle mutations');
  } else if (role === 'owned') {
    row().style.justifyContent = 'center';
    await frame();
    verify('owned-center');
    await command(0, 'close');
  }
  layout.dispose();
  await frame();
  untouched('dispose');
}
run().then(() => window.fixture.report(report), e => window.fixture.report({...report, error:e.stack}));
