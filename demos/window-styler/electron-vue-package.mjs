// Offline build tool. Use with a trusted editable renderer root and a new
// staging directory. Nothing from the host is evaluated or overwritten.
import fs from 'node:fs';
import {withCaptionActivation} from './caption-activation.mjs';
import path from 'node:path';
import {createRequire} from 'node:module';
import {createHash} from 'node:crypto';
import {compileVueCaption,vueDialogSlots} from './electron-vue-captions.mjs';
const requireLocal=createRequire(path.resolve('package.json'));
const acorn=requireLocal(process.env.ACORN || 'acorn');
const postcss=requireLocal(process.env.POSTCSS || 'postcss');
const [from,to,...other]=process.argv.slice(2);
if(!from || !to || other.length || fs.existsSync(to))throw Error('Expected renderer root and a new output directory');
const root=fs.realpathSync(from),out=path.resolve(to);
const hash=b=>createHash('sha256').update(b).digest('hex');
function read(file){
 const real=fs.realpathSync(file);
 if(!real.startsWith(root+path.sep) || real!==file || fs.statSync(file).size>32*1024*1024)throw Error('Unexpected resource '+file);
 return fs.readFileSync(file);
}
const parse=b=>acorn.parse(b.toString('utf8'),{ecmaVersion:'latest',allowReturnOutsideFunction:true});
const slots=new Map(),reports=[];
for(const folder of fs.readdirSync(root,{withFileTypes:true})){
 if(!folder.isDirectory() || !/^[\w.-]+$/.test(folder.name))continue;
 const dir=path.join(root,folder.name);
 const entry=path.join(dir,'index.html');
 if(!fs.existsSync(entry))continue;
 const html=read(entry).toString('utf8');
 const links=(type,attr,ext)=>[...html.matchAll(new RegExp('<'+type+'\\b[^>]*?\\s'+attr+'=["\x27]?([./\\w-]+\\.'+ext+')(?:["\x27\\s>])','gi'))]
    .map(m=>path.resolve(dir,m[1]));
 const sheets=links('link','href','css'),scripts=links('script','src','js');
 const local=paths=>paths.filter(f=>path.dirname(f)===dir);
 if(local(sheets).length!==1 || local(scripts).length!==1 || /\bintegrity\s*=/i.test(html))continue;
 const file=local(sheets)[0],source=read(file);
 const shared=scripts.filter(f=>path.dirname(f)===root);
 for(const f of shared)if(!slots.has(f))slots.set(f,vueDialogSlots(parse(read(f))));
 const layouts=compileVueCaption(parse(read(local(scripts)[0])),
   sheets.map(f=>postcss.parse(read(f).toString('utf8'))),shared.flatMap(f=>slots.get(f)));
 if(!layouts.length)continue;
 const css=layouts.map(l=>l.css).join('');
 postcss.parse(css);
 const data=Buffer.concat([source,Buffer.from(css)]);
 const key=path.relative(root,file);
 const dest=path.join(out,key);
 fs.mkdirSync(path.dirname(dest),{recursive:true});
 fs.writeFileSync(dest,data,{flag:'wx'});
 const page=withCaptionActivation(html);
 const activation=page===html?null:path.relative(root,entry);
 if(activation)fs.writeFileSync(path.join(out,activation),page,{flag:'wx'});
 reports.push({key,activation,before:hash(source),after:hash(data),layouts:layouts.map(({css,...l})=>l)});
}
if(!reports.length)throw Error('No eligible Vue title layout');
fs.writeFileSync(path.join(out,'captions.json'),JSON.stringify(reports,null,2),{flag:'wx'});
console.log(reports.map(r=>r.key+' '+r.layouts.map(l=>l.kind+' '+(l.name||l.box)).join(', ')).join('\n'));
