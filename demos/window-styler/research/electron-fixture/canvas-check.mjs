import {installCanvasTitleLayout} from '../../dom-title-layout.mjs';
const role = new URLSearchParams(location.search).get('role');
const slot = document.querySelector('header');
let tools;
let canvas = slot.firstElementChild, resumeCount = 0, request, paused = false, disabled = false;
const checks = [];
function check(value, name) {
  if (!value) throw Error(name);
  checks.push(name);
}
const close = () => { request = fixture.command('close'); };
const toggle = () => { request = fixture.command('toggle'); };
const minimize = () => { request = fixture.command('minimize'); };
const keys = () => [...slot.querySelector('window-changer-lights').shadowRoot.children];
async function press(i, expected) {
  request = null;
  keys()[i].click();
  check(await request === expected, expected);
}
async function test() {
  const {refresh,dispose} = installCanvasTitleLayout(slot, {
    resolve: node => node === canvas && {exclusive:true, tools, title:'Document', close,
      disabled:{close:disabled}, ...(role === 'main' ? {minimize, maximizeRestore:toggle} : {})},
    suspend: node => {
      if (paused || node !== canvas) throw Error('handoff');
      paused = true;
      return () => { paused = false; ++resumeCount; };
    }
  });
  check(paused && !canvas.isConnected && keys().length === (role === 'main' ? 3 : 1), 'exclusive canvas');
  for (const dir of ['ltr','rtl']) {
    document.documentElement.dir = dir;
    await Promise.resolve();
    const [red, yellow] = keys();
    check(red.getBoundingClientRect().left === 8 && (!yellow ||
      yellow.getBoundingClientRect().left === 8 + red.offsetWidth), dir + ' left edge');
  }
  const skin=document.head.appendChild(document.createElement('style'));
  const initialRed=keys()[0];
  for (const height of [10, 17, 36]) {
    slot.style.height=height+'px';
    refresh();
    const rect=initialRed.getBoundingClientRect();
    const face=getComputedStyle(initialRed,'::before');
    check(initialRed===keys()[0] && rect.height===Math.min(height,20) &&
          parseFloat(face.height)===Math.min(height,12) && face.width===face.height &&
          rect.top>=slot.getBoundingClientRect().top && rect.bottom<=slot.getBoundingClientRect().bottom,
          'fit compact caption '+height);
  }
  slot.style.height='';
  for (const dir of ['rtl','ltr']) {
    document.documentElement.dir=dir;
    skin.textContent='header {display:grid;grid-template-columns:1fr 2fr 1fr;grid-template-rows:100%} canvas {grid-column:1/-1}';
    await Promise.resolve();
    check(paused && keys()[0]===initialRed && initialRed.getBoundingClientRect().left===8 &&
          slot.firstElementChild.offsetWidth===slot.clientWidth,'sole grid spans all columns '+dir);
  }
  document.documentElement.dir='rtl';
  skin.remove();
  await Promise.resolve();
  check(paused && initialRed===keys()[0] && resumeCount===0,'grid to block without releasing canvas');
  const old = keys()[0];
  disabled = true;
  refresh();
  old.click();
  check(!request && old.disabled, 'blocked');
  disabled = false;
  refresh();
  const replacement = canvas.cloneNode(false);
  canvas = replacement;
  slot.replaceChildren(replacement);
  old.click();
  await Promise.resolve();
  check(!request && paused && resumeCount === 1 && old !== keys()[0], 'rebuild');
  tools=document.createElement('nav');
  const pin=tools.appendChild(document.createElement('button'));
  pin.textContent='Pin';
  let pinned=false;
  pin.onclick=()=>pinned=!pinned;
  const input=tools.appendChild(document.createElement('input'));
  input.value='Business';
  slot.style.display='flex';
  slot.prepend(tools);
  input.focus();
  input.setSelectionRange(1,5);
  await Promise.resolve();
  const retained=()=>paused && slot.firstElementChild===tools && tools.firstElementChild===pin &&
    document.activeElement===input && input.selectionStart===1 && input.selectionEnd===5 &&
    keys()[0].getBoundingClientRect().left===8 &&
    pin.getBoundingClientRect().left>=keys().at(-1).getBoundingClientRect().right;
  check(retained(),'original toolbar, selection and RTL');
  const lamp=keys()[0];
  const theme=document.head.appendChild(document.createElement('style'));
  theme.textContent='header {flex-direction:row-reverse}';
  await Promise.resolve();
  check(retained() && keys()[0]===lamp,'same width reverse skin');
  document.documentElement.dir='ltr';
  await Promise.resolve();
  check(retained() && keys()[0]===lamp,'reverse LTR');
  pin.click();
  check(pinned && !request,'original pin action');
  theme.textContent='header {flex-direction:column}';
  await Promise.resolve();
  check(!paused && slot.lastElementChild===canvas && slot.firstElementChild===tools,'unrecognized column handoff');
  theme.remove();
  await Promise.resolve();
  check(retained() && lamp!==keys()[0],'resume after skin');
  const gridRed=keys()[0];
  slot.style.display='grid';
  theme.textContent='header {display:grid;grid-template-columns:minmax(0,1fr) auto;grid-template-rows:100%}';
  document.head.append(theme);
  await Promise.resolve();
  check(getComputedStyle(slot).display==='grid' && retained() && keys()[0]===gridRed,'grid with automatic business column');
  document.documentElement.dir='rtl';
  theme.textContent='header {display:grid;grid-template-columns:auto minmax(0,1fr);grid-template-rows:100%} nav {grid-column:1}';
  await Promise.resolve();
  check(getComputedStyle(slot).display==='grid' && retained() && keys()[0]===gridRed,'mirrored grid with explicit business column');
  const settle=()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
  pin.style.width='110vw';
  await settle();
  check(!paused && canvas.isConnected && slot.firstElementChild===tools,'wide toolbar fallback');
  pin.style.width='';
  await settle();
  check(retained() && keys()[0]!==gridRed,'nested label resize recovery');
  slot.style.display='flex';
  theme.remove();
  await Promise.resolve();
  check(retained(),'grid to flex');
  const retainedRed=keys()[0];
  const replacementTools=tools.cloneNode(true);
  tools.replaceWith(replacementTools);
  tools=replacementTools;
  await Promise.resolve();
  check(paused && retainedRed===keys()[0] && resumeCount===3 && keys()[0].getBoundingClientRect().left===8 && slot.firstElementChild===tools,'toolbar replacement');
  const leftTools=tools, rightTools=document.createElement('nav');
  const search=leftTools.querySelector('input'), help=rightTools.appendChild(document.createElement('button'));
  let helped=0;
  help.textContent='Help';
  help.onclick=()=>++helped;
  search.focus();
  search.setSelectionRange(2,4);
  tools=[leftTools,rightTools];
  slot.append(rightTools);
  const splitIntact=()=>{
    const row=slot.children[1], drag=row.lastElementChild;
    const [left,right]=[leftTools,rightTools].map(node=>node.getBoundingClientRect())
      .sort((a,b)=>a.left-b.left);
    const surface=drag.getBoundingClientRect();
    return paused && keys()[0]===retainedRed && keys()[0].getBoundingClientRect().left===8 &&
      keys().at(-1).getBoundingClientRect().right<=left.left && left.right<=surface.left+.01 &&
      surface.width>0 && surface.right<=right.left+.01 && slot.firstElementChild===leftTools &&
      slot.lastElementChild===rightTools && document.activeElement===search &&
      search.selectionStart===2 && search.selectionEnd===4 && drag.hasAttribute('data-tauri-drag-region');
  };
  for(const dir of ['ltr','rtl']) for(const flow of ['row','row-reverse']) {
    document.documentElement.dir=dir;
    slot.style.flexDirection=flow;
    await Promise.resolve();
    check(splitIntact(),'split tools '+dir+' '+flow);
  }
  slot.style.display='grid';
  slot.style.gridTemplateRows='100%';
  for(const dir of ['ltr','rtl']) {
    document.documentElement.dir=dir;
    slot.style.gridTemplateColumns=dir==='ltr'?'minmax(0,1fr) auto auto':'auto auto minmax(0,1fr)';
    leftTools.style.gridColumn=dir==='ltr'?'2':'auto';
    rightTools.style.gridColumn=dir==='ltr'?'3':'auto';
    await Promise.resolve();
    const bounds=slot.children[1].getBoundingClientRect();
    const firstTool=Math.min(...tools.map(bar=>bar.getBoundingClientRect().left));
    check(paused && retainedRed===keys()[0] && retainedRed.getBoundingClientRect().left===8 &&
          getComputedStyle(slot).display==='grid' && bounds.right<=firstTool+.01 &&
          document.activeElement===search && search.selectionStart===2 && search.selectionEnd===4,
          'three grid tracks '+dir);
  }
  slot.style.display='flex';
  slot.style.gridTemplateColumns=slot.style.gridTemplateRows='';
  await Promise.resolve();
  check(splitIntact(),'three tracks back to split flex');
  help.click();
  check(helped===1 && !request && splitIntact(),'both toolbars remain interactive');
  tools.reverse();
  retainedRed.click();
  tools.reverse();
  check(!request,'changed toolbar declaration blocks stale command');
  const swapped=rightTools.cloneNode(true);
  rightTools.replaceWith(swapped);
  tools[1]=swapped;
  await Promise.resolve();
  check(paused && keys()[0]===retainedRed && resumeCount===3 && document.activeElement===search,
        'in-place toolbar update');
  swapped.remove();
  tools=leftTools;
  await Promise.resolve();
  check(paused && keys()[0]===retainedRed && keys()[0].getBoundingClientRect().left===8,
        'return to one toolbar');
  document.body.style.translate='12px';
  await Promise.resolve();
  retainedRed.click();
  check(!request && !paused && canvas.isConnected,'translated ancestry hands back canvas');
  document.body.style.translate='';
  await Promise.resolve();
  check(paused && keys()[0]!==retainedRed && keys()[0].getBoundingClientRect().left===8,
        'full width recovery after translated skin');
  const motion=document.head.appendChild(document.createElement('style'));
  const end=new Promise(resolve=>slot.addEventListener('animationend',resolve,{once:true}));
  motion.textContent='@keyframes revealTitle {from {translate:12px} to {translate:none}} header { animation: revealTitle 100ms linear }';
  await Promise.resolve();
  check(!paused && canvas.isConnected,'moving title returns canvas');
  await end;
  check(paused && keys()[0].getBoundingClientRect().left===8,'recover on animation end without mutation');
  motion.remove();
  await Promise.resolve();
  const moved=document.createElement('section');
  moved.style.translate='12px';
  slot.before(moved);
  const retired=keys()[0];
  moved.append(slot);
  retired.click();
  await Promise.resolve();
  check(!paused && !request && canvas.isConnected,'same-size reparent cancels stale command');
  moved.before(slot);
  moved.remove();
  await Promise.resolve();
  check(paused && keys()[0]!==retired && keys()[0].getBoundingClientRect().left===8,'restore after reparent');
  const modal = document.body.appendChild(document.createElement('dialog'));
  modal.showModal();
  keys()[0].click();
  modal.close();
  check(!request, 'modal');
  if (role === 'main') {
    await press(2, 'maximize');
    await press(2, 'unmaximize');
    await press(1, 'minimize');
  }
  await press(0, 'close');
  const button = document.querySelector('body > button');
  let clicked = false;
  button.onclick = () => clicked = true;
  button.click();
  check(clicked, 'client');
  dispose();
  check(!paused && resumeCount === 7 && tools === slot.firstElementChild && canvas === slot.lastElementChild && canvas.isConnected, 'restore');
  tools.remove();

  // The host can project an entire title tree into a new equal-size slot.
  const wrapper=document.createElement('article');
  const shell=document.createElement('section');
  const root=shell.attachShadow({mode:'open',slotAssignment:'manual'});
  const css=root.appendChild(document.createElement('style'));
  const normal=root.appendChild(document.createElement('slot'));
  const offset=root.appendChild(document.createElement('aside'));
  const shifted=offset.appendChild(document.createElement('slot'));
  offset.style.translate='12px';
  slot.before(shell);
  shell.append(wrapper);
  wrapper.append(slot);
  normal.assign(wrapper);
  request=null;
  let held=false, resumed=0, visits=0;
  const projected=installCanvasTitleLayout(slot,{
    resolve:()=>{ ++visits; return {exclusive:true,close}; },
    suspend:()=>{held=true; return ()=>{held=false; ++resumed;};}
  });
  await settle();
  const beforeProjection=keys()[0];
  check(held && beforeProjection.getBoundingClientRect().left===8,'projected title at left edge');
  const initialVisits=visits;
  const unrelated=shell.appendChild(document.createElement('div'));
  unrelated.remove();
  await Promise.resolve();
  check(visits===initialVisits,'skip sibling churn');
  shifted.assign(wrapper);
  await Promise.resolve();
  check(!held && canvas.isConnected && resumed===1,'manual projection releases shifted title');
  beforeProjection.click();
  check(!request,'retired projected light');
  normal.assign(wrapper);
  await Promise.resolve();
  check(held && keys()[0]!==beforeProjection && keys()[0].getBoundingClientRect().left===8,
        'manual projection restores leading title');
  css.textContent=':host { translate:12px }';
  await Promise.resolve();
  check(!held && canvas.isConnected,'shadow stylesheet moves title');
  css.textContent='';
  await Promise.resolve();
  check(held && keys()[0].getBoundingClientRect().left===8,'shadow stylesheet restores title');
  normal.assign();
  await settle();
  check(!held && canvas.isConnected,'projection withheld');
  normal.assign(wrapper);
  await settle();
  check(held && keys()[0].getBoundingClientRect().left===8,'projection resumed');
  projected.dispose();
  const lastVisits=visits;
  shifted.assign(wrapper);
  css.textContent=':host { opacity:.9 }';
  await Promise.resolve();
  check(!held && visits===lastVisits && resumed===4 && canvas.isConnected,'dispose projection listeners');
  shell.before(slot);
  shell.remove();

  canvas.append(document.createElement('button'));
  const mixed = installCanvasTitleLayout(slot, {resolve:() => ({exclusive:true,close}),suspend:()=>{throw Error('mixed');}});
  check(canvas.isConnected && !paused, 'mixed content untouched');
  mixed.dispose();
}
test().then(()=>fixture.report({checks}),error=>fixture.report({checks,error:String(error.stack)}));
