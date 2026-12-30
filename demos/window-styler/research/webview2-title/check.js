import {installTitleLayout} from './dom-title-layout.mjs';
const slot = document.querySelector('#slot');
const group = slot.querySelector('[data-window-controls]');
const source = [...group.children];
const child = location.search === '?child';
const post = command => chrome.webview.postMessage(command);
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const host = () => slot.querySelector('window-changer-lights');
const keys = () => host().shadowRoot.querySelectorAll('button');
function check(value, name) { if (!value) throw Error(name); }
function verify(count) {
  check(host() && keys().length === count && host().getBoundingClientRect().left === 0, 'lights');
  const red = keys()[0], bounds = red.getBoundingClientRect();
  check(bounds.left === 0 && bounds.width === 20 && host().getBoundingClientRect().width === count * 20 + 12,
    'red hit starts at the left and strip keeps its original width');
  check(host().shadowRoot.elementFromPoint(bounds.left + 1, bounds.top + bounds.height / 2) === red,
    'red hit available at the outer edge');
  check(getComputedStyle(red, '::before').width === '12px', 'dot size');
  check(group.inert && !group.checkVisibility() && !group.matches(':focus-within'), 'suppression');
}
function send(activate) {
  return new Promise(resolve => {
    chrome.webview.addEventListener('message', e => resolve(e.data), {once:true});
    activate();
  });
}
function component() {
  const outer = document.createElement('window-shell');
  outer.style.display = 'block';
  const inner = document.createElement('title-component');
  inner.style.display = 'block';
  const tree = outer.attachShadow({mode:'open'});
  tree.append(inner);
  const root = inner.attachShadow({mode:'open'});
  root.append(document.querySelector('style').cloneNode(true));
  document.body.append(outer);
  root.append(slot);
  return {outer, root};
}
// Simulate a queued activation without a pointer press. Inert ancestors
// suppress physical input, but do not cancel a programmatic click.
async function checkDispatch(binding, outer, root, input) {
  const before = host(), original = keys()[0], counts = {};
  let calls = 0;
  const received = e => { e.stopImmediatePropagation(); ++calls; };
  group.addEventListener('click', received, true);
  function command(name) {
    const prior = calls;
    keys()[0].click();
    counts[name] = calls - prior;
  }
  const sibling = document.createElement('prompt-container');
  document.body.append(sibling);
  const siblingRoot = sibling.attachShadow({mode:'open'});
  for (const [name, parent] of [['page', document.body], ['outer', outer.shadowRoot], ['inner', root],
                               ['sibling', siblingRoot]]) {
    const prompt = document.createElement('dialog');
    prompt.append(document.createElement('button'));
    parent.append(prompt);
    prompt.showModal();
    command(name);
    await frame();
    command(name + 'Open');
    prompt.close();
    prompt.show();
    command(name + 'Modeless');
    prompt.close();
    prompt.remove();
  }
  sibling.remove();
  check(host() === before && keys()[0] === original && group.inert, 'modal replaced title');
  input.focus();
  input.setSelectionRange(1, 3);
  // CSSOM edits and adopted stylesheets generate no DOM mutation records.
  const sheet = new CSSStyleSheet();
  sheet.replaceSync('[data-window-action=close] {display:none}');
  root.adoptedStyleSheets.push(sheet);
  command('adopted');
  counts.released = !host() && !group.inert;
  sheet.replaceSync('');
  binding.refresh();
  verify(3);
  sheet.insertRule('[data-window-action=close] {visibility:hidden}');
  command('inserted');
  counts.releasedAgain = !host() && !group.inert;
  root.adoptedStyleSheets = root.adoptedStyleSheets.filter(item => item !== sheet);
  binding.refresh();
  command('live');
  group.removeEventListener('click', received, true);
  verify(3);
  check(root.activeElement === input && input.selectionStart === 1 && input.selectionEnd === 3,
    'lost editor during dispatch');
  check(Object.entries(counts).every(([name, value]) =>
    name.startsWith('released') ? value : value === Number(name.endsWith('Modeless') || name === 'live')),
    'command dispatch ' + JSON.stringify(counts));
  await send(() => post('dispatch ' + JSON.stringify(counts)));
}
// Resizing only the viewport height need not resize any DOM boxes. A
// compact skin can still reverse the entire title without a DOM write.
async function checkViewport(root, input) {
  const sheet = document.createElement('style');
  sheet.textContent = '@media(max-height:' + Math.floor(innerHeight * .8) +
    'px){header{flex-direction:row-reverse}}';
  root.append(sheet);
  await frame();
  await frame();
  const strip = host(), red = keys()[0], result = {};
  for (const state of ['short', 'tall']) {
    const resized = new Promise(resolve => addEventListener('resize', resolve, {once:true}));
    await Promise.all([resized, send(() => post(state))]);
    await frame();
    result[state] = {width:innerWidth, height:innerHeight, order:getComputedStyle(strip.parentElement).flexDirection,
      left:red.getBoundingClientRect().left, same:host() === strip && keys()[0] === red};
  }
  check(result.short.order === 'row-reverse' && result.tall.order === 'row' &&
    result.short.width === result.tall.width && result.short.height < result.tall.height &&
    Object.values(result).every(item => item.left === 0 && item.same), 'viewport ' + JSON.stringify(result));
  verify(3);
  check(root.activeElement === input && input.selectionStart === 1 && input.selectionEnd === 3, 'viewport focus');
  sheet.remove();
  await send(() => post('viewport ' + JSON.stringify(result)));
}
// Keep every existing node in place. Application blur handlers can change
// whether this group still consists exclusively of window commands.
async function checkFocusMutation() {
  const target = child ? source[2] : source[1];
  const tool = child ? target : document.createElement('button');
  const originalAction = target.dataset.windowAction;
  let changes = 0, clicks = 0;
  // Reuse a settled binding while the renderer finishes its title.
  // No first-observation resize should repair a missed DOM mutation.
  const close = source[2];
  const role = close.dataset.windowAction;
  close.removeAttribute('data-window-action');
  const binding = installTitleLayout(slot);
  await frame();
  await frame();
  check(!host() && !group.inert, 'no close role during construction');
  close.dataset.windowAction = role;
  tool.addEventListener('click', () => ++clicks, {once:true});
  target.focus();
  check(group.getRootNode().activeElement === target, 'source focus before changing group');
  target.addEventListener('blur', () => {
    ++changes;
    if (child) target.removeAttribute('data-window-action');
    else {
      tool.type = 'button';
      tool.textContent = 'Pin';
      group.append(tool);
    }
  }, {once:true});
  binding.refresh();
  const visible = () => !host() && !group.inert && tool.checkVisibility({visibilityProperty:true});
  const immediate = visible();
  tool.focus();
  const focus = group.getRootNode().activeElement === tool;
  await frame();
  const first = visible();
  check(changes === 1 && immediate && first && focus,
    'blur group ' + JSON.stringify({child, changes, immediate, first, focus, inert:group.inert}));
  tool.click();
  check(clicks === 1, 'first tool click during title handoff');
  if (child) target.dataset.windowAction = originalAction;
  else tool.remove();
  await frame();
  verify(child ? 1 : 3);
  // A renderer can reuse this exact button as a tool and invoke it
  // synchronously, before the mutation observer delivers its new role.
  let reused = 0;
  target.addEventListener('click', () => ++reused, {once:true});
  target.removeAttribute('data-window-action');
  target.click();
  check(reused === 1 && !host() && !group.inert && target.checkVisibility(),
    'reused tool ' + JSON.stringify({child, reused, inert:group.inert}));
  // If the host disables its own group while focus is leaving, no light
  // may bypass that decision. Re-enable only through the host's mutation.
  target.focus();
  let locked = 0;
  target.addEventListener('blur', () => { ++locked; group.inert = true; }, {once:true});
  target.dataset.windowAction = originalAction;
  binding.refresh();
  check(locked === 1 && group.inert && !host() && !group.hasAttribute('data-window-changer-original'),
    'host lock ' + JSON.stringify({child, locked, inert:group.inert, lights:!!host()}));
  group.inert = false;
  await frame();
  verify(child ? 1 : 3);
  binding.dispose();
  check(!host() && !group.inert && group.checkVisibility(), 'focus change release');
  return {changes, immediate, first, focus, clicks, reused, locked};
}
async function checkAlignment() {
  const row = group.parentElement, strip = host(), red = keys()[0];
  const tools = [row.querySelector('#help'), row.querySelector('strong'), row.querySelector('input')];
  const sheet = new CSSStyleSheet();
  const scope = row.getRootNode();
  scope.adoptedStyleSheets.push(sheet);
  const samples = {};
  for (const item of tools) item.hidden = true;
  row.dir = 'rtl';
  async function record(name) {
    await frame();
    samples[name] = host()?.getBoundingClientRect().left ?? 'missing';
    check(samples[name] === 0, 'physical edge ' + JSON.stringify(samples));
    verify(child ? 1 : 3);
    check(host() === strip && keys()[0] === red, 'skin recreated lights');
  }
  await record('only');
  for (const item of tools) item.hidden = false;
  tools[1].style.flex = 'none';
  row.style.justifyContent = 'center';
  await record('center');
  row.style.flexDirection = 'row-reverse';
  await record('reverse');
  sheet.replaceSync('header {justify-content: space-around!important}');
  await record('sheet');
  for (const control of [tools[0], tools[2]]) {
    const rect = control.getBoundingClientRect();
    check(scope.elementFromPoint(rect.left+rect.width/2, rect.top+rect.height/2) === control,
      'lost original tool hit');
  }
  scope.adoptedStyleSheets = scope.adoptedStyleSheets.filter(s => s !== sheet);
  row.removeAttribute('dir');
  row.style.removeProperty('justify-content');
  row.style.removeProperty('flex-direction');
  tools[1].style.removeProperty('flex');
  await record('restored');
  return samples;
}
// Some renderers put window commands directly among tools in a flex row.
// Exercise the same template in the page and in an owned shadow component.
async function checkFlat() {
  const row = group.parentElement, help = row.querySelector('#help'), input = row.querySelector('input');
  const originals = [...group.children], close = source[2];
  group.replaceWith(...originals);
  row.insertBefore(help, close);
  let tools = 0, commands = 0;
  const tool = () => ++tools, command = () => ++commands;
  help.addEventListener('click', tool);
  close.addEventListener('click', command);
  close.focus();
  const binding = installTitleLayout(slot);
  await frame();
  const strip = host(), red = keys()[0];
  function ready() {
    check(host() === strip && strip.getBoundingClientRect().left === 0 &&
      keys().length === originals.length && keys()[0] === red, 'flat physical edge or retained keys');
    check(!row.inert && help.checkVisibility() && !help.inert && help.parentElement === row &&
      originals.every(b => b.inert && !b.checkVisibility() && b.parentElement === row), 'flat suppression');
  }
  ready();
  check(strip.shadowRoot.activeElement === red, 'flat focus');
  close.click();
  close.querySelector('path').dispatchEvent(new MouseEvent('click', {bubbles:true}));
  check(!commands, 'flat cached close');
  help.click();
  red.click();
  check(tools === 1 && commands === 1, 'flat independent actions');
  input.focus();
  input.setSelectionRange(1, 3);
  row.dir = 'rtl';
  row.style.justifyContent = 'center';
  await frame();
  ready();
  check(row.getRootNode().activeElement === input && input.selectionStart === 1 && input.selectionEnd === 3,
    'flat editor');
  if (!child) {
    const old = keys()[1];
    source[0].removeAttribute('data-window-action');
    source[0].addEventListener('click', tool, {once:true});
    source[0].click();
    old.click();
    check(tools === 2 && !source[0].inert && source[0].checkVisibility() && keys().length === 2,
      'flat command reused as tool');
    source[0].dataset.windowAction = 'minimize';
    await frame();
    ready();
  }
  const copy = close.cloneNode(true);
  row.append(copy);
  await frame();
  check(!host() && !copy.inert && originals.every(b => !b.inert && b.checkVisibility()), 'duplicate close');
  copy.remove();
  await frame();
  check(host() && keys()[0] !== red && close.inert, 'flat rebuild');
  red.click();
  check(commands === 1, 'retired flat key');
  keys()[0].focus();
  binding.dispose();
  check(!host() && originals.every(b => !b.inert && b.checkVisibility()) &&
    row.getRootNode().activeElement === close, 'flat return');
  close.click();
  check(commands === 2, 'restored flat close');
  help.removeEventListener('click', tool);
  close.removeEventListener('click', command);
  row.removeAttribute('dir');
  row.style.removeProperty('justify-content');
  row.prepend(help);
  group.append(...originals);
  row.append(group);
  return {tools, commands, restored:true};
}
async function run() {
  const initialSheets = document.adoptedStyleSheets.length;
  source[2].innerHTML = '<svg aria-hidden="true" width="12" height="12"><path d="M1 1L11 11M11 1L1 11"/></svg>';
  if (child) {
    group.replaceChildren(source[2]);
    component();
  }
  const flat = await checkFlat();
  const blurGroup = await checkFocusMutation();
  source[2].onclick = () => post('close-child');
  source[0].onclick = () => post('unexpected minimize');
  source[1].onclick = () => post(source[1].textContent === 'Maximize' ? 'maximize' : 'restore');
  slot.querySelector('#help').onclick = () => post('help');
  // Register before installation to catch any click that reaches the
  // original handlers. Even a cached SVG target can bubble to Close.
  const captured = [];
  let nested = false;
  const capture = event => {
    event.stopImmediatePropagation();
    captured.push(event.target.localName);
    if (nested) {
      nested = false;
      source[2].dispatchEvent(new MouseEvent('click', {bubbles:true}));
    }
  };
  group.addEventListener('click', capture, true);
  const focused = child ? source[2] : source[1];
  focused.focus();
  check(group.getRootNode().activeElement === focused, 'original focus');
  const binding = installTitleLayout(slot);
  await frame();
  verify(child ? 1 : 3);
  const result = {flat, blurGroup, alignment:await checkAlignment(), focus:host().shadowRoot.activeElement === keys()[child ? 0 : 2]};
  for (const button of group.children) button.click();
  source[2].querySelector('path').dispatchEvent(new MouseEvent('click', {bubbles:true}));
  result.original = captured.length;
  nested = true;
  keys()[0].click();
  result.forwarded = captured.length - result.original;
  group.removeEventListener('click', capture, true);
  await send(() => post('handoff ' + JSON.stringify(result)));
  check(result.focus && !result.original && result.forwarded === 1, 'original command or focus ' + JSON.stringify(result));
  if (child) {
    verify(1);
    keys()[0].click();
    return;
  }
  verify(3);
  await send(() => post('first'));
  check(await send(() => keys()[2].click()) === 'maximize-Maximized', 'maximize');
  source[1].textContent = 'Restore';
  source[1].title = 'Restore';
  source[0].disabled = true;
  slot.dir = 'rtl';
  await frame();
  verify(3);
  check(keys()[1].disabled && keys()[2].title === 'Restore', 'capability');
  keys()[1].click();
  check(await send(() => keys()[2].click()) === 'restore-Normal', 'restore');
  const input = slot.querySelector('input');
  input.focus();
  input.value = 'keep';
  input.setSelectionRange(1, 3);
  const strip = host(), [red, yellow, green] = keys();
  const changes = [];
  const observer = new MutationObserver(batch => changes.push(...batch));
  observer.observe(group, {attributes:true, attributeFilter:['inert','data-window-changer-original']});
  observer.observe(strip.parentElement, {childList:true});
  source[1].remove();
  await frame();
  verify(2);
  check(document.activeElement === input && input.value === 'keep' &&
    input.selectionStart === 1 && input.selectionEnd === 3, 'focus');
  const retainedPair = host() === strip && keys()[0] === red && keys()[1] === yellow;
  group.append(source[1]);
  await frame();
  verify(3);
  // The component can reuse the same element in another role before the
  // mutation callback. A queued activation must never invoke its new command.
  let wrong = 0;
  const reject = event => { event.stopImmediatePropagation(); ++wrong; };
  group.addEventListener('click', reject, true);
  green.click();
  const old = keys()[2];
  source[1].dataset.windowAction = 'minimize';
  source[0].dataset.windowAction = 'maximize-restore';
  old.click();
  await frame();
  verify(3);
  check(keys()[2].disabled && !keys()[1].disabled, 'swapped actions');
  old.click();
  source[1].dataset.windowAction = 'maximize-restore';
  source[0].dataset.windowAction = 'minimize';
  await frame();
  group.removeEventListener('click', reject, true);
  verify(3);
  observer.disconnect();
  const writes = changes.filter(item => item.type === 'attributes').length;
  const removals = changes.filter(item => [...item.removedNodes].includes(strip)).length;
  const retained = retainedPair && host() === strip && keys()[0] === red;
  check(retained && !writes && !removals && !wrong,
    'roles retained=' + retained + ' suppressionWrites=' + writes + ' removed=' + removals + ' misrouted=' + wrong);
  await send(() => post('retained-roles'));
  // A skin can reverse a fixed-size row without touching any title node.
  const skin = document.createElement('style');
  skin.textContent = 'header { flex-direction:row-reverse }';
  document.head.append(skin);
  await Promise.resolve();
  check(host() === strip && red.getBoundingClientRect().left === 0,
    'document skin left the original strip on the wrong edge');
  verify(3);
  skin.firstChild.data = 'header { flex-direction:row }';
  await Promise.resolve();
  verify(3);
  check(host() === strip && keys()[0] === red && document.activeElement === input &&
    input.selectionStart === 1 && input.selectionEnd === 3, 'skin changed focus or rebuilt the strip');
  // An action can disappear in a new theme just before a queued activation.
  group.addEventListener('click', reject, true);
  skin.textContent = '[data-window-action=close] { display:none }';
  red.click();
  group.removeEventListener('click', reject, true);
  check(!wrong && !host() && !group.inert, 'hidden close command forwarded by an old key');
  skin.remove();
  await Promise.resolve();
  verify(3);
  await send(() => post('document-skin'));
  const {outer, root} = component();
  await Promise.resolve();
  verify(3);
  check(root.adoptedStyleSheets.length === 1, 'same-size move before next render');
  slot.removeAttribute('dir');
  outer.dir = 'rtl';
  await frame();
  verify(3);
  check(root.adoptedStyleSheets.length === 1 && document.adoptedStyleSheets.length === initialSheets,
    'scoped stylesheet');
  input.focus();
  input.setSelectionRange(1, 3);
  outer.dir = 'ltr';
  await frame();
  verify(3);
  check(root.activeElement === input && input.selectionStart === 1 && input.selectionEnd === 3,
    'shadow input selection');
  const componentSkin = document.createElement('style');
  componentSkin.textContent = 'header { flex-direction:row-reverse }';
  const live = host();
  root.append(componentSkin);
  await Promise.resolve();
  verify(3);
  componentSkin.media = 'not all';
  await Promise.resolve();
  verify(3);
  componentSkin.media = 'all';
  await Promise.resolve();
  verify(3);
  componentSkin.remove();
  await Promise.resolve();
  verify(3);
  check(host() === live && root.activeElement === input && input.selectionStart === 1 &&
    input.selectionEnd === 3, 'shadow skin changed focus or rebuilt the strip');
  await send(() => post('component-skin'));
  // Test an activation in the same task as an enable/disable round trip,
  // and a non-composed dialog event in a root added after the first bind.
  const current = keys()[0];
  const pointer = type => current.dispatchEvent(new PointerEvent(type,
    {bubbles:true, composed:true, pointerType:'mouse', pointerId:1, isPrimary:true, detail:1}));
  const invokeHeld = change => {
    pointer('pointerdown');
    change();
    pointer('pointerup');
    pointer('click');
  };
  group.addEventListener('click', reject, true);
  invokeHeld(() => { source[2].disabled = true; source[2].disabled = false; });
  check(!wrong && current === keys()[0], 'same-task command round trip');
  invokeHeld(() => {
    source[2].disabled = true;
    source[2].disabled = false;
    binding.refresh();
  });
  check(!wrong && current === keys()[0], 'synchronous host refresh');
  invokeHeld(() => {
    const dialog = document.createElement('dialog');
    outer.shadowRoot.append(dialog);
    dialog.showModal();
    dialog.close();
    dialog.remove();
  });
  check(!wrong && current === keys()[0], 'modal in outer shadow tree');
  const path = {};
  const record = (name, run) => {
    const before = wrong;
    run();
    path[name] = wrong - before;
  };
  record('inert', () => invokeHeld(() => { outer.inert = true; outer.inert = false; }));
  record('aria', () => invokeHeld(() => {
    outer.setAttribute('aria-disabled','true');
    outer.removeAttribute('aria-disabled');
    binding.refresh();
  }));
  outer.setAttribute('aria-disabled','true');
  record('held', () => current.click());
  path.disabled = [...keys()].every(key => key.disabled);
  outer.removeAttribute('aria-disabled');
  await Promise.resolve();
  record('fresh', () => invokeHeld(() => {}));
  check(!path.inert && !path.aria && !path.held && path.disabled && path.fresh === 1 &&
    keys()[0] === current, 'ancestor command ' + JSON.stringify(path));
  group.removeEventListener('click', reject, true);
  check(wrong === 1 && current === keys()[0] && group.inert &&
    root.activeElement === input && input.selectionStart === 1 && input.selectionEnd === 3, 'current press and selection');
  await send(() => post('shadow-press ' + JSON.stringify(path)));
  await checkDispatch(binding, outer, root, input);
  await checkViewport(root, input);
  outer.inert = true;
  await frame();
  check(!host() && !group.inert && group.checkVisibility(), 'ancestor inert');
  outer.inert = false;
  outer.style.position = 'relative';
  outer.style.left = '15%';
  await frame();
  check(!host() && !group.inert && group.checkVisibility(), 'offset host');
  outer.style.left = '';
  await frame();
  verify(3);
  const shell = document.createElement('layout-shell');
  shell.style.display = 'block';
  const projection = shell.attachShadow({mode:'open'});
  projection.innerHTML = '<div><slot name="primary"></slot></div><section><slot name="secondary"></slot></section>';
  const wrapper = projection.firstElementChild;
  const other = projection.lastElementChild;
  outer.slot = 'primary';
  document.body.append(shell);
  shell.append(outer);
  await Promise.resolve();
  verify(3);
  wrapper.style.transform = 'translateX(10%)';
  await Promise.resolve();
  check(!host() && !group.inert && group.checkVisibility(), 'projected title offset');
  outer.slot = 'secondary';
  await frame();
  verify(3);
  other.style.clipPath = 'inset(0 0 0 15%)';
  await Promise.resolve();
  check(!host() && !group.inert, 'projection clip');
  other.style.clipPath = '';
  await frame();
  verify(3);
  const parent = document.createElement('div');
  parent.style.position = 'relative';
  parent.style.left = '5%';
  shell.before(parent);
  parent.append(shell);
  await Promise.resolve();
  check(!host() && !group.inert, 'move entire component to offset wrapper');
  parent.style.left = '';
  await frame();
  verify(3);
  await send(() => post('projection'));
  const svg = source[2].firstElementChild;
  svg.setAttribute('tabindex','0');
  await frame();
  check(!host() && !group.inert && group.checkVisibility(), 'interactive SVG preserved');
  svg.removeAttribute('tabindex');
  await frame();
  verify(3);
  await send(() => post('shadow-layout'));
  await send(() => slot.querySelector('#help').click());
  check(await send(() => post('child')) === 'returned', 'owner');
  keys()[2].focus();
  check(host().shadowRoot.activeElement === keys()[2], 'green focus before detach');
  binding.dispose();
  check(root.activeElement === source[1], 'original maximize focus not returned in shadow tree');
  group.addEventListener('click', capture, true);
  const previous = captured.length;
  source[1].click();
  group.removeEventListener('click', capture, true);
  check(captured.length === previous + 1, 'original maximize after detach');
  check(!root.adoptedStyleSheets.length && document.adoptedStyleSheets.length === initialSheets, 'sheet cleanup');
  check(!host() && !group.inert && group.checkVisibility() && source[0].disabled, 'dispose');
  await send(() => post('dispose'));
  post('done');
}
run().catch(e => post(e.stack));
