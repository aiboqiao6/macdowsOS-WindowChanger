// Compile a PostCSS root into ordinary CSS for Chrome 105+.
// The desktop host keeps the real click targets. No DOM observers,
// window metrics, executable names, IPC calls or runtime scripts.
const marker = '/* WindowChanger native icon row v1 */';
const simple = /^\.[A-Za-z_][\w-]*$/;
const px = /^\d+(?:\.\d+)?px$/;
const single = list => list.length === 1 ? list[0] : null;
const row = s => s.display === 'flex' && s['align-items'] === 'center' &&
    (!s['flex-direction'] || s['flex-direction'] === 'row');
const region = s => s['-webkit-app-region'] || s['app-region'];

function rules(root) {
    const byPath = new Map();
    // Consider only top-level rules. A layout that exists solely at a
    // particular breakpoint requires a separate contract.
    for (const rule of root.nodes) {
        if (rule.type !== 'rule') continue;
        for (const selector of rule.selectors) {
            const path = selector.trim().split(/\s+/);
            if (path.length > 4 || !path.every(token => simple.test(token))) continue;
            const key = path.join(' ');
            const value = byPath.get(key) || {path, css:Object.create(null)};
            for (const d of rule.nodes) if (d.type === 'decl') value.css[d.prop] = d.value;
            byPath.set(key,value);
        }
    }
    return [...byPath.values()];
}
function children(all, parent) {
    return all.filter(x => x.path.length === parent.path.length + 1 &&
        parent.path.every((c,i) => c === x.path[i]));
}
function lamps(group, key, count) {
    const item = group+' > '+key;
    // Decorate the existing disk only. A pressed button loses its mark
    // immediately when the pointer leaves its original command cell.
    const line = 'linear-gradient(#4c3f31,#4c3f31) center/7px 1.5px no-repeat';
    const plus = line+',linear-gradient(#4c3f31,#4c3f31) center/1.5px 7px no-repeat';
    const active = item+':not([disabled]):not([aria-disabled="true"])';
    return `
${group} {
  display:flex!important; flex-flow:row nowrap!important; align-items:center!important;
  direction:ltr!important; justify-content:start!important; gap:0!important;
  width:max-content!important; min-width:max-content!important; flex:none!important;
  -webkit-app-region:no-drag!important;
}
${item} {
  display:flex; justify-content:center!important; align-items:center!important;
  box-sizing:border-box!important; width:20px!important; min-width:20px!important;
  height:20px!important; flex:none!important; margin:0!important; padding:0!important;
  background:transparent!important; border:0!important; transition:none!important;
  -webkit-app-region:no-drag!important; --wc-asset-color:#ffbd2e;
}
${item}:last-child { order:-1!important; --wc-asset-color:#ff5f57; }
${count===3 ? item+':nth-child(2) { --wc-asset-color:#28c840; }' : ''}
${item}:is([disabled],[aria-disabled="true"]) { --wc-asset-color:#969696!important; --wc-inactive:#969696!important; }
${item} > :is(img,svg) { display:none!important; }
${item}::before {
  content:""; display:block; width:12px; height:12px; flex:none;
  background:var(--wc-inactive,var(--wc-asset-color)); border-radius:50%;
  box-shadow:inset 0 0 0 .5px #0002; pointer-events:none;
}
${active}:first-child:hover::before { background:${line},var(--wc-inactive,var(--wc-asset-color)); }
${count===3 ? active+':nth-child(2):hover::before { background:'+plus+',var(--wc-inactive,var(--wc-asset-color)); }' : ''}
${active}:last-child:hover::before { background:${plus},var(--wc-inactive,var(--wc-asset-color)); transform:rotate(45deg); }
${active}:hover:active::before { filter:brightness(.72); }
${item}:focus-visible { outline:2px solid Highlight; outline-offset:-2px; }
`;
}

function symbolStrip(all, root) {
    const panels = children(all,root);
    const tabs = single(panels.filter(a => row(a.css) && a.css.flex === '1'));
    const box = single(panels.filter(a => a.css.display === 'flex' && px.test(a.css.width) &&
        !region(a.css) && !a.css.position));
    if (!tabs || !box || box === tabs) return;
    const button = single(children(all,box).filter(a => row(a.css) && region(a.css)==='no-drag' &&
        a.css.cursor==='pointer' && a.css.width===a.css.height && px.test(a.css.width)));
    if (!button) return;
    const key=button.path.at(-1), strip=box.path.at(-1), parent=root.path[0];
    const mark = (slot,role) => ':has(> '+tabs.path.at(-1)+' + '+strip+':last-child > '+key+slot+
        ' > svg:only-child > use:only-child'+role+')';
    const bar=parent+
        mark(':first-child:nth-last-child(3)',':is([*|href*="_minimum_"],[*|href*="_minimize_"])')+
        mark(':nth-child(2)',':is([*|href*="_maximum_"],[*|href*="_maximize_"],[*|href*="_window_"],[*|href*="_restore_"])')+
        mark(':last-child','[*|href*="_close_"]');
    const group = bar+' > '+strip+':last-child';
    return {layout:'flex-symbols', parent, css:`
${bar} { padding-left:8px!important; }
${bar} > ${tabs.path.at(-1)} { min-width:0; }
${group} { order:-1!important; margin-right:12px!important; }
`+lamps(group,key,3)};
}

function splitHeader(all,root) {
    const panels=children(all,root);
    const left=single(panels.filter(a => a.css.position==='relative' && a.css.flex==='0 0 auto' &&
        /^\d+(?:\.\d+)?%$/.test(a.css.width) && a.css['flex-direction']==='column'));
    const right=single(panels.filter(a => a.css.position==='relative' && a.css.flex==='1 1 auto' &&
        a.css['flex-direction']==='column'));
    const box=single(panels.filter(a => row(a.css) && a.css.position==='absolute' &&
        px.test(a.css.right) && region(a.css)==='no-drag'));
    if (!left || !right || !box) return;
    const content=children(all,right);
    const drag=single(content.filter(a=>region(a.css)==='drag' && px.test(a.css.height)));
    const body=single(content.filter(a=>a.css.flex==='1' && a.css.width==='100%'));
    if (!drag || !body) return;
    const l=left.path.at(-1),r=right.path.at(-1),d=drag.path.at(-1),b=body.path.at(-1);
    const glyphs=box.path.at(-1);
    const path=' > '+r+':nth-child(2) > '+d+':first-child > '+glyphs+':only-child';
    const parent=root.path[0];
    const match=parent+':has(> '+l+':first-child + '+r+':nth-child(2) > '+d+':first-child + '+b+':last-child)'+
        ':has('+path+' > div:first-child:nth-last-child(2) > img:only-child[src*="/minimize."])'+
        ':has('+path+' > div:last-child > img:only-child:is([src*="/close-icon."],[src*="/close."]))';
    const side=match+' > '+r;
    const group=match+path;
    // Use the authored panel ratio, title strut and body padding, retaining
    // the lower panel edge as the containing block for the footer.
    return {layout:'split-images', parent, css:`
${match} {
  display:grid!important; grid-template-columns:${left.css.width} minmax(0,1fr);
  grid-template-rows:auto minmax(0,1fr); align-items:stretch!important;
}
${match} > ${l} { grid-column:1; grid-row:1 / -1; width:auto!important; min-width:0; }
${side}, ${side} > ${d} { display:contents!important; }
${side} > ${d}::after {
  content:""; grid-column:2; grid-row:1; height:inherit; -webkit-app-region:drag;
}
${side} > ${b} {
  grid-column:2; grid-row:2; position:relative; min-width:0; min-height:0;
  overflow:hidden; z-index:1; box-sizing:border-box;
}
${group} {
  position:static!important; grid-column:1; grid-row:1;
  justify-self:start; align-self:start; margin:4px 16px 4px 8px!important; z-index:3!important;
}
`+lamps(group,'div',2)};
}

export function compileIconRows(root) {
    if (root.nodes.some(node=>node.type==='comment' && node.text.trim()==='WindowChanger native icon row v1'))
        return [];
    const all=rules(root), output=[];
    for (const candidate of all) {
        if (candidate.path.length!==1 || !row(candidate.css)) continue;
        const c=candidate.css;
        const rule=region(c)==='drag' ? symbolStrip(all,candidate) :
            c.position==='relative' && c.overflow==='hidden' && c.width==='100%' ? splitHeader(all,candidate) : null;
        if (rule) output.push(rule);
    }
    return output;
}
export function appendIconRows(root) {
    const rows=compileIconRows(root);
    if (!rows.length) return '';
    return '\n'+marker+'\n'+rows.map(x=>x.css).join('\n');
}
