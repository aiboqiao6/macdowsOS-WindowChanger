// Trusted Vue 2 renderer integration. The host names the window commands in
// its own render tree; no global mixin, mutation loop or DOM text matching.
const mounted = new WeakMap();
const names = ['close','minimize','maximizeRestore'];
const labels = ['关闭','最小化','最大化或还原'];
const colors = ['#ff5f57','#ffbd2e','#28c840'];
const stop = event => event.stopPropagation();
const elements = node => (node && node.children || []).filter(child=>child.tag);
// Vue merges dynamic style arrays left to right. Preserve every property
// when adding a title style and use the same precedence for visibility.
function visible(node) {
  if (!node || node.componentOptions) return false;
  const data=node.data || {}, attrs=data.attrs || {};
  if (attrs.hidden!=null && attrs.hidden!==false ||
      data.directives && data.directives.some(d=>d.name==='show' && !d.value)) return false;
  const rules=[data.staticStyle].concat(data.style || []);
  const css=Object.assign({},...rules);
  return css.display!=='none' && css.visibility!=='hidden' && css.visibility!=='collapse' &&
    String(css.opacity)!=='0';
}
function style(node,patch) {
  const current=node.data && node.data.style;
  node.data=Object.assign({},node.data,{style:[].concat(current || [],patch)});
}
function handler(node) {
  const on = node && node.data && node.data.on;
  return on && typeof on.click === 'function' && on.click;
}
function disabled(node) {
  const attrs = node && node.data && node.data.attrs;
  return !!attrs && (attrs.disabled != null && attrs.disabled !== false ||
    String(attrs['aria-disabled']) === 'true');
}
// Vue 2.5 leaves listeners on removed DOM nodes. Diff a disabled version
// of the original in place so even a cached element loses its click handler.
function retire(node) {
  style(node,{display:'none',pointerEvents:'none'});
  const attrs=Object.assign({},node.data.attrs,{hidden:true,tabindex:'-1','aria-hidden':'true','aria-disabled':'true'});
  delete attrs.href;
  if (node.tag==='button') attrs.disabled=true;
  node.data.attrs=attrs;
  node.data.on={};
  // v-show runs after the style patch. A host showing a previously
  // hidden command must not make its retired element visible again.
  if (node.data.directives) node.data.directives=node.data.directives.map(d=>
    d.name==='show' ? Object.assign({},d,{value:false}) : d);
}
function lamps(h, host, refs, commands, css) {
  const token = host.generation;
  return h('div',{key:'window-changer-strip',attrs:{'data-window-changer-vue':'',dir:'ltr'},
    style:Object.assign({display:'flex',flex:'none',alignItems:'center',direction:'ltr',
      WebkitAppRegion:'no-drag'},css),
    on:{dblclick:stop,pointerdown:stop,pointermove:stop,pointerup:stop}},commands.map(command=>{
    const {role,node,call,link}=command;
    const inactive = !!(refs.disabled || refs.retracted || disabled(node) || disabled(link));
    const title = link && link.data && link.data.attrs && link.data.attrs.title ||
      node.data && node.data.attrs && node.data.attrs.title || labels[role];
    return h('button',{key:names[role],attrs:{type:'button','data-role':role,title,'aria-label':title,disabled:inactive},
      style:{display:'flex',justifyContent:'center',alignItems:'center',flex:'none',background:'transparent',
        width:'20px',height:'20px',border:'0',margin:'0',padding:'0',WebkitAppRegion:'no-drag'},
      on:{click(event) {
        stop(event);
        const pressed=host.press;
        host.press=null;
        if (inactive || host.generation!==token || !host.active || !event.currentTarget.isConnected ||
            (event.detail && pressed!==command)) return;
        call.call(host.vm,event);
      },pointerdown(event) {
        stop(event);
        if (!inactive && event.isPrimary && event.button===0) host.press=command;
      },pointercancel(){host.press=null;}}},
      [h('span',{style:{display:'block',pointerEvents:'none',width:'12px',height:'12px',
        borderRadius:'50%',backgroundColor:inactive?'#969696':colors[role]}})]);
  }));
}

// The dialog already has symmetrical content gutters and a full-width root.
// Chromium 83 has Grid, but lacks subgrid and :has(). Repeat the original
// tracks on the outer row, keeping the body and heading in the same column.
function mountDialog(h, root, host, refs) {
  const {slot,header,heading,close} = refs;
  if (!visible(slot) || !visible(header) || !visible(close) || !handler(close) ||
      !['a','button'].includes(close.tag) || !['header','div'].includes(header.tag) ||
      slot.tag!=='div' || (root!==slot && (!visible(root) || elements(root)[0]!==slot)) ||
      (heading && (!visible(heading) || heading.tag!=='h2'))) return;
  const rows=elements(slot), items=elements(header);
  if (rows.length<2 || rows.length>3 || rows[0]!==header || items.length!==(heading?2:1) ||
      items[items.length-1]!==close || heading && items[0]!==heading ||
      [slot,header,heading].some(n=>n && (n.elm || n.isStatic))) return;
  const gutter=refs.gutter || '--dialog-padding-x';
  if (!/^--[A-Za-z][\w-]*$/.test(gutter)) return;
  const track='var('+gutter+')';
  const grid={display:'grid',gridTemplateColumns:track+' minmax(0,1fr) '+track};
  const strip=lamps(h,host,refs,[{role:0,node:close,call:handler(close)}],
    {gridRow:'1',gridColumn:refs.rtl?'3':'1',justifySelf:'left',alignSelf:'center',
      paddingLeft:'clamp(0px,calc('+track+' - 20px),8px)'});
  style(slot,Object.assign({paddingLeft:'0',paddingRight:'0',alignContent:'start'},grid));
  style(header,Object.assign({gridColumn:'1 / -1'},grid));
  if (heading) style(heading,{gridArea:'1 / 2'});
  slot.data.attrs=Object.assign({},slot.data.attrs,{'data-window-changer-vue-dialog':''});
  retire(close);
  header.children=[strip,...header.children];
}

// Native Vue 2 floating headers sometimes put handlers on the icon,
// with the parent anchor providing the tooltip and focus target. Keep all
// business tools mounted, including pin and context controls.
function mountFloating(h, root, host, refs) {
  const {header,heading,group,close}=refs;
  if (!refs.popup || !close || !visible(root) || elements(root)[0]!==header ||
      !visible(header) || !visible(heading) || !visible(group) ||
      heading.tag!=='h1' || !['div','header'].includes(header.tag) ||
      header.elm || header.isStatic || group.elm || group.isStatic) return;
  const parts=elements(header);
  if (parts.length!==2 || parts[0]!==heading || parts[1]!==group) return;
  const commands=[], tools=elements(group);
  for (let role=0;role<names.length;++role) {
    const node=refs[names[role]];
    if (!node) continue;
    const call=handler(node);
    if (!call || node.elm || node.isStatic || node.componentOptions) return;
    const direct=tools.includes(node);
    const link=direct ? node : tools.find(tool=>elements(tool).length===1 && elements(tool)[0]===node);
    if (!link || link.elm || link.isStatic || link.componentOptions ||
        commands.some(command=>command.link===link)) return;
    const attrs=link.data && link.data.attrs || {};
    if (link.tag==='a') {
      if (attrs.target || attrs.download!=null || attrs.ping || !/^(?:#|javascript:;)?$/.test(attrs.href||'')) return;
    } else if (link.tag!=='button' || attrs.type!=='button' || attrs.form!=null) return;
    if (direct) {
      const icons=elements(node);
      if (icons.length>1 || icons.some(icon=>!['i','span'].includes(icon.tag) || icon.componentOptions ||
          elements(icon).length || icon.data && (icon.data.on || icon.data.nativeOn))) return;
    } else if (!['i','span'].includes(node.tag) || elements(node).length || handler(link)) return;
    commands.push({role,node,link,call});
  }
  const active=commands.filter(c=>visible(c.node) && visible(c.link));
  const strip=active.length && lamps(h,host,refs,active,{alignSelf:'stretch',paddingLeft:'8px',paddingRight:'4px',
    order:refs.rtl?99999:-99999});
  for (const command of commands) {
    if (command.link!==command.node) retire(command.link);
    retire(command.node);
  }
  if (!active.length) return;
  style(header,{paddingLeft:'0'});
  style(heading,{minWidth:'0',flex:'1 1 auto'});
  header.children=[strip,...header.children];
}

// Call on the component instance before its first mount, or on a mounted
// component. resolve returns direct VNodes, never DOM nodes or selectors.
export function installVueTitle(vm,resolve) {
  if (!vm || vm._isDestroyed || !vm.$options || typeof vm.$options.render!=='function' ||
      typeof resolve!=='function' || mounted.has(vm)) throw Error('Expected an unbound Vue 2 title owner');
  const render=vm.$options.render;
  // Body VNodes may be cached by Vue's static render functions. A scoped
  // rule leaves all their listeners, refs, cached data and keys untouched.
  const sheet=document.createElement('style');
  sheet.textContent='[data-window-changer-vue-dialog]>:not(:first-child){grid-column:2}';
  const target='[data-window-changer-vue]>button:enabled';
  sheet.textContent+=target+':hover>span,'+target+':active>span{background-image:linear-gradient(#4c3f31,#4c3f31),linear-gradient(#4c3f31,#4c3f31);       background-position:center; background-size:7px 1.4px,var(--wc-cross,1.4px 7px); background-repeat:no-repeat;}' +
    target+'[data-role="1"]{--wc-cross:0 0}' +
    target+'[data-role="0"]>span{transform:rotate(45deg)}'+target+':active>span{filter:brightness(.77)}';
  document.head.appendChild(sheet);
  const base=sheet.textContent;
  function activation() {
    sheet.textContent=base+(document.hasFocus()?'':target+'>span{background-color:#b5b5b5!important}');
  }
  activation();
  window.addEventListener('focus',activation);
  const host={vm,active:true,generation:0,press:null};
  function wrapped(h) {
    const root=render.call(this,h);
    ++host.generation;
    host.press=null;
    if (!host.active || !root || root.isStatic || root.elm) return root;
    const refs=resolve.call(vm,root);
    if (refs && refs.kind==='dialog') mountDialog(h,root,host,refs);
    else if (refs && refs.kind==='floating') mountFloating(h,root,host,refs);
    return root;
  }
  function cancel() {host.press=null; activation();}
  function dispose() {
    if (!host.active) return;
    host.active=false;
    cancel();
    window.removeEventListener('blur',cancel);
    window.removeEventListener('focus',activation);
    vm.$off('hook:beforeDestroy',dispose);
    if (vm.$options.render===wrapped) vm.$options.render=render;
    mounted.delete(vm);
    vm.$nextTick(()=>sheet.remove());
    if (!vm._isDestroyed && !vm._isBeingDestroyed) vm.$forceUpdate();
  }
  mounted.set(vm,host);
  vm.$options.render=wrapped;
  vm.$on('hook:beforeDestroy',dispose);
  window.addEventListener('blur',cancel);
  if (vm._isMounted) vm.$forceUpdate();
  return {dispose,refresh(){if(host.active) vm.$forceUpdate();}};
}
