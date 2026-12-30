// Read only public web assets in Tauri's EmbeddedAssets table. Never run
// the program or execute its scripts. Only derived layout facts are saved.
import {openSync, readSync, closeSync, readFileSync, writeFileSync} from 'node:fs';
import {brotliDecompressSync} from 'node:zlib';
import {createHash} from 'node:crypto';
import {basename} from 'node:path';

function readSection(file) {
  const fd = openSync(file, 'r');
  const read = (at,size) => {
    const bytes = Buffer.alloc(size);
    if (readSync(fd, bytes, 0, size, at) !== size) throw Error('Truncated image');
    return bytes;
  };
  try {
    const fileHeader = read(0, 64);
    const pe = fileHeader.readUInt32LE(60);
    const header = read(pe, 24);
    const size = header.readUInt16LE(20), count = header.readUInt16LE(6);
    if (fileHeader.readUInt16LE() !== 0x5a4d || header.readUInt32LE() !== 0x4550 ||
        count > 96 || size < 64) throw Error('Unsupported file format');
    const optional = read(pe+24, size);
    if (optional.readUInt16LE() !== 0x20b) throw Error('Expected PE32+ web host');
    const start = Number(optional.readBigUInt64LE(24));
    const sections = read(pe+24+size, count*40);
    for (let i=0; i<sections.length; i+=40) {
      if (sections.toString('ascii',i,i+8).replace(/\0+$/,'') !== '.rdata') continue;
      const length = sections.readUInt32LE(i+16);
      if (length > 192*1024**2) throw Error('Large resource section');
      return {base:start+sections.readUInt32LE(i+12), bytes:read(sections.readUInt32LE(i+20),length)};
    }
    throw Error('No read-only resource data');
  } finally { closeSync(fd); }
}
const digest = bytes => createHash('sha256').update(bytes).digest('hex');
function* assets(file) {
  const {base,bytes} = readSection(file);
  // 64-bit Rust (&str, &[u8]) entries for bundled frontend files.
  const end = base + bytes.length;
  const seen = new Set();
  const take = i => Number(bytes.readBigUInt64LE(i));
  let total = 0;
  for (let i=0; i+32<=bytes.length; i+=8) {
    if (bytes.readUInt32LE(i+12)) continue;
    const n = bytes.readUInt32LE(i+8);
    if (n < 4 || n > 200) continue;
    const key = take(i);
    if (key < base || key+n > end || bytes[key-base] !== 47) continue;
    const name = bytes.toString('utf8',key-base,key-base+n);
    if (!/^\/(?:assets\/[\w.\/-]+\.(?:js|css)|[\w.-]+\.html)$/.test(name) ||
        name.includes('..') || seen.has(name)) continue;
    const at = take(i+16), length = take(i+24);
    if (at < base || at+length > end || !length || length > 12*1024**2) continue;
    const packed = bytes.subarray(at-base,at-base+length);
    let content;
    try { content=brotliDecompressSync(packed, {maxOutputLength:24*1024**2}); }
    catch { continue; }
    if ((total += content.length) > 80*1024**2) throw Error('Large web bundle');
    seen.add(name);
    yield {name, data:content.toString('utf8'), sha256:digest(content)};
  }
}
const files = JSON.parse(readFileSync(process.argv[2],'utf8').replace(/^\uFEFF/,'')).records
  .filter(record => record.hints?.includes('Tauri')).map(record => record.path);

// Count only direct API calls in the same UI asset as a drag declaration.
// Library methods and editor CSS alone do not establish a window title.
const material = readFileSync(new URL('../../tauri-material.css', import.meta.url),'utf8');
const glyphs = [...material.matchAll(/path\[d="([^"]+)"\]/g)].map(m => m[1]);
if (new Set(glyphs).size !== 4) throw Error('Expected four Material caption glyphs');
// A bundled fixed caption may be compiled for another OS. Require a
// connected chain from the UA checks to the row and the decoration setter.
// Record a hint only. This does not disable any runtime adapter.
function gatedSystemFrame(data, before, after) {
  const row = /\(([\w$]+)>0\|\|([\w$]+)\)&&[\w$.]+\(["'](?:div|header)["'],\{className:[^,]+,$/.exec(before);
  if (!row || !after.startsWith('"data-tauri-drag-region":!0,style:{WebkitAppRegion:"drag",height:'+
      row[1]+'},children:'+row[2]+'&&')) return;
  const setter = '.setDecorations(!'+row[2]+')';
  for (const m of data.matchAll(/(?:const |,)([\w$]+)=([\w$]+)\(\)&&\([^()]{1,120}\),([\w$]+)=([\w$]+)\?\d+:([\w$]+)[,;]/g)) {
    const [,flag,platform,height,test,fallback]=m;
    if (height!==row[1] || flag!==row[2] || flag!==test || !data.slice(m.index,m.index+32000).includes(setter)) continue;
    for (const g of data.matchAll(/([\w$]+)=\(\)=>\{try\{const ([\w$]+)=navigator\.userAgent\|\|"";return\/windows\|win32\|win64\/i\.test\(\2\)\}catch\{return!1\}\},([\w$]+)=\(\)=>\{try\{const ([\w$]+)=navigator\.userAgent\|\|"";return\/linux\|x11\/i\.test\(\4\)&&!\/android\/i\.test\(\4\)&&![\w$]+\(\)&&!\1\(\)\}catch\{return!1\}\}/g)) {
      if (platform===g[3] && data.includes(fallback+'='+g[1]+'()||'+platform+'()?0:'))
        return 'windows-system-frame-linux-only-controls';
    }
  }
}
const layout = [];
for (const file of new Set(files)) {
  const report = {entry:basename(file), webFiles:0, dragScripts:[], flexStyles:[], componentSignals:[]};
  try {
    for (const {name, data, sha256} of assets(file)) {
      report.webFiles++;
      if (name.endsWith('.js')) {
        // These library signals only select a fixture for lifecycle tests.
        // A page can bundle multiple renderers or use none in its caption.
        const signals=[];
        if (data.includes('react.element') || data.includes('react.transitional.element')) signals.push('react');
        if (data.includes('useLayoutEffect')) signals.push('layoutEffect');
        if (data.includes('react-dom') || data.includes('__reactContainer$')) signals.push('react-dom');
        if (data.includes('__v_isVNode') && data.includes('__vue_app__')) signals.push('vue');
        if (data.includes('data-window-action') || data.includes('titlebar-close')) signals.push('declared-command');
        if (data.includes('data-tauri-drag-region')) signals.push('drag');
        if (data.includes('MuiIconButton')) signals.push('material-button');
        if (data.includes('MuiSvgIcon')) signals.push('material-icon');
        if (data.includes('css_injection') && data.includes('createElement') && data.includes('style'))
          signals.push('theme-css');
        if (signals.includes('drag') && glyphs.every(d => data.includes(d)))
          signals.push('material-caption-glyphs');
        if (signals.length) report.componentSignals.push({name,sha256,signals});
      }
      if (name.endsWith('.css')) {
        for (const match of data.matchAll(/([^{}]+)\{([^{}]{1,640})\}/g)) {
          const [, selector, body] = match;
          if (!/title[-_]?bar/i.test(selector) || !/(?:^|;)display:flex(?:;|$)/.test(body) ||
              !/(?:^|;)width:100%(?:;|$)/.test(body) || !/(?:^|;)justify-content:flex-end(?:;|$)/.test(body)) continue;
          const props = body.split(';').filter(p => /^(?:display|width|box-sizing|justify-content|padding|height):/.test(p));
          report.flexStyles.push({name,sha256,properties:props, hasGrowingDragRule:
            /[-_]drag-region[^{}]*\{[^{}]*(?:flex:auto|flex-grow:1)/.test(data)});
        }
        continue;
      }
      if (!name.endsWith('.js') || !data.includes('data-tauri-drag-region')) continue;
      const flags = ['setDecorations','minimize','toggleMaximize','close','startDragging']
        .filter(call => data.includes('.'+call+'('));
      if (!flags.length) continue;
      const regions = [];
      for (const m of data.matchAll(/["']data-tauri-drag-region["']\s*:\s*(![01]|`(?:true|false)`|true|false)/g)) {
        if (['!1','false','`false`'].includes(m[1])) continue;
        const before = data.slice(Math.max(0,m.index-180),m.index);
        const after = data.slice(m.index,m.index+1400);
        const names = [...before.matchAll(/className:["'`]([^"'`]+)["'`],?$/g)][0]?.[1]?.split(/\s+/) ?? [];
        const utility = names.filter(c => /^(fixed|top-0|left-0|right-0|flex|items-center|justify-end|px-\d+)$/.test(c));
        const ownedDrag = /WebkitAppRegion:["'`]drag["'`]/.test(after.slice(0,100));
        const childNoDrag = /WebkitAppRegion:["'`]no-drag["'`]/.test(after.slice(0,250));
        const shape = utility.includes('fixed') && utility.includes('flex') && ownedDrag && childNoDrag
          ? 'fixed-flex-drag-row' : names.some(name => /[-_]drag-region$/.test(name)) ? 'drag-element' : 'drag-marker';
        // Count structural tokens only. A nearby click handler does not
        // establish which control owns a particular window action.
        const directElements = [...after.matchAll(/\(\s*["'`](button|div|span|svg|a|header)["'`]\s*,\s*\{/g)].map(v=>v[1]);
        const roleButtons = [...after.matchAll(/(?:role|["']role["']):["'`]button["'`]/g)].length;
        const clickHandlers = [...after.matchAll(/onClick\s*:/g)].length;
        const platformHint = shape === 'fixed-flex-drag-row' ? gatedSystemFrame(data,before,after) : undefined;
        regions.push({shape, platformHint, utility, ownedDrag, childNoDrag, directElements, roleButtons, clickHandlers});
      }
      report.dragScripts.push({name,sha256,flags,regions});
    }
  } catch (e) { report.error = e.message; }
  const components = new Set(report.componentSignals.flatMap(s => s.signals));
  // A hint for choosing the host theme only. No application setting is modified.
  report.materialThemeCandidate = !report.error &&
    ['theme-css','material-icon','material-button'].every(s => components.has(s)) &&
    report.flexStyles.some(row => row.hasGrowingDragRule) &&
    report.dragScripts.some(script => script.regions.some(r => r.shape === 'drag-element') &&
      ['minimize','toggleMaximize','close'].every(cmd => script.flags.includes(cmd)) &&
      report.componentSignals.some(s => s.sha256 === script.sha256 && s.signals.includes('material-caption-glyphs')));
  layout.push(report);
}
const result={note:'Only readable Brotli HTML, JS and CSS entries in 64-bit Tauri hosts were considered. Static frontend hints do not prove active decorations, button ownership, or runtime coverage.',layout};
writeFileSync(process.argv[3],JSON.stringify(result,null,2)+'\n');
for (const r of layout) console.log(r.entry, r.webFiles, r.dragScripts.map(s=>s.regions.map(d=>d.shape)), r.flexStyles.length,r.error??'');

