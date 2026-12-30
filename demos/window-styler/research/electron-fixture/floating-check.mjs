import {installTitleLayout} from '../../dom-title-layout.mjs';
const query = new URLSearchParams(location.search);
const find = selector => document.querySelector(selector);
const slot = find('.xmpc-player'), row = slot.firstElementChild;
const checks = [];
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const lights = () => find('window-changer-lights');
const keys = () => lights()?.shadowRoot.querySelectorAll('button');
let pending, calls = 0, tools = 0, drags = 0;
function check(ok, label) {
  if (!ok) throw Error(label);
  checks.push(label);
}
function bind() {
  for (const [id, action] of [['#min','minimize'],['#max','toggle'],['#close','close']])
    find(id).onclick = () => { ++calls; pending = fixture.command(action); };
  find('#pin').onclick = e => {e.preventDefault(); ++tools;};
}
function verify(label) {
  check(keys()?.length === 3 && Math.abs(keys()[0].getBoundingClientRect().left - 8) < 0.5 &&
    find('#close').parentElement.inert && !find('#min').getClientRects().length &&
    find('#pin').getClientRects().length, label);
}
try {
  const sheet = find('link');
  await new Promise((resolve,reject) => {sheet.onload=resolve; sheet.onerror=reject; sheet.href=query.get('css');});
  bind();
  const binding = installTitleLayout(slot,{resolveFloatingTitle(header) {
    if (!slot.classList.contains('is-popup')) return;
    return {group:find('.xmpc-player-operate'), heading:header.querySelector('h1'),
      close:find('#close'), minimize:find('#min'), maximizeRestore:find('#max'),
      retracted:slot.classList.contains('is-hover')};
  }});
  verify('first layout');
  if (query.get('role') === 'main') {
    const original = lights();
    for (const type of ['pointerdown','pointermove','pointerup','dblclick']) {
      row.addEventListener(type, () => ++drags);
      for (const node of [keys()[0],find('h1')])
        node.dispatchEvent(new PointerEvent(type,{bubbles:true, composed:true}));
    }
    check(drags === 4,'drag only on title');
    find('#pin').click();
    find('#close').click();
    check(tools === 1 && calls === 0, 'pin and cached command');
    for (const [index,expected] of [[2,'maximize'],[2,'unmaximize'],[1,'minimize']]) {
      keys()[index].click();
      check(await pending === expected,expected);
      if (expected === 'maximize') {
        const old = keys()[2];
        find('#max').replaceWith(find('#max').cloneNode(true));
        bind();
        await frame();
        old.click();
        check(calls === 1 && lights() === original, 'restore replaces maximize');
      }
    }
    slot.dir = 'rtl';
    await frame();
    verify('mirrored');
    const slide = async () => {
      const completed = new Promise(resolve => row.addEventListener('transitionend',resolve,{once:true}));
      slot.classList.toggle('is-hover');
      await completed;
    };
    await slide();
    keys()[0].click();
    check(lights() === original && keys()[0].disabled && calls === 3,'retracted command blocked');
    await slide();
    verify('slide return');
    check(lights() === original && !keys()[0].disabled,'same lamps');
    const old = keys()[0];
    slot.classList.remove('is-popup');
    await frame();
    check(!lights() && !find('#close').parentElement.inert,'embedded mode released');
    slot.classList.add('is-popup');
    await frame();
    old.click();
    check(calls === 3,'old mode close blocked');
    verify('standalone mode');
  }
  keys()[0].click();
  check(await pending === 'close','close veto');
  binding.dispose();
  check(!lights() && !find('#min').parentElement.inert && find('#close').getClientRects().length,'restore');
  fixture.report({checks});
} catch(error) {fixture.report({checks,error:String(error.stack || error)});}
