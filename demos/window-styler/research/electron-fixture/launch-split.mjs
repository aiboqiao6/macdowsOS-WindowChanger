import {Workbench} from '../../electron-workbench.mjs';
import {splitTemplate} from '../../electron-split.mjs';
import {join, resolve} from 'node:path';
import {once} from 'node:events';
import {writeFileSync} from 'node:fs';
const [exe,archive,css,out] = process.argv.slice(2).map(p=>resolve(p));
writeFileSync(join(out,'template.json'),JSON.stringify(splitTemplate(archive)));
const session = new Workbench(exe, out,[join(import.meta.dirname,'split-host.cjs'), '--result-dir='+out,
  '--title-css='+css],{split:true,archive});
const timed = setTimeout(()=>session.child.kill(),18000);
const exit = once(session.child,'exit');
await session.ready;
const [code] = await exit;
clearTimeout(timed);
process.exitCode = code ?? 1;
