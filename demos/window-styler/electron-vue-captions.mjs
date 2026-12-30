// Offline compiler for Vue 2 render functions and local renderer styles.
// Inspect syntax only. Keep the original anchors, icon events and Vue state.
const marker = '/* WindowChanger Vue font caption v1 */';
const prop = (o,k) => o?.properties?.find(p=>!p.computed && (p.key?.name ?? p.key?.value)===k)?.value;
const attrs = n=>n?.arguments?.[1];
const classes = n=>(prop(attrs(n),'staticClass')?.value || '').split(/\s+/).filter(Boolean);
const tag = n=>n?.type==='CallExpression' && n.arguments[0]?.value;
const nodes = n=>n?.arguments?.find(a=>a.type==='ArrayExpression')?.elements ?? [];
const click = n=>prop(prop(attrs(n),'on'),'click');
const token = s=>/^[A-Za-z_][\w-]*$/.test(s);
function walk(n,fn) {
    if (!n || typeof n!=='object') return;
    if (n.type==='CallExpression' && typeof tag(n)==='string') fn(n);
    for (const v of Object.values(n)) if (v && typeof v==='object') walk(v,fn);
}
function styles(roots) {
    const table=new Map();
    for (const root of roots) for (const r of root.nodes) if (r.type==='rule') {
        for(const selector of r.selectors){
            const style=table.get(selector) || Object.create(null);
            for(const p of r.nodes) if(p.type==='decl')style[p.prop]=p.value;
            table.set(selector,style);
        }
    }
    const lookup=s=>table.get(s) || {};
    lookup.entries=()=>table.entries();
    return lookup;
}
const drag=s=>s['-webkit-app-region'] || s['app-region'];
const empty=n=>n?.callee?.property?.name==='_v' && n.arguments.length===1 &&
    typeof n.arguments[0].value==='string' && !n.arguments[0].value.trim();
const items=n=>nodes(n).filter(x=>!empty(x));
const dynamic=n=>(prop(attrs(n),'class')?.properties || []).map(p=>p.key?.value || p.key?.name).filter(Boolean);
// Unknown, computed and duplicate keys can mask an additional command.
function fieldsOnly(obj, allowed) {
    if(!obj)return true;
    if(obj.type!=='ObjectExpression')return false;
    const seen=new Set();
    return obj.properties.every(p=>{
        const k=p.key?.name ?? p.key?.value;
        if(p.type!=='Property' || p.kind!=='init' || p.computed || seen.has(k) || !allowed.includes(k))return false;
        seen.add(k); return true;
    });
}
function simpleControl(n,attributes){
    const data=attrs(n);
    return fieldsOnly(data,['staticClass','class','attrs','on']) &&
        fieldsOnly(prop(data,'attrs'),attributes) && fieldsOnly(prop(data,'on'),['click']);
}
function expectedAnchor(a){
    return tag(a)==='a' && simpleControl(a,['href','title','aria-label']) &&
        prop(prop(attrs(a),'attrs'),'href')?.value==='javascript:;' && items(a).length===1;
}
const member=h=>h?.type==='MemberExpression' && !h.computed && h.object?.type==='Identifier';
const closeMethod=h=>member(h) && /^(?:handle|on)?close(?:Window|Dialog|MainWindow|Wnd)?$/i.test(h.property.name);
function glyphCss(sel,color,role,owner=sel) {
    // Some templates bind the click to the anchor, others to its only
    // child. Both must agree before displaying enabled feedback.
    const suffix=sel.slice(owner.length);
    const on=':not([disabled]):not([aria-disabled="true"])';
    const active=owner+on+(suffix ? suffix+on : '');
    const disabled=['[disabled]','[aria-disabled="true"]'].flatMap(attr=>
        suffix ? [owner+attr+suffix,sel+attr] : [sel+attr]).map(s=>s+'::before').join(', ');
    const minus='linear-gradient(#4c3f31,#4c3f31) center/7px 1.5px no-repeat';
    const mark=role==='min' ? minus : minus+',linear-gradient(#4c3f31,#4c3f31) center/1.5px 7px no-repeat';
    return `
${sel} {
  display:flex!important; align-items:center!important; justify-content:center!important;
  flex:none!important; width:20px!important; height:20px!important; box-sizing:border-box!important;
  padding:0!important; margin:0!important; border:0!important; background:transparent!important;
  transition:none!important; -webkit-app-region:no-drag!important;
}
${sel}::after { content:none!important }
${sel}::before {
  content:""!important; display:block!important; flex:none!important; pointer-events:none!important;
  box-sizing:border-box!important; width:12px!important; height:12px!important;
  margin:0!important; padding:0!important; border-radius:50%!important; background:var(--wc-inactive,${color})!important;
  box-shadow:inset 0 0 0 .5px #0002!important;
}
${disabled} { background:#969696!important; filter:none!important; }
${active}:hover::before {
  background:${mark},var(--wc-inactive,${color})!important;
  ${role==='close' ? 'transform:rotate(45deg)!important;' : ''}
}
${active}:hover:active::before { filter:brightness(.72)!important; }`;
}
// A fixed-width rail may precede the header's column. Reuse only
// declared space above its content. The two margins cancel the strip's
// flow width, leaving both the column and its first command in place.
function railInset(css,header,box) {
    const head=css('.'+header);
    if(!/^\d+px$/.test(head.height) || head['padding-left'] || head.padding ||
       head['margin-left'] || head.margin)return '';
    const rules=[...css.entries()].filter(([s])=>s.startsWith('.') && token(s.slice(1)));
    const full=rules.filter(([,s])=>s.display==='flex' && s.height==='100vh' &&
        (!s['flex-direction'] || s['flex-direction']==='row'));
    const possible=[];
    for(const [side,s] of rules) {
        if(!/^\d+px$/.test(s.width) || parseInt(s.width)<68 || s.position!=='relative' ||
           s['box-sizing']!=='border-box' || s['margin-top']!==head['margin-top'])continue;
        const pad=s['padding-top'] || s.padding?.split(/\s+/)[0];
        if(!/^\d+px$/.test(pad) || parseInt(pad)<parseInt(head.height))continue;
        for(const [main,m] of rules) {
            if(m.display!=='flex' || m['flex-direction']!=='column' || m.height!=='100%' ||
               m.width!=='calc(100% - '+s.width+')')continue;
            if(full.length) {
                // Chromium before 88 rejects the entire :is() selector.
                // Repeat the structural guards for every matching root.
                const tail=' > '+side+':first-child + '+main+':last-child > .'+header+':first-child > .'+box+':last-child';
                const selector=full.map(([root])=>root+tail).join(',\n');
                possible.push(`\n${selector} {
  position:relative!important; top:auto!important; right:auto!important;
  bottom:auto!important; left:auto!important; z-index:1;
  margin-left:calc(8px - ${s.width})!important;
  margin-right:calc(${s.width} - 68px)!important;
}`);
            }
        }
    }
    return possible.length===1 ? possible[0] : '';
}
function commandStrip(n,css) {
    const header=classes(n).find(c=>token(c) && css('.'+c).display==='flex' && css('.'+c)['align-items']==='center');
    if(!header || ![...classes(n),...dynamic(n)].some(c=>token(c) && drag(css('.'+c))==='drag'))return;
    const group=items(n).at(-1);
    if(tag(group)!=='div' || !classes(group).some(c=>drag(css('.'+c))==='no-drag'))return;
    const box=classes(group).find(c=>token(c) && css('.'+c).position==='absolute' && css('.'+c).display==='flex');
    const keys=items(group);
    if(!box || keys.length!==3 || !keys.every(expectedAnchor))return;
    const [a,b,c]=keys, [lo,mid,hi]=keys.map(k=>items(k)[0]);
    if(![lo,mid,hi].every(i=>tag(i)==='i' && simpleControl(i,['title']) && !nodes(i).length) ||
        !click(a) || !click(mid) || !click(c) || click(lo) || click(b) || click(hi))return;
    // Decline badge/menu anchors and unrelated toolbars that reuse system glyphs.
    const methods=[click(a),click(mid),click(c)];
    if(methods.some(h=>h.type!=='MemberExpression' || h.computed || !h.object?.name ||
       h.object.name!==methods[0].object.name) ||
       !/^(?:on|handle)?min(?:imi|i)?ze(?:MainWindow|Window|Wnd)?$/i.test(methods[0].property.name) ||
       !/^(?:on|handle|toggle)?maximi[sz]e(?:MainWindow|Window|Wnd)?$/i.test(methods[1].property.name) ||
       !closeMethod(methods[2]))return;
    const prefix=classes(lo).find(x=>token(x) && x.endsWith('-minimize'))?.slice(0,-8);
    if(!prefix || !classes(hi).includes(prefix+'close') || !dynamic(mid).includes(prefix+'maximize') ||
        !dynamic(mid).some(x=>x===prefix+'restore' || x===prefix+'reduce'))return;
    const row='.'+header+' > .'+box+':last-child';
    const target=row+' > a';
    const command=i=>target+':nth-child('+i+')';
    const key=i=>command(i)+' > i:only-child';
    return {kind:'font-strip',header,box,prefix,css:`
${row} {
  position:static!important; order:-1!important; align-self:center!important;
  flex:0 0 auto!important; padding:0!important; margin:0 0 0 8px!important;
  flex-flow:row nowrap!important; direction:ltr!important; justify-content:flex-start!important;
  -webkit-app-region:no-drag!important; gap:0!important;
}
${target} {
  flex:0 0 20px!important; width:20px!important; height:20px!important;
  padding:0!important; margin:0!important; line-height:normal!important;
  background:transparent!important; -webkit-app-region:no-drag!important;
}
${target}:last-child { order:-1!important }
${glyphCss(key(1),'#ffbd2e','min',command(1))}
${glyphCss(key(2),'#28c840','max',command(2))}
${glyphCss(key(3),'#ff5f57','close',command(3))}
${railInset(css,header,box)}`};
}
function dialogSlot(n) {
    const [slot,key,...more]=items(n);
    if(more.length || slot?.callee?.property?.name!=='_t' || slot.arguments[0]?.value!=='header' ||
       !expectedAnchor(key) || !closeMethod(click(key)))return;
    const icon=items(key)[0];
    if(!simpleControl(icon,['type']) || click(icon) || nodes(icon).length ||
       prop(prop(attrs(icon),'attrs'),'type')?.value!=='close')return;
    const header=classes(n).find(c=>token(c) && c.endsWith('__header'));
    if(!header)return;
    const component=header.slice(0,-8), close=component+'__close';
    if(classes(key).includes(close))return {component,header,close};
}
export function vueDialogSlots(tree) {
    const slots=[];
    walk(tree,n=>{if(tag(n)==='div'){const hit=dialogSlot(n);if(hit)slots.push(hit)}});
    return slots.filter(s=>slots.filter(t=>t.component===s.component).length===1);
}
function dialogLayout(kind,component,name,header,close){
    const head='.'+component+'.'+name+' > .'+header;
    const anchor=head+' > a.'+close+':last-child';
    return {kind,header,close,component,name,css:`
${head} {
  display:grid!important; align-items:center!important; direction:ltr!important;
  grid-template-columns:28px minmax(0,1fr) 28px!important;
}
${head} > h2:first-child { grid-column:2; grid-row:1; min-width:0; }
${anchor} {
  position:absolute!important; left:8px!important; right:auto!important;
  top:auto!important; bottom:auto!important; align-self:center!important;
}
${anchor} > * { display:none!important }
${glyphCss(anchor,'#ff5f57','close')}`};
}
// Inline Vue dialogs have no shared header slot. Match the direct parent,
// drag region, close glyph, original handler and (for cancel) footer command.
function inlineDialog(n,css){
    const [head,...rest]=items(n);
    if(tag(head)!=='div' || !rest.length || classes(n).length!==2)return;
    const [component,name]=classes(n);
    if(!token(component) || !token(name) || !component.endsWith('-dialog'))return;
    const header=component+'__header', close=component+'__close';
    const keys=items(head), a=keys.at(-1);
    if(classes(head).length!==1 || classes(head)[0]!==header || !expectedAnchor(a) ||
       classes(a).length!==1 || classes(a)[0]!==close || !member(click(a)) ||
       drag(css('.'+header))!=='drag' || drag(css('body .'+close))!=='no-drag' ||
       css('.'+close).position!=='absolute' || !/^(?:2[0-9]|[3-9][0-9])px$/.test(css('.'+header)['min-height']))return;
    const i=items(a)[0];
    if(tag(i)!=='i' || nodes(i).length || !fieldsOnly(attrs(i),['staticClass']) ||
       classes(i).length!==1 || classes(i)[0]!==component.slice(0,-6)+'icon-close')return;
    if(keys.length===2 && tag(keys[0])==='h2' && closeMethod(click(a)) &&
       classes(rest[0]).includes(component+'__body'))
        return dialogLayout('inline-title',component,name,header,close);
    if(keys.length!==1 || !/^cancel[A-Z]/.test(click(a).property.name))return;
    const footer=rest.at(-1);
    if(tag(footer)!=='div' || !classes(footer).includes(component+'__footer'))return;
    let matching=0, buttons=0;
    walk(footer,b=>{
        if(tag(b)!=='button')return;
        buttons++;
        if(member(click(b)) && click(b).object.name===click(a).object.name &&
           click(b).property.name===click(a).property.name)matching++;
    });
    if(buttons===2 && matching===1)return dialogLayout('inline-cancel',component,name,header,close);
}
export function compileVueCaption(tree,roots,slots=[]) {
    if(roots.some(r=>r.toString().includes(marker)))return [];
    const css=styles(roots), hits=[], calls=[],counts=new Map();
    walk(tree,n=>{
        for(const c of classes(n))counts.set(c,(counts.get(c)||0)+1);
        if(tag(n)==='div'){const hit=commandStrip(n,css) || inlineDialog(n,css);if(hit)hits.push(hit)}
        if(slots.some(s=>s.component===tag(n)))calls.push(n);
    });
    // Do not serialize arbitrary render trees (including BigInt literals).
    const sharedNames=new Set();
    for(const n of calls){
        const custom=prop(prop(attrs(n),'attrs'),'custom-class');
        for(const v of custom?.elements ?? [custom]){
            if(typeof v?.value==='string')for(const part of v.value.split(/\s+/))sharedNames.add(part);
        }
    }
    const results=hits.filter(h=>h.box ? counts.get(h.box)===1 && counts.get(h.header)===1 :
        counts.get(h.name)===1 && !sharedNames.has(h.name));
    for(const {component,header,close} of slots){
        if(slots.filter(t=>t.component===component).length!==1)continue;
        const uses=calls.filter(n=>tag(n)===component);
        const region=drag(css('body .'+close)) || drag(css('.'+close));
        // A fullscreen, headerless slot can lack an explicit no-drag declaration.
        // Require a unique, literal parent and a direct one-command window close.
        const plain=uses.length===1 && !region && (() => {
            const data=attrs(uses[0]), fields=prop(data,'attrs');
            const action=prop(prop(data,'on'),'close');
            const statements=action?.body?.body;
            const cmd=statements?.[0]?.expression;
            return prop(fields,'fullscreen')?.value==='' && prop(fields,'visible')?.value==='' &&
                fieldsOnly(fields,['custom-class','fullscreen','visible']) &&
                fieldsOnly(prop(data,'on'),['close']) && action?.type==='FunctionExpression' &&
                statements?.length===1 && cmd?.type==='CallExpression' && member(cmd.callee) &&
                /^(?:closeWnd|closeWindow)$/.test(cmd.callee.property.name) &&
                cmd.arguments.length<=1 && cmd.arguments.every(a=>typeof a.value==='string') &&
                items(uses[0]).every(n=>tag(n) && prop(attrs(n),'slot')?.value!=='header') &&
                css('.'+header)['min-height']==='30px';
        })();
        if(!uses.length || counts.has(header) || counts.has(close) ||
           drag(css('.'+header))!=='drag' || (!plain && region!=='no-drag') ||
           css('.'+close).position!=='absolute' || !uses.every(n=>{
              const fields=prop(attrs(n),'attrs');
              const custom=prop(fields,'custom-class')?.value;
              return typeof custom==='string' && custom.split(/\s+/).every(token) &&
                 (prop(fields,'before-close') || prop(prop(attrs(n),'on'),'close')) &&
                 !prop(attrs(n),'scopedSlots') &&
                 items(n).every(x=>!prop(attrs(x),'slot') || prop(attrs(x),'slot').value!=='header' || tag(x)==='h2');
           }))continue;
        const names=new Set(uses.map(n=>prop(prop(attrs(n),'attrs'),'custom-class').value.split(/\s+/)[0]));
        for(const name of names){
            results.push(dialogLayout(plain?'fullscreen-close':'dialog-slot',component,name,header,close));
        }
    }
    return results.map(r=>({...r,css:'\n'+marker+r.css+'\n'}));
}
