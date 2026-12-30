// Offline build step for trusted, editable Windows Electron resources.
// A new output directory is mandatory. No installed file is edited or executed.
import fs from 'node:fs';
import {withCaptionActivation} from './caption-activation.mjs';
import path from 'node:path';
import {createHash} from 'node:crypto';
import {Readable} from 'node:stream';
import {finished} from 'node:stream/promises';
import {createRequire} from 'node:module';
import {appendIconRows} from './electron-icon-rows.mjs';

const [src, dest, expected, ...other] = process.argv.slice(2);
if (!src || !dest || other.length || !/^[a-f0-9]{64}$/i.test(expected || ''))
    throw Error('Usage: node electron-icon-package.mjs input.asar new-directory verified-input-sha256');
const requireLocal = createRequire(path.resolve('package.json'));
const asar = requireLocal('@electron/asar');
const postcss = requireLocal('postcss');
const hash = b => createHash('sha256').update(b).digest('hex');
const input = fs.realpathSync(src);
const output = path.join(path.resolve(dest),path.basename(input));
if (fs.existsSync(dest) || !input.toLowerCase().endsWith('.asar')) throw Error('Expected an ASAR and a new directory');
if (hash(fs.readFileSync(input)) !== expected.toLowerCase()) throw Error('Input hash mismatch');
const pages = [], activation = [], streams = [], changes = [], seen = new Set(), files = new Map();

function walk(nodes, dir='') {
    for (const [name,entry] of Object.entries(nodes)) {
        if (/[<>:"/\\|?*\x00-\x1f]|[. ]$/.test(name) || !name ||
            /^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\.|$)/i.test(name) ||
            Object.hasOwn(Object.prototype,name) || entry.link != null || entry.executable)
            throw Error('Unsupported member: '+name);
        const key=path.join(dir,name), id=key.toUpperCase();
        if (seen.has(id)) throw Error('Duplicate: '+key);
        seen.add(id);
        const row={path:key,unpacked:!!entry.unpacked};
        if (entry.files) {
            streams.push({...row,type:'directory'});
            walk(entry.files,key);
            continue;
        }
        if (!Number.isSafeInteger(entry.size) || entry.size<0 || entry.size>536870912)
            throw Error('Unsupported size: '+key);
        if (row.unpacked) {
            const base = input+'.unpacked', full=path.join(base,key);
            if (fs.realpathSync(full)!==full || !fs.statSync(full).isFile())
                throw Error('External link: '+key);
        }
        let bytes=asar.extractFile(input,key);
        const old=hash(bytes);
        if (bytes.length!==entry.size || entry.integrity?.algorithm!=='SHA256' || entry.integrity.hash!==old)
            throw Error('Member integrity mismatch: '+key);
        if (key.toLowerCase().endsWith('.css')) {
            const css=bytes.toString('utf8');
            if (!Buffer.from(css).equals(bytes)) throw Error('Non UTF-8: '+key);
            const extra=appendIconRows(postcss.parse(css,{from:undefined}));
            if (extra) {
                bytes=Buffer.concat([bytes,Buffer.from(extra)]);
                changes.push({key,old,added:Buffer.byteLength(extra),sha256:hash(bytes)});
            }
        }
        files.set(key,{digest:hash(bytes),unpacked:row.unpacked});
        streams.push({...row,type:'file',stat:{size:bytes.length,mode:0o644},
            streamGenerator:()=>Readable.from([bytes])});
        if (/\.html$/i.test(key) && !row.unpacked) {
            const stream=streams.at(-1);
            pages.push(changed=>{
                const html=bytes.toString('utf8');
                if (!Buffer.from(html).equals(bytes)) return;
                // A lazy-loaded stylesheet can share the entry bundle's asset directory.
                // Some bundlers emit unquoted attributes and root-relative
                // URLs under the document's virtual resource root. Accept
                // direct stylesheet references or a verified local chunk
                // loader referencing a changed sheet's content hash.
                const links=html.matchAll(/<(?:script|link)\b[^>]*?\s(?:src|href)=["']?((?!\/\/)[.\w/-]+\.(?:css|js))(?=["'\s>])/gi);
                const matches=Array.from(links,m=>{
                    const key=path.join(dir,m[1]);
                    if (changed.has(key)) return true;
                    if (!key.endsWith('.js') || !files.has(key) || files.get(key).unpacked) return false;
                    const tokens=changes.filter(c=>path.dirname(c.key)===path.dirname(key))
                        .map(c=>c.key.match(/[_-]([0-9a-f]{8,})\.css$/i)?.[1]).filter(Boolean);
                    if (!tokens.length) return false;
                    const script=asar.extractFile(input,key);
                    return tokens.some(hash=>script.includes(hash));
                });
                if (!matches.some(Boolean)) return;
                const next=withCaptionActivation(html);
                if (next===html) return;
                bytes=Buffer.from(next);
                stream.stat.size=bytes.length;
                const digest=hash(bytes);
                files.get(key).digest=digest;
                activation.push({key,old,sha256:digest});
            });
        }
    }
}
walk(asar.getRawHeader(input).header.files);
if (!changes.length) throw Error('No new title layout');
const changed=new Set(changes.map(c=>c.key));
for (const update of pages) update(changed);
fs.mkdirSync(dest);
const writer=await asar.createPackageFromStreams(output,streams);
if (writer) await finished(writer);
if (asar.listPackage(output).length!==seen.size) throw Error('Member count changed');
for (const [key,{digest,unpacked}] of files) {
    const entry=asar.statFile(output,key);
    if (entry.integrity?.hash!==digest || !!entry.unpacked!==unpacked ||
        hash(asar.extractFile(output,key))!==digest) throw Error('Output mismatch: '+key);
}
if (hash(fs.readFileSync(input))!==expected.toLowerCase()) throw Error('Source changed during build');
const report = {source:expected,output:hash(fs.readFileSync(output)),verified:files.size,activation,changes};
fs.writeFileSync(path.join(dest,'icon-rows.json'), JSON.stringify(report,null,2),{flag:'wx'});
console.log(JSON.stringify(report,null,2));
