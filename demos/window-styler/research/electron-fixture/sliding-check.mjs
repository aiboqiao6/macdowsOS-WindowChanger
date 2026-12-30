import {installTitleLayout} from '../../dom-title-layout.mjs';
const query = new URLSearchParams(location.search);
const find = selector => document.querySelector(selector);
const slot = find('.video-wrap'), panel = slot.parentElement;
const checks = [];
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const lights = () => find('window-changer-lights');
const keys = () => lights()?.shadowRoot.querySelectorAll('button');
let pending, calls = 0, tools = 0, resolves = 0;
function check(ok, label) {
  if (!ok) throw Error(label);
  checks.push(label);
}
function bind() {
  for (const [id, action] of [['#min','minimize'],['#max','toggle'],['#close','close']])
    find(id).onclick = () => { ++calls; pending = fixture.command(action); };
  for (const id of ['#pin','#shortcuts','.video-vip-btn']) find(id).onclick = () => ++tools;
}
function verify(label) {
  const box = keys()?.[0].getBoundingClientRect();
  check(keys()?.length === 3 && box.left === 8 && document.elementFromPoint(18,box.top+10) === lights() &&
    find('#close').inert && find('#min').parentElement.inert && !find('#min').getClientRects().length &&
    !find('.video-icon-border').getClientRects().length && find('#pin').getClientRects().length, label);
}
try {
  const sheet = find('link');
  await new Promise((resolve,reject) => {sheet.onload=resolve; sheet.onerror=reject; sheet.href=query.get('css');});
  bind();
  const binding = installTitleLayout(slot,{resolveSlidingTitle(row) {
    ++resolves;
    return {group:find('.video-close'), heading:find('.video-title'), separator:find('.video-icon-border'),
      close:find('#close'), minimize:find('#min'), maximizeRestore:find('#max'),
      retracted:panel.classList.contains('video-look-hide')};
  }});
  verify('first layout');
  if (query.get('role') === 'main') {
    const original = lights();
    for (const id of ['#pin','#shortcuts','.video-vip-btn','#min','#close']) find(id).click();
    check(tools === 3 && calls === 0, 'tool and command isolation');
    for (const [index,expected] of [[2,'maximize'],[2,'unmaximize'],[1,'minimize']]) {
      keys()[index].click();
      check(await pending === expected,expected);
    }
    panel.dir = 'rtl';
    await frame();
    verify('mirrored');
    const max = find('#max').parentElement;
    max.remove();
    await frame();
    check(keys()?.length === 2 && lights() === original && !max.inert,'temporary two-key mode');
    find('#close').before(max);
    await frame();
    verify('capability restored');
    const slide = async state => {
      const completed = new Promise(resolve => slot.firstElementChild.addEventListener('transitionend',resolve,{once:true}));
      panel.className = 'video-look video-look-'+state;
      await completed;
    };
    await slide('hide');
    keys()[0].click();
    check(lights() === original && keys()[0].disabled && calls === 3,'retracted command blocked');
    await slide('Show');
    verify('slide return');
    check(lights() === original && !keys()[0].disabled, 'same lamps');
    const old = keys()[0];
    slot.firstElementChild.replaceWith(slot.firstElementChild.cloneNode(true));
    bind();
    await frame();
    old.click();
    check(calls === 3,'stale close blocked');
    verify('rebuilt header');
    await frame();
    const count = resolves;
    find('.video-page').textContent = 'progress';
    await new Promise(resolve => setTimeout(resolve,150));
    check(resolves === count,'idle');
  }
  keys()[0].click();
  check(await pending === 'close','close veto');
  binding.dispose();
  check(!lights() && !find('#min').parentElement.inert && find('#close').getClientRects().length &&
    find('.video-icon-border').getClientRects().length, 'restore');
  fixture.report({checks});
} catch(error) {fixture.report({checks,error:String(error.stack || error)});}
