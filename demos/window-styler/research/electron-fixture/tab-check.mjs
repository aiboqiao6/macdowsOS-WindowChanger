import {installTitleLayout} from '../../dom-title-layout.mjs';

const query = new URLSearchParams(location.search);
const role = query.get('role');
const checks = [];
const press = {};
const slot = document.querySelector('#slot');
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const host = () => slot.querySelector('window-changer-lights');
const buttons = () => host().shadowRoot.querySelectorAll('button');
let row, group, refs, menuButton, pending, menu = 0, tabsClosed = 0, resolutions = 0;
function check(value, name) {
  if (!value) throw Error(name);
  checks.push(name);
}
function icon(action) {
  const el = document.createElement('div');
  el.className = 'win-icon-box';
  el.title = action;
  el.append(document.createElement('span'));
  el.onclick = () => { pending = window.fixture.command(action); };
  return el;
}
function rebuild() {
  slot.replaceChildren(document.querySelector('#title').content.cloneNode(true));
  row = slot.firstElementChild;
  group = row.lastElementChild;
  refs = {tabs:row.querySelector('.tab-bar'), close:icon('close')};
  menuButton = row.querySelector('.tab-page-left-icon');
  menuButton.onclick = () => ++menu;
  refs.tabs.querySelector('button').onclick = () => ++tabsClosed;
  if (role !== 'owned') {
    refs.maximizeRestore = icon('toggle');
    refs.minimize = icon('minimize');
    group.append(refs.maximizeRestore, refs.minimize);
  }
  group.append(refs.close);
}
function verify(name) {
  const strip = host();
  check(strip && strip.parentElement === row && strip.getBoundingClientRect().left === 0 &&
    strip.clientWidth && buttons().length === (role === 'owned' ? 1 : 3) && group.inert &&
    getComputedStyle(group).display === 'none' && getComputedStyle(row).webkitAppRegion === 'drag' &&
    getComputedStyle(strip).webkitAppRegion === 'no-drag' && refs.tabs.clientWidth > 0, name);
  for (const key of buttons()) {
    const rect = key.getBoundingClientRect();
    if (document.elementFromPoint(rect.left + rect.width/2, rect.top + rect.height/2) !== strip)
      throw Error('light hit');
  }
}
async function fire(index, event) {
  pending = null;
  buttons()[index].click();
  check(await pending === event, event);
}
async function verifySkinOrder() {
  const strip = host(), red = buttons()[0], edge = press.edge = {};
  const record = async label => {
    await frame();
    const rect = strip.getBoundingClientRect();
    edge[label] = {left:rect.left, order:getComputedStyle(strip).order,
      menuOrder:getComputedStyle(menuButton).order, menuLeft:menuButton.getBoundingClientRect().left};
    check(strip === host() && buttons()[0] === red && group.inert && !group.offsetWidth,
      label + ' keeps commands and original suppression');
  };
  // Finish initial ResizeObserver delivery before a size-neutral change.
  await frame();
  menuButton.dataset.pin = '';
  await record('pinned');
  row.dataset.decoration = '';
  await record('leading');
  row.dir = 'rtl';
  await record('mirrored');
  row.removeAttribute('dir');
  delete row.dataset.decoration;
  delete menuButton.dataset.pin;
  await record('ordinary');
  check(Object.values(edge).every(e => e.left === 0 && e.menuLeft >= strip.offsetWidth),
    'skin items never precede lights');
}
async function exercisePress(binding) {
  const red = buttons()[0], source = refs.close;
  let calls = 0, clicks = 0;
  // Capture the forwarded action without requesting a real close.
  const count = e => { ++calls; e.stopImmediatePropagation(); };
  const clicked = e => { if (e.isTrusted) ++clicks; };
  source.addEventListener('click', count, true);
  red.addEventListener('click', clicked);
  async function attempt(name, mutate, keyboard = false) {
    const before = calls, seen = clicks;
    const box = red.getBoundingClientRect();
    const x = Math.floor(box.left + box.width / 2), y = Math.floor(box.top + box.height / 2);
    if (keyboard) red.focus();
    let down = false;
    red.addEventListener(keyboard ? 'keydown' : 'pointerdown', e => { down = e.isTrusted; }, {once:true});
    await window.fixture.input(keyboard ? 'keyDown' : 'mouseDown', x, y);
    await frame();
    check(down, name + ' delivered to original red key');
    await mutate();
    await frame();
    await window.fixture.input(keyboard ? 'keyUp' : 'mouseUp', x, y);
    await frame();
    press[name] = {clicks:clicks - seen, forwarded:calls - before};
    check(red === buttons()[0] && source === refs.close && group.inert, name + ' kept same command');
  }
  const capability = () => {
    source.setAttribute('aria-disabled', 'true');
    source.removeAttribute('aria-disabled');
  };
  let left, blocked;
  await attempt('priority', async () => {
    menuButton.dataset.pin = '';
    await frame();
    verify('priority menu during press');
    delete menuButton.dataset.pin;
  });
  check(press.priority.clicks === 1 && !press.priority.forwarded, 'old press cancelled after menu priority change');
  await attempt('theme', async () => {
    // Attribute selectors need not change the size or the class of any box.
    document.documentElement.dataset.theme = 'mirrored';
    await frame();
    left = host().getBoundingClientRect().left;
    delete document.documentElement.dataset.theme;
    await frame();
    source.dataset.commandState = 'blocked';
    await frame();
    blocked = red.disabled;
    delete source.dataset.commandState;
  });
  Object.assign(press.theme, {left, blocked});
  check(!left && blocked && !red.disabled && !press.theme.forwarded,
    'attribute skin kept physical left and cancelled stale press');
  await attempt('transientState', () => {
    source.dataset.commandState = 'blocked';
    delete source.dataset.commandState;
  }, true);
  check(press.transientState.clicks === 1 && !press.transientState.forwarded,
    'same-task command state round trip cancelled space');
  await attempt('titleDisabled', () => { slot.inert = true; slot.inert = false; });
  await attempt('titleAria', () => {
    row.setAttribute('aria-disabled','true');
    row.removeAttribute('aria-disabled');
    binding.refresh();
  }, true);
  await attempt('escape', () => window.fixture.input('escape'));
  await attempt('sibling', () => { menuButton.inert = true; menuButton.inert = false; });
  check(press.sibling.forwarded === 1, 'sibling did not cancel window action');
  await attempt('capability', capability);
  await attempt('keyboard', capability, true);
  await attempt('refresh', () => { capability(); binding.refresh(); });
  await attempt('mirror', () => { row.dir = 'rtl'; });
  row.removeAttribute('dir');
  await frame();
  await attempt('modal', () => {
    const prompt = document.createElement('dialog');
    document.body.append(prompt);
    prompt.showModal();
    prompt.close();
    prompt.remove();
  });
  for (const state of ['maximize', 'unmaximize']) {
    await attempt(state, async () => {
      const resized = new Promise(resolve => window.addEventListener('resize', resolve, {once:true}));
      check(await window.fixture.command('toggle') === state, 'native ' + state);
      await resized;
    });
  }
  await attempt('fresh', () => { refs.tabs.querySelector('button').textContent = 'Other document'; });
  await attempt('space', () => {}, true);
  source.removeEventListener('click', count, true);
  red.removeEventListener('click', clicked);
  check(['titleDisabled', 'titleAria', 'capability', 'keyboard', 'refresh', 'mirror', 'modal'].every(name =>
    press[name].clicks === 1 && !press[name].forwarded) &&
    !press.maximize.forwarded && !press.unmaximize.forwarded &&
    press.fresh.forwarded === 1 && press.space.forwarded === 1, 'only fresh input forwarded');
}

async function focusHandoff() {
  if (document.hidden) await new Promise(resolve =>
    document.addEventListener('visibilitychange', resolve, {once:true}));
  if (!document.hasFocus()) await new Promise(resolve =>
    window.addEventListener('focus', resolve, {once:true}));
  await frame();
  check(document.hasFocus(), 'isolated renderer has focus');
  const marker = 'data-window-changer-original';
  const source = {resolveTabTitle:item => item === row ? refs : null};
  // Install on an empty slot first. The host owns the binding by the time
  // its real caption is created and the first focus handoff occurs.
  const binding = installTitleLayout(slot, source);
  rebuild();
  refs.close.tabIndex = 0;
  refs.close.focus();
  check(document.activeElement === refs.close, 'original close has keyboard focus');
  let cancelled = 0;
  refs.close.addEventListener('blur', () => {
    ++cancelled;
    binding.dispose();
  }, {once:true});
  binding.refresh();
  await frame();
  press.dispose = {cancelled, connected:!!host(), marker:group.hasAttribute(marker),
    inert:group.inert, visible:group.checkVisibility()};
  check(cancelled === 1 && !host(), 'host disposed during focus handoff');
  check(!group.inert && !group.hasAttribute(marker) && group.checkVisibility(),
    'original group still usable after synchronous disposal');
  refs.close.focus();
  check(document.activeElement === refs.close, 'original close can regain focus');
  let nested = 0;
  slot.replaceChildren();
  const next = installTitleLayout(slot, source);
  rebuild();
  const old = group;
  refs.close.tabIndex = 0;
  refs.close.focus();
  refs.close.addEventListener('blur', () => {
    ++nested;
    rebuild();
    next.refresh();
  }, {once:true});
  next.refresh();
  await frame();
  check(nested === 1 && !old.inert && !old.hasAttribute(marker),
    'retired group remains unmarked after a nested replacement');
  verify('new title at physical left after nested replacement');
  menuButton.click();
  refs.tabs.querySelector('button').click();
  check(menu === 1 && tabsClosed === 1, 'menu and tab close remain independent');
  next.dispose();
  check(!host() && !group.inert && !group.hasAttribute(marker) && group.checkVisibility(),
    'replacement title returned once');

  slot.replaceChildren();
  const silent = installTitleLayout(slot, source);
  rebuild();
  const obsolete = group;
  refs.close.tabIndex = 0;
  refs.close.focus();
  refs.close.addEventListener('blur', rebuild, {once:true});
  silent.refresh();
  check(obsolete !== group && !obsolete.hasAttribute(marker) && !obsolete.inert,
    'unannounced replacement leaves the retired controls alone');
  verify('unannounced title replacement ready before the next paint');
  silent.dispose();
  check(!host() && !group.inert && group.checkVisibility(), 'recovered title can be returned');
}

async function revealTitle() {
  // No size changes or DOM writes between the two ends of the effect.
  const done = type => new Promise(resolve => slot.addEventListener(type, resolve, {once:true}));
  const finished = done('animationend');
  slot.dataset.enter = '';
  await Promise.resolve();
  check(!!host() && group.inert && getComputedStyle(slot).opacity === '0', 'entrance prepared before reveal');
  pending = null;
  buttons()[0].click();
  check(!pending, 'transparent red cannot dispatch');
  await finished;
  await frame();
  press.entrance = {visible:getComputedStyle(slot).opacity, mounted:!!host(), inert:group.inert};
  delete slot.dataset.enter;
  await frame();
  slot.style.opacity = '0';
  await frame();
  check(!host() && !group.inert, 'transparent title handed back');
  slot.style.transition = 'opacity 150ms linear';
  getComputedStyle(slot).opacity;
  const faded = done('transitionend');
  slot.style.opacity = '1';
  await Promise.resolve();
  check(!!host() && group.inert, 'transition prepared before reveal');
  await faded;
  await frame();
  press.fade = {visible:getComputedStyle(slot).opacity, mounted:!!host(), inert:group.inert};
  for (const state of [press.entrance, press.fade])
    check(state.visible === '1' && state.mounted && state.inert, 'visible title reacquired without resize');
  verify('visible after opacity transition');
  slot.style.transition = 'none';
  slot.style.transform = 'translateX(10%)';
  await frame();
  check(!host() && !group.inert, 'shifted slot returned');
  slot.style.transition = 'transform 120ms linear';
  getComputedStyle(slot).transform;
  const restored = done('transitionend');
  slot.style.transform = 'none';
  await restored;
  await frame();
  verify('transform completion restores original left edge');
  slot.style.cssText = '';
  await frame();
}

async function run() {
  const css = document.querySelector('link');
  await new Promise((resolve, reject) => {
    css.onload = resolve;
    css.onerror = () => reject(Error('layout stylesheet'));
    css.href = query.get('css');
  });
  if (role === 'focus-handoff') return focusHandoff();
  rebuild();
  const inset = getComputedStyle(row).paddingLeft;
  const binding = installTitleLayout(slot, {resolveTabTitle: item => {
    ++resolutions;
    return item === row ? refs : null;
  }});
  await frame();
  verify('first title render');
  if (role === 'main') {
    if (document.hidden) await new Promise(resolve =>
      document.addEventListener('visibilitychange', resolve, {once:true}));
    check(row.firstElementChild === menuButton && row.lastElementChild === group, 'original edge selectors');
    let escaped = 0;
    const reject = e => { ++escaped; e.stopImmediatePropagation(); };
    group.addEventListener('click', reject, true);
    for (const original of group.children) {
      original.click();
      original.firstElementChild.click();
    }
    group.removeEventListener('click', reject, true);
    check(!escaped && !pending, 'hidden icon buttons and their descendants blocked');
    row.firstElementChild.click();
    refs.tabs.querySelector('button').click();
    check(menu === 1 && tabsClosed === 1 && !pending, 'menu and tab close isolated');
    await verifySkinOrder();
    await exercisePress(binding);
    await revealTitle();
    check(!press.escape.forwarded, 'escape cancelled pending close');
    const input = document.querySelector('input');
    input.focus();
    input.setSelectionRange(1, 5);
    const initial = host();
    const red = buttons()[0];
    const skin = document.createElement('link');
    skin.rel = 'stylesheet';
    skin.href = './tab-theme.css';
    await new Promise((resolve, reject) => {
      skin.onload = resolve;
      skin.onerror = () => reject(Error('theme stylesheet'));
      document.head.append(skin);
    });
    check(getComputedStyle(row).flexDirection === 'row-reverse', 'external theme applied');
    verify('external theme loaded before paint');
    skin.remove();
    await Promise.resolve();
    verify('external theme removed before paint');
    check(initial === host() && red === buttons()[0] && document.activeElement === input &&
      input.selectionStart === 1 && input.selectionEnd === 5, 'external theme kept commands and selection');
    row.dir = 'rtl';
    await frame();
    verify('RTL');
    check(host() === initial && input === document.activeElement && input.selectionStart === 1 &&
      input.selectionEnd === 5, 'retained strip and input');
    row.style.flexDirection = 'row-reverse';
    refs.minimize.setAttribute('aria-disabled','true');
    await frame();
    verify('row reverse');
    buttons()[1].click();
    check(buttons()[1].disabled && !pending, 'disabled command');
    refs.minimize.removeAttribute('aria-disabled');
    await frame();
    await fire(2, 'maximize');
    await fire(2, 'unmaximize');
    await fire(1, 'minimize');
    const keepStrip = host(), [oldRed, yellow, green] = buttons();
    refs.close.replaceWith(refs.close = icon('close'));
    pending = null;
    group.addEventListener('click', reject, true);
    refs.close.click();
    group.removeEventListener('click', reject, true);
    check(!escaped && !pending, 'replacement window button blocked before observer delivery');
    await frame();
    verify('replacement in original tab group');
    pending = null;
    oldRed.click();
    check(!pending && keepStrip === host() && buttons()[0] !== oldRed && buttons()[1] === yellow &&
      buttons()[2] === green, 'retained tab controls and retired close');
    await fire(0, 'close');
    const source = refs.close;
    refs.close = refs.tabs.querySelector('button');
    pending = null;
    buttons()[0].click();
    check(!pending && tabsClosed === 1, 'pending tab reference cannot dispatch window close');
    binding.refresh();
    check(!host() && !group.inert && group.checkVisibility(), 'tab cannot provide window close');
    refs.close = source;
    binding.refresh();
    verify('window action references restored');
    const old = refs.close;
    old.replaceWith(icon('close'));
    await frame();
    check(!host() && !group.inert && group.checkVisibility(), 'stale source rejected');
    refs.close = group.lastElementChild;
    binding.refresh();
    verify('references recovered');
    const help = document.createElement('button');
    let helped = 0;
    help.onclick = e => { ++helped; e.stopPropagation(); };
    refs.close.append(help);
    pending = null;
    help.click();
    await frame();
    check(!host() && !group.inert && help.checkVisibility() && helped === 1 && !pending,
      'nested action preserved before observer delivery');
    help.remove();
    await frame();
    verify('after nested action');
    const oldGroup = group;
    rebuild();
    await frame();
    verify('replacement');
    check(!oldGroup.inert, 'retired group released');
    const count = resolutions;
    refs.tabs.querySelector('button').dataset.status = 'unsaved';
    refs.tabs.querySelector('button').textContent = 'Document';
    document.title = 'Document';
    await frame();
    check(resolutions === count, 'document and tab text did not refresh commands');
    let writes = 0;
    const observer = new MutationObserver(records => { writes += records.length; });
    observer.observe(slot, {attributes:true, childList:true, subtree:true});
    await new Promise(resolve => setTimeout(resolve, 450));
    observer.disconnect();
    check(!writes && resolutions === count, 'idle without writes or lookups');
  } else if (role === 'owned') {
    const old = buttons()[0];
    document.documentElement.dataset.theme = 'mirrored';
    await frame();
    verify('owned single command in attribute skin');
    check(old === buttons()[0], 'retained owned red key');
    await fire(0, 'close');
  }
  binding.dispose();
  check(!host() && !group.inert && group.checkVisibility() &&
     getComputedStyle(row).paddingLeft === inset, 'restore layout and group');
}
run().then(() => window.fixture.report({checks, press}), e => window.fixture.report({checks, press, error:e.stack}));
