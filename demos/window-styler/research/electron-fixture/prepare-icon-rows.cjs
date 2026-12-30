// Only copy style declarations into the private test. Use our own markup,
// no packaged script, document, links, account data or network request.
const fs=require('node:fs'), path=require('node:path'), assert=require('node:assert/strict');
const {pathToFileURL}=require('node:url');
const postcss = require(process.env.POSTCSS || 'postcss');
const out=process.env.ROW_TEST;
const from=process.env.ROW_CSS;
async function run(){
 const {compileIconRows,appendIconRows}=await import(pathToFileURL(process.env.ROW_SRC));
 const layouts=[];
 for (const file of fs.readdirSync(from)) {
  if (!file.endsWith('.css')) continue;
  const root=postcss.parse(fs.readFileSync(path.join(from,file),'utf8'));
  const found=compileIconRows(root);
  if (!found.length) continue;
  assert.equal(found.length,1);
  const {layout,parent}=found[0];
  layouts.push(layout);
  const extra=appendIconRows(root);
  assert(!appendIconRows(postcss.parse(root.toString()+extra)));
  assert.equal(compileIconRows(postcss.parse(root.toString().replaceAll(parent,'.other-host')))[0].parent,'.other-host');
  assert(!compileIconRows(postcss.parse(root.toString().replaceAll('-webkit-app-region:','-removed:'))).length);
  const original = root.nodes.filter(x=>x.type==='rule' &&
     (x.selector.startsWith(parent)||x.selector.startsWith('.operation-icon')||x.selector==='.drag'))
     .map(x=>x.toString()).join('\n').replace(/url\([^)]*\)/g,'none');
  assert(!/<\//.test(original+extra));
  fs.writeFileSync(path.join(out,layout+'.base.css'),original);
  fs.writeFileSync(path.join(out,layout+'.extra.css'),extra);
  console.log(layout,file,extra.length,'renamed, no-drag removal, idempotence passed');
 }
 assert.deepEqual(layouts.sort(),['flex-symbols','split-images']);
}
run().catch(e=>{console.error(e.message);process.exitCode=1});
