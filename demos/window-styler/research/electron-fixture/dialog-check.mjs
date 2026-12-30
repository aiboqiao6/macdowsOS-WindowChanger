import {installTitleLayout} from '../../dom-title-layout.mjs';

const query = new URLSearchParams(location.search);
const role = query.get('role');
const slot = document.querySelector('.td-dialog');
const input = slot.querySelector('input');
const footer = slot.querySelector('button');
const checks = [];
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const lights = () => slot.querySelector('window-changer-lights');
const red = () => lights()?.shadowRoot.querySelector('button');
let refs, pending, attempts = 0, lookups = 0, links = 0, applied = 0;
function check(value, name) {
  if (!value) throw Error(name);
  checks.push(name);
}
function command(button) {
  if (button !== refs.close) throw Error('stale source');
  ++attempts;
  pending = window.fixture.command('close');
}
function read() {
  const header = slot.firstElementChild;
  const close = header.querySelector('a');
  close.onclick = event => { ++links; event.preventDefault(); };
  refs = {header, close, heading:header.querySelector('h2'), requestClose:command};
}
function bounds() {
  return JSON.stringify([refs.heading, input, footer].map(x => x?.getBoundingClientRect().toJSON()));
}
function verify(label, inset = 8) {
  const control = red();
  const rect = control?.getBoundingClientRect();
  check(control && lights().parentElement === refs.header && rect.left === inset &&
    document.elementFromPoint(rect.left + rect.width / 2, rect.top + rect.height / 2) === lights() &&
    refs.close.inert && getComputedStyle(refs.close).display === 'none' &&
    getComputedStyle(lights()).webkitAppRegion === 'no-drag' &&
    getComputedStyle(refs.header).webkitAppRegion === 'drag', label);
}
async function run() {
  const css = document.querySelector('link');
  await new Promise((resolve, reject) => {
    css.onload = resolve;
    css.onerror = () => reject(Error('stylesheet unavailable'));
    css.href = query.get('css');
  });
  if (role === 'owned') slot.querySelector('h2').remove();
  read();
  const originalBounds = bounds();
  const oldHit = refs.close.getBoundingClientRect();
  const initial = refs.close;
  footer.onclick = () => ++applied;
  input.focus();
  input.setSelectionRange(1, 5);
  if (role === 'owned') initial.focus();
  const binding = installTitleLayout(slot, {resolveDialogTitle(row) {
    ++lookups;
    return refs.header === row ? refs : null;
  }});
  await frame();
  verify('first title layout');
  initial.click();
  initial.firstElementChild.dispatchEvent(new MouseEvent('click', {bubbles:true,cancelable:true}));
  check(!links && !attempts, 'hidden link and icon blocked');
  if (role === 'owned') check(lights().shadowRoot.activeElement === red(), 'focused link handed to red');
  check(bounds() === originalBounds && input.selectionStart === 1 && input.selectionEnd === 5 &&
    document.elementFromPoint(oldHit.left + 1, oldHit.top + 1) !== initial, 'body, heading, input and old hit area');
  if (role === 'main') {
    const oldKey = red();
    const prompt = document.createElement('dialog');
    document.body.append(prompt);
    prompt.showModal();
    oldKey.click();
    await frame();
    oldKey.click();
    check(!attempts && !links && oldKey === red() && initial.inert, 'modal blocks pending dialog command');
    prompt.close();
    prompt.remove();
    const saved = refs;
    refs = {...saved, requestClose:() => { throw Error('wrong command'); }};
    oldKey.click();
    check(!attempts && !links, 'stale callback blocked before mutation');
    refs = saved;
    refs.close.setAttribute('aria-disabled', 'true');
    await frame();
    check(red().disabled, 'disabled original command');
    refs.close.removeAttribute('aria-disabled');
    const next = initial.cloneNode(true);
    initial.replaceWith(next);
    read();
    oldKey.click();
    next.firstElementChild.click();
    await frame();
    verify('original link replaced');
    check(!attempts && !links && !initial.inert && red() !== oldKey, 'old key cannot reach replacement');
    const oldHeader = refs.header;
    const header = oldHeader.cloneNode(true);
    oldHeader.replaceWith(header);
    read();
    refs.close.click();
    check(!links && !attempts && refs.close.inert && red(), 'cloned header blocked before mutation delivery');
    await frame();
    verify('cloned skin');
    check(!oldHeader.querySelector('a').inert && !oldHeader.querySelector('window-changer-lights'), 'retired row restored');
    slot.dir = 'rtl';
    await frame();
    verify('physical left in RTL');
    slot.style.setProperty('--dialog-padding-x', '36px');
    await frame();
    verify('theme inset changed');
    slot.style.setProperty('--dialog-padding-x', '24px');
    await frame();
    verify('limited space preserves hit area', 4);
    slot.style.setProperty('--dialog-padding-x', '10px');
    await frame();
    check(!lights() && !refs.close.inert, 'narrow inset cannot overlap heading');
    slot.style.setProperty('--dialog-padding-x', '36px');
    await frame();
    verify('restore after narrow inset');
    refs.header.style.position = 'absolute';
    await frame();
    check(!lights() && !refs.close.inert, 'offset header rejected');
    refs.header.style.position = '';
    await frame();
    verify('return to original block layout');
    const marker = document.createElement('button');
    refs.header.append(marker);
    await frame();
    check(!lights() && !refs.close.inert, 'unknown business command untouched');
    marker.remove();
    slot.removeAttribute('dir');
    slot.removeAttribute('style');
    await frame();
    verify('refresh after business command removed');
    footer.click();
    check(applied === 1 && bounds() === originalBounds, 'footer command and original dimensions');
    await frame();
    const start = lookups;
    let writes = 0;
    const observer = new MutationObserver(records => { writes += records.length; });
    observer.observe(slot, {attributes:true, childList:true, subtree:true});
    await new Promise(resolve => setTimeout(resolve, 450));
    observer.disconnect();
    check(!writes && start === lookups, 'idle without writes or lookups');
  }
  if (role !== 'reload') {
    red().click();
    check(await pending === 'close' && attempts === 1 && !links, 'host close once without link navigation');
  }
  if (role === 'owned') red().focus();
  binding.dispose();
  if (role === 'owned') {
    check(document.activeElement === initial, 'focus restored to the original link');
    initial.click();
    check(links === 1, 'restored link handles its original action once');
  }
  check(!lights() && !refs.close.inert && refs.close.checkVisibility() && bounds() === originalBounds,
    'restored text, controls and layout');
}
run().then(() => window.fixture.report({checks}), e => window.fixture.report({checks, error:e.stack}));
