import {installTitleLayout} from '../../dom-title-layout.mjs';
const query = new URLSearchParams(location.search), slot = document.querySelector('.login-container-wrap');
const find = selector => slot.querySelector(selector);
const checks = [];
function check(value, name) {
  if (!value) throw Error(name);
  checks.push(name);
}
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const lights = () => find('window-changer-lights');
const keys = () => lights()?.shadowRoot.querySelectorAll('button');
const bounds = () => JSON.stringify(['.login-qr-code-box','input'].map(s => find(s).getBoundingClientRect()));
let calls = 0, pending, tools = 0, resolves = 0;
function bind() {
  for (const [id, action] of [['#min','minimize'],['#close','close']])
    find(id).onclick = () => { ++calls; pending = fixture.command(action); };
}
function verify(label, row = '.login-brand') {
  const box = keys()?.[0].getBoundingClientRect();
  check(keys()?.length === 2 && lights().parentElement === find(row) &&
    Math.round(box.left - 8) === slot.clientLeft && document.elementFromPoint(box.left+6, box.top+10) === lights() &&
    find('.login-icon').inert && getComputedStyle(find('.login-icon')).display === 'none', label+JSON.stringify([box,slot.clientLeft,box && document.elementFromPoint(box.left+6,box.top+10)?.localName,keys()?.length]));
}
try {
  const sheet = document.querySelector('link');
  await new Promise((resolve,reject) => {sheet.onload=resolve; sheet.onerror=reject; sheet.href=query.get('css');});
  bind();
  const before = bounds();
  const binding = installTitleLayout(slot.parentElement, {resolveSplitTitle() {
    ++resolves;
    return {heading:find('.login-brand'), strip:find('.drag-area'), close:find('#close'),
      minimize:find('#min'), mask:document.querySelector('.login-auto-login-mask')};
  }});
  verify('first layout');
  if (query.get('role') === 'main') {
    const old = keys()[0], brand = find('.login-page-left');
    find('#close').click();
    find('img').onclick = find('button').onclick = () => ++tools;
    find('img').click();
    find('button').click();
    check(!calls && tools === 2 && before === bounds(), 'original blocked and body unchanged');
    keys()[1].click();
    check(await pending === 'minimize', 'minimize and restore');
    slot.dir = 'rtl';
    await frame();
    verify('mirrored strip', '.drag-area');
    old.click();
    check(calls === 1, 'old source disconnected');
    brand.style.order = '1';
    await frame();
    verify('reordered brand');
    const mask = document.createElement('div');
    mask.className = 'login-auto-login-mask';
    slot.after(mask);
    keys()[0].click();
    check(keys()[0].disabled && calls === 1, 'cover blocks same-task command');
    mask.remove();
    await frame();
    check(!keys()[0].disabled, 'uncovered');
    slot.dir = 'ltr';
    brand.style.order = '';
    brand.replaceWith(brand.cloneNode(true));
    find('.drag-area').replaceWith(find('.drag-area').cloneNode(true));
    bind();
    await frame();
    verify('rebuilt controls');
    await frame();
    const count = resolves;
    find('input').value = 'edited';
    await new Promise(resolve => setTimeout(resolve,180));
    check(count === resolves, 'idle');
  }
  keys()[0].click();
  check(await pending === 'close', 'close veto');
  binding.dispose();
  check(!lights() && !find('.login-icon').inert && getComputedStyle(find('.login-icon')).display === 'flex' &&
    before === bounds(), 'restore');
  fixture.report({checks});
} catch (error) { fixture.report({checks,error:String(error.stack || error)}); }
