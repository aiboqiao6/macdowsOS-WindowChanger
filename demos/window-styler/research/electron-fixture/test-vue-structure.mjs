// Offline syntax fixtures. Never evaluate source expressions.
import {strict as assert} from 'node:assert';
import {createRequire} from 'node:module';
import {compileVueCaption,vueDialogSlots} from '../../electron-vue-captions.mjs';
const require=createRequire(import.meta.url), acorn=require(process.env.ACORN||'acorn');
const postcss=require(process.env.POSTCSS||'postcss');
const ast=s=>acorn.parse(s,{ecmaVersion:'latest'});
const css=postcss.parse(`
.title{display:flex;align-items:center;-webkit-app-region:drag}
.keys{position:absolute;display:flex;-webkit-app-region:no-drag}
.ui-dialog__header{-webkit-app-region:drag;min-height:30px}
.ui-dialog__close{position:absolute}
`);
const normal=postcss.parse('body .ui-dialog__close{-webkit-app-region:no-drag}');
const fields='attrs:{href:"javascript:;"}';
const strip=`h("div",{staticClass:"title"},[h("div",{staticClass:"keys"},[
 h("a",{${fields},on:{click:v.minimize}},[h("i",{staticClass:"icon-minimize"})]),
 h("a",{${fields}},[h("i",{class:{"icon-maximize":!v.max,"icon-restore":v.max},on:{click:v.maximize}})]),
 h("a",{${fields},on:{click:v.close}},[h("i",{staticClass:"icon-close"})])
])])`;
const compile=s=>compileVueCaption(ast(s),[css,normal]);
assert.equal(compile(strip)[0].kind,'font-strip');
const rail=`
.frame{display:flex;height:100vh}
.rail{position:relative;box-sizing:border-box;width:84px;padding-top:44px}
.main{display:flex;flex-direction:column;width:calc(100% - 84px);height:100%}
.title{height:40px}`;
const leading=spec=>compileVueCaption(ast(strip),[css,postcss.parse(spec)])[0].css;
assert(leading(rail).includes('margin-left:calc(8px - 84px)'));
assert(leading(rail).includes('margin-right:calc(84px - 68px)'));
const legacy=leading(rail+'.second{display:flex;height:100vh}');
assert(!legacy.includes(':is(') && !legacy.includes('inset:auto'));
for(const root of ['.frame','.second'])
    assert(legacy.includes(root+' > .rail:first-child + .main:last-child > .title:first-child > .keys:last-child'));
assert(legacy.includes('left:auto!important') && legacy.includes('right:auto!important'));
for(const conflict of [rail.replace('44px','39px'),rail.replace('100% - 84px','100% - 85px'),
        rail.replaceAll('84px','67px'),rail+'.title{padding:3px}',rail.replace('.rail{','.rail,.other{')])
    assert(!leading(conflict).includes('margin-left:calc('));
console.log('PASS rail: authored width, insufficient clearance, incompatible column, narrow rail, padding, ambiguity');
const rejected=[
 ...['role','aria-haspopup','aria-controls','target'].map(x=>strip.replace(fields,fields.slice(0,-1)+',"'+x+'":"menu"}')),
 strip.replace('click:v.close','click:v.close,mouseenter:v.preview'),
 strip.replace('click:v.close','click:v.close,click:v.save'),
 strip.replace('click:v.close','click:v.close,...events'),
 strip.replace('v.maximize','v.maximizePanel'),strip.replace('v.close','other.close'),strip.replace('v.close','v.closeAccount'),
 strip.replace('v.minimize','v.close'),strip.replace('icon-close','icon-delete'),
 strip.replace('icon-restore','icon-open'),strip.replace('v.maximize','v.minimize'),
 strip.replace('staticClass:"icon-close"','staticClass:"icon-close",on:{focus:v.save}'),
 strip+';'+strip
];
for(const s of rejected)assert.equal(compile(s).length,0,s);
const anchor=`h("a",{staticClass:"ui-dialog__close",${fields},on:{click:v.handleClose}},[h("i",{staticClass:"ui-icon-close"})])`;
const inline=`h("div",{staticClass:"ui-dialog form"},[h("div",{staticClass:"ui-dialog__header"},[h("h2"),${anchor}]),h("div",{staticClass:"ui-dialog__body"})])`;
assert.equal(compile(inline)[0].kind,'inline-title');
for(const s of [inline.replace('handleClose','save'),inline.replace('ui-icon-close','ui-icon-open'),
 inline.replace('h("h2")','h("button")'),inline+';'+inline])assert.equal(compile(s).length,0);
const slot=`h("div",{staticClass:"ui-dialog__header"},[v._t("header"),${anchor.replace('h("i",{staticClass:"ui-icon-close"})','h("ui-icon",{attrs:{type:"close"}})')}])`;
const slots=vueDialogSlots(ast(slot));
assert.equal(slots.length,1);
assert.equal(vueDialogSlots(ast(slot+';'+slot)).length,0);
assert.equal(vueDialogSlots(ast(slot.replace('type:"close"','type:"close",role:"menu"'))).length,0);
const plain=`h("ui-dialog",{attrs:{"custom-class":"profile",visible:"",fullscreen:""},on:{close:function(){v.closeWindow()}}},[h("div")])`;
assert.equal(compileVueCaption(ast(plain),[css],slots)[0].kind,'fullscreen-close');
for(const s of [plain.replace('v.closeWindow()','v.save();v.closeWindow()'),plain.replace('fullscreen','partial'),
 plain.replace('closeWindow','closeAccount'),plain+';'+plain])
 assert.equal(compileVueCaption(ast(s),[css],slots).length,0);
console.log('PASS Vue structure: strip, inline, slot, fullscreen and',rejected.length+10,'negative cases');
