import {installVueTitle} from '../../vue-title.mjs';
window.verifyTitle=async function(){
  const checks=[];
  const check=(ok,label)=>{if(!ok)throw Error(label);checks.push(label);};
  const find=selector=>document.querySelector(selector);
  const light=()=>find('[data-window-changer-vue] button');
  const close=()=>find('a');
  const turn=()=>Vue.nextTick();
  let count=0,body=0;
  const vm=new Vue({
    data:{rtl:false,heading:true,eligible:true,block:false},
    staticRenderFns:[function(){const h=this.$createElement;return h('div',{staticClass:'td-dialog__body'},
      [h('input',{attrs:{value:'untouched'}}),h('button',{on:{click(){++body;}}},'Test')]);}],
    methods:{decline(){++count;}},
    render(h){
      const title=this.heading?h('h2','Settings'):null;
      return h('div',{staticClass:'td-cover'},[h('div',{staticClass:'td-dialog',attrs:{dir:this.rtl?'rtl':'ltr'}},[
        h('div',{staticClass:'td-dialog__header'},[title,h('a',{staticClass:'td-dialog__close',
          attrs:{title:'Dismiss',href:'#'},on:{click:this.decline}},[h('i')])]),this._m(0)])]);
    }
  });
  const refs=function(root){
    if(!this.eligible)return;
    const slot=root.children[0],header=slot.children[0],close=header.children[header.children.length-1];
    return {kind:'dialog',slot,header,close,heading:this.heading?header.children[0]:null,rtl:this.rtl,disabled:this.block};
  };
  vm.$mount('#app');
  const original=close();
  const input=find('input'),bounds=()=>JSON.stringify([input.getBoundingClientRect(),find('h2')?.getBoundingClientRect()]);
  const before=bounds();
  const control=installVueTitle(vm,refs);
  await turn();
  const valid=()=>!!light() && light().getBoundingClientRect().left===8 && close() && close().hidden && !close().getClientRects().length &&
    !close().hasAttribute('href') &&
    getComputedStyle(light()).webkitAppRegion==='no-drag' &&
    getComputedStyle(find('.td-dialog__header')).webkitAppRegion==='drag';
  check(valid(),'physical left');
  check(before===bounds(),'heading and body bounds');
  original.click();
  check(count===0,'old callback detached');
  light().click();
  check(count===1 && valid(),'close veto');
  find('.td-dialog__body button').click();
  check(body===1 && find('input')===input,'original command and cached body');
  vm.rtl=true;
  await turn();
  check(valid(),'right-to-left');
  vm.heading=false;
  await turn();
  check(valid() && !find('h2'),'headingless');
  vm.block=true;
  await turn();
  light().click();
  check(light().disabled && count===1,'disabled');
  const stale=light();
  vm.block=false;
  vm.eligible=false;
  await turn();
  stale.click();
  check(!light() && close() && count===1,'handoff');
  vm.eligible=true;
  await turn();
  check(valid(),'resumed');
  control.dispose();
  await turn();
  close().click();
  check(!light() && count===2 && input===find('input'),'restored');
  vm.$destroy();
  return checks;
};


