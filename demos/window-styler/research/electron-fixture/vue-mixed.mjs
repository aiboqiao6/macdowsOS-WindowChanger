import {installVueTitle} from '../../vue-title.mjs';

window.verifyTitle=async function(){
  const checks=[], calls=[];
  const check=(value,label)=>{if(!value)throw Error(label);checks.push(label);};
  const find=selector=>document.querySelector(selector);
  const lights=()=>[...document.querySelectorAll('[data-window-changer-vue] button')];
  const turn=()=>Vue.nextTick();
  const vm=new Vue({
    data:{rtl:false,showMin:true,showRed:true,showZoom:true,lock:false,form:false},
    render(h){
      const click=role=>()=>calls.push(role);
      const group=h('div',{staticClass:'xmpc-player-operate'},[
        h('button',{key:'pin',attrs:{id:'pin',type:'button'},on:{click:click('pin')}},'Pin'),
        h('a',{key:'zoom',attrs:{id:'zoom',href:'#',title:'zoom'},style:[{color:'red'},{opacity:this.showZoom?1:0}]},
          [h('i',{on:{click:click('zoom')}},'Zoom')]),
        h('a',{key:'min',attrs:{id:'min',href:'#',title:'min'},directives:[{name:'show',value:this.showMin}],
          on:{click:click('min')}},[h('span','Minimize')]),
        h('button',{key:'red',attrs:{id:'red',type:this.form?'submit':'button',title:'red',disabled:this.lock,
          hidden:this.showRed?false:''},on:{click:click('red')}},[h('i','Close')])
      ]);
      const header=h('header',{staticClass:'xmpc-player__header',style:[{color:'blue'},{fontSize:'14px'}]},
        [h('h1','Window'),group]);
      return h('div',{staticClass:'xmpc-player is-popup',attrs:{dir:this.rtl?'rtl':'ltr'}},
        [header,h('input',{key:'editor'})]);
    }
  });
  vm.$mount('#app');
  const pin=find('#pin'), editor=find('input'), original=find('#red');
  const owner=installVueTitle(vm,function(root){
    const [header]=root.children,[heading,group]=header.children;
    const [,zoom,minimize,close]=group.children;
    return {kind:'floating',popup:true,rtl:this.rtl,header,heading,group,close,minimize,maximizeRestore:zoom.children[0]};
  });
  await turn();
  const verify=names=>lights().map(x=>x.title).join()===names &&
    (!names || Math.abs(lights()[0].getBoundingClientRect().left - 8)<0.5) &&
    ['#red','#min','#zoom'].every(id=>!find(id).getClientRects().length);
  check(verify('red,min,zoom') && original.disabled && !find('#min').hasAttribute('href'),'mixed commands');
  check(find('header').style.color==='blue' && find('header').style.fontSize==='14px','style array');
  original.click();find('#min').click();find('#zoom i').click();pin.click();
  check(calls.join()==='pin','only pin active');
  const down=b=>b.dispatchEvent(new PointerEvent('pointerdown',{isPrimary:true,bubbles:true}));
  const up=b=>b.dispatchEvent(new MouseEvent('click',{detail:1,bubbles:true}));
  down(lights()[1]);up(lights()[0]);up(lights()[1]);
  check(calls.length===1,'cross button release');
  down(lights()[0]);up(lights()[0]);lights()[1].click();lights()[2].click();
  check(calls.join()==='pin,red,min,zoom','commands delivered once');
  lights()[0].focus();
  const red=lights()[0];
  down(red);
  vm.rtl=true;vm.showMin=false;
  await turn();
  up(red);
  check(verify('red,zoom') && red===document.activeElement && calls.length===4,'mirror and v-show off');
  vm.showMin=true;vm.showZoom=false;vm.lock=true;
  await turn();
  check(verify('red,min') && red.disabled && !find('#min').hasAttribute('href'),'v-show on and disabled command');
  vm.showRed=false;vm.showMin=false;
  await turn();
  check(verify('') && !find('[data-window-changer-vue]'),'all hidden');
  vm.showRed=true;vm.lock=false;vm.showMin=true;vm.showZoom=true;
  await turn();
  check(verify('red,min,zoom') && pin===find('#pin') && editor===find('input'),'rebuild');
  vm.form=true;
  await turn();
  check(!lights().length && !find('#red').disabled && find('#min').hasAttribute('href'),'submit left alone');
  vm.form=false;
  await turn();
  check(verify('red,min,zoom'),'remount');
  owner.dispose();await turn();
  find('#red').click();find('#min').click();pin.click();
  check(!lights().length && calls.slice(4).join()==='red,min,pin' && find('#min').getClientRects().length,'handoff');
  vm.$destroy();
  return checks;
};
