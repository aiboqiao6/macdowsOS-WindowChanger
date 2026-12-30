import {installVueTitle} from '../../vue-title.mjs';
window.verifyTitle=async function(){
  const checks=[];
  const check=(ok,label)=>{if(!ok)throw Error(label);checks.push(label);};
  const find=selector=>document.querySelector(selector);
  const lights=()=>[...document.querySelectorAll('[data-window-changer-vue] button')];
  const turn=()=>Vue.nextTick();
  const actions=[];
  let drags=0;
  const vm=new Vue({
    data:{popup:true,rtl:false,hiddenBar:false,zoomed:false,full:false,blocked:false},
    render(h){
      const link=action=>h('a',{staticClass:'xmpc-player-operate__button',attrs:{href:'javascript:;',title:action}},
        [h('i',{staticClass:'icon-'+action,on:{click:()=>actions.push(action)}},action)]);
      const group=h('div',{staticClass:'xmpc-player-operate'},this.popup?
        [!this.full&&link('pin'),!this.full&&link('minimize'),!this.full&&link(this.zoomed?'restore':'maximize'),link('exit')]:
        [h('button',{on:{click:()=>actions.push('embed')}},'Exit')]);
      const header=h('div',{staticClass:'xmpc-player__header',on:{pointerdown(){++drags;},dblclick(){++drags;}}},
        [h('h1','Window'),group]);
      return h('div',{staticClass:'xmpc-player',class:{'is-popup':this.popup,'is-hover':this.hiddenBar},attrs:{dir:this.rtl?'rtl':'ltr'}},
        [header,h('div',{staticClass:'xmpc-player__body'})]);
    }
  });
  const control=installVueTitle(vm,function(root){
    const [header]=root.children,[heading,group]=header.children;
    const icons=group.children.map(link=>link.children[0]);
    const get=name=>icons.find(node=>node.data && node.data.staticClass==='icon-'+name);
    return {kind:'floating',popup:this.popup,rtl:this.rtl,retracted:this.hiddenBar,disabled:this.blocked,
      header,heading,group,close:get('exit'),minimize:get('minimize'),maximizeRestore:get(this.zoomed?'restore':'maximize')};
  });
  vm.$mount('#app');
  const valid=()=>lights().length===3 && Math.abs(lights()[0].getBoundingClientRect().left - 8)<0.5 &&
    !find('.icon-exit').parentElement.getClientRects().length && !find('.icon-exit').parentElement.hasAttribute('href');
  check(valid(),'before mount');
  for(const id of ['exit','maximize','minimize','pin'])find('.icon-'+id).click();
  check(actions.join()==='pin','links inactive and pin retained');
  lights()[0].dispatchEvent(new PointerEvent('pointerdown',{bubbles:true,isPrimary:true}));
  lights()[0].dispatchEvent(new MouseEvent('dblclick',{bubbles:true}));
  check(!drags,'lights isolated');
  find('h1').dispatchEvent(new PointerEvent('pointerdown',{bubbles:true,isPrimary:true}));
  check(drags===1,'header drag');
  for(const b of lights())b.click();
  check(actions.join()==='pin,exit,minimize,maximize','original commands');
  const old=lights()[2];
  old.dispatchEvent(new PointerEvent('pointerdown',{bubbles:true,isPrimary:true}));
  vm.zoomed=true;
  vm.rtl=true;
  await turn();
  old.dispatchEvent(new MouseEvent('click',{bubbles:true,detail:1}));
  check(valid() && actions.length===4,'stale press rejected');
  lights()[2].click();
  check(actions[4]==='restore','restore');
  vm.hiddenBar=true;
  await turn();
  lights()[0].click();
  check(actions.length===5 && lights().every(x=>x.disabled),'retracted');
  vm.hiddenBar=false;
  vm.full=true;
  await turn();
  check(lights().length===1 && Math.abs(lights()[0].getBoundingClientRect().left - 8)<0.5,'close-only');
  vm.popup=false;
  await turn();
  find('.xmpc-player-operate button').click();
  check(!lights().length && actions[5]==='embed','embedded');
  vm.full=false;
  vm.popup=true;
  await turn();
  check(valid(),'popup restored');
  control.dispose();
  await turn();
  find('.icon-exit').click();
  check(!lights().length && actions[6]==='exit' && find('.icon-exit').parentElement.getClientRects().length,'release');
  vm.$destroy();
  return checks;
};

