import {displaySticks} from './inputPresentation';
import {request} from '../bridge';
export async function runMappingUsabilityReview(){
 const checks:{name:string;pass:boolean}[]=[];const check=(name:string,pass:boolean)=>checks.push({name,pass});
 const wait=()=>new Promise(r=>setTimeout(r,270));
 const pane=(side:string)=>document.querySelector<HTMLElement>('.'+side+'-side')!;
 const button=(text:string,root:ParentNode=document)=>[...root.querySelectorAll<HTMLButtonElement>('button')].find(b=>b.textContent?.trim()===text)!;
 const click=async(text:string,root:ParentNode=document)=>{const b=button(text,root);if(!b)throw Error('Missing '+text);b.click();await wait()};
 const control=async(side:string,id:string)=>{const e=pane(side).querySelector(`[data-control="${id}"]`)!;if(!e)throw Error('Missing control '+id);e.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait()};
 const endpoint=async(side:string,id:string)=>{pane(side).querySelector<HTMLButtonElement>(`[data-endpoint="${id}"]`)!.click();await wait()};
 const choice=async(_side:string,value:string)=>{const form=document.querySelector<HTMLDetailsElement>('.mapping-composer')!;if(!form.open){form.querySelector<HTMLElement>('summary')!.click();await wait()}const label=[...document.querySelector('.shared-mapping-composer')!.querySelectorAll('label')].find(e=>e.textContent==='触发行为')!;document.getElementById(label.htmlFor)!.click();await wait();[...document.querySelectorAll<HTMLElement>('[role="option"]')].find(e=>e.textContent?.trim()===value)!.click();await wait()};
 const create=async(_side:string)=>{const form=document.querySelector<HTMLDetailsElement>('.mapping-composer')!;if(!form.open){form.querySelector<HTMLElement>('summary')!.click();await wait()}await click('建立映射关系',document.querySelector('.shared-mapping-composer')!)};
 const selected=(side:string,id:string)=>!!pane(side).querySelector(`[data-endpoint="${id}"][aria-pressed="true"]`);
 const originalAlert=window.alert;const alerts:string[]=[];window.alert=m=>alerts.push(String(m));
 const up=displaySticks([0,-32768,0,-16384]),down=displaySticks([0,32767,0,16384]);
 check('DSE双摇杆向上对应画布上方',up.LS[1]===1&&up.RS[1]===.5&&100-up.LS[1]*18<100);
 check('DSE双摇杆向下对应画布下方',down.LS[1]<0&&down.RS[1]===-.5&&100-down.LS[1]*18>100);
 check('水平与中心不变',displaySticks([16384,0,-16384,0]).LS[0]===.5&&displaySticks([0,0,0,0]).RS[1]===0);
 try{
 await request('test.viewport',{width:1600,height:1100,scale:1});location.hash='home';await wait();location.hash='mapping';await wait();
 check('移除展开按钮与重复关系块',!document.querySelector('.selected-input-relations')&&![...document.querySelectorAll('button')].some(e=>e.textContent?.includes('展开并编辑')));
 await control('input','L1');check('未选择输出时无下方详情',!pane('output').querySelector('.relation-details'));
 check('缺端建立区不能展开',document.querySelector('.mapping-composer summary')?.getAttribute('aria-disabled')==='true');pane('output').click();await wait();
 await control('output','pad:north');check('两端首次齐备自动展开',document.querySelector<HTMLDetailsElement>('.mapping-composer')!.open);pane('output').dispatchEvent(new PointerEvent('pointerdown',{bubbles:true}));await wait();check('点击外部收起',!document.querySelector<HTMLDetailsElement>('.mapping-composer')!.open);await control('output','pad:north');check('后续选择不会再次自动展开',!document.querySelector<HTMLDetailsElement>('.mapping-composer')!.open);await create('output');
 check('输出侧原地建立',!pane('output').classList.contains('is-summary')&&selected('input','L1'));
 await control('output','pad:west');await choice('output','长按');await create('output');
 await control('input','R1');check('未关联选择保留卡片',selected('output','pad:west')&&pane('output').querySelector('.relation-card')?.textContent?.includes('未映射')===true);
 await create('input');check('输入侧原地建立',!pane('input').classList.contains('is-summary'));
 await control('output','pad:north');await choice('output','长按');await create('output');
 check('同一输出列出两个输入',!!pane('input').querySelector('[data-endpoint="L1"]')&&!!pane('input').querySelector('[data-endpoint="R1"]'));
 await endpoint('input','L1');check('卡片切换不展开且显示本侧全部关系',pane('input').classList.contains('is-summary')&&selected('input','L1')&&pane('input').querySelectorAll('.relation-detail-row').length===2);
 const before=pane('input').querySelectorAll('.relation-mode').length;await create('output');check('相同两端与行为重复确认不新增',pane('input').querySelectorAll('.relation-mode').length===before);
 await endpoint('input','R1');check('第二来源选择保留输出',selected('input','R1')&&document.querySelector('.mapping-composer summary')!.textContent!.includes('△'));
 check('输入折叠标题顺向',pane('input').querySelector('h2')!.textContent!.startsWith('实体输入 →'));check('详情不逐条分页',!pane('input').querySelector('.relation-details .relation-pages'));check('单行为卡片紧凑',Array.from(pane('input').querySelectorAll('.relation-card')).every(e=>e.getBoundingClientRect().height<64));check('详情标题不悬浮遮挡',getComputedStyle(pane('input').querySelector('.relation-details-heading')!).position==='static');await request('test.capture',{name:'bidirectional-input-cards'});
 await control('input','L1');check('反向列出两个目标',!!pane('output').querySelector('[data-endpoint="pad:north"]')&&!!pane('output').querySelector('[data-endpoint="pad:west"]'));
 await endpoint('output','pad:west');check('反向详情列出所有来源',pane('output').querySelectorAll('.relation-detail-row').length===3&&pane('output').classList.contains('is-summary'));
 const key=pane('output').querySelector('[data-endpoint="pad:north"]')!;key.dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',bubbles:true}));check('折叠卡片键盘不触发展开',pane('output').classList.contains('is-summary'));
 await request('test.capture',{name:'bidirectional-output-cards'});
 const remove=pane('output').querySelector<HTMLButtonElement>('[data-endpoint="pad:west"]')!.closest('article')!.querySelector<HTMLButtonElement>('.remove-relation')!;remove.click();await wait();check('卡片删除只移除本输入目标行为',!pane('output').querySelector('[data-endpoint="pad:west"]')?.closest('article')?.querySelector('.relation-mode')&&pane('output').querySelectorAll('.relation-detail-row').length===2);
 await control('output','pad:north');pane('input').querySelector<HTMLButtonElement>('[data-endpoint="R1"]')!.closest('article')!.querySelector<HTMLButtonElement>('.remove-relation')!.click();await wait();check('反向删除保留另一来源',!!pane('input').querySelector('[data-endpoint="L1"]')&&!pane('input').querySelector('[data-endpoint="R1"]'));
 await control('input','Circle');check('未关联输入被固定保留',!pane('output').querySelector('.relation-mode'));
 await control('output','pad:north');check('折叠保留无关输入且未映射',selected('input','Circle')&&pane('input').querySelector('[data-endpoint="Circle"]')!.closest('article')!.textContent!.includes('未映射'));
 await click('键盘',pane('output'));document.querySelector('[aria-label="键盘 Space"]')!.dispatchEvent(new MouseEvent('click',{bubbles:true}));await wait();await create('output');check('输出标题包含实际键盘映射',pane('output').querySelector('h2')!.textContent!.includes('键盘'));
 await click('鼠标',pane('output'));await control('output','mouse:left');await create('output');check('标题组合虚拟手柄键盘鼠标',pane('output').querySelector('h2')!.textContent==='DualShock 4 + 键盘 + 鼠标');
 await request('test.capture',{name:'bidirectional-mouse-title'});
 const composer=document.querySelector<HTMLDetailsElement>('.mapping-composer')!;const y=composer.getBoundingClientRect().top;pane('output').querySelector('.mapping-panel-content')!.scrollTop=9999;await wait();check('建立入口不随内容滚动',Math.abs(composer.getBoundingClientRect().top-y)<2);
 check('全页共用建立区',document.querySelectorAll('.mapping-composer').length===1&&!document.querySelector('.mapping-side .mapping-composer'));check('移除编号和输出徽标',!document.querySelector('.side-number')&&!pane('output').querySelector('[data-slot=badge]'));check('仅一个建立按钮',composer.querySelectorAll('.toolbar button').length===1&&button('建立映射关系',composer)!==undefined);
 await request('test.viewport',{width:1100,height:800,scale:1});await wait();const summary=pane('input').querySelector<HTMLElement>('.mapping-panel-content')!;check('折叠侧不滚动',getComputedStyle(summary).overflowY==='hidden');check('折叠内容未被截断',summary.scrollHeight<=summary.clientHeight+2);check('窄窗无横向溢出',document.documentElement.scrollWidth<=1100);await request('test.capture',{name:'bidirectional-compact'});
 await request('test.viewport',{width:1600,height:1100,scale:1});location.hash='home';await wait();location.hash='mapping';await wait();await control('output','pad:north');check('输出先选时输入默认未选',!pane('input').querySelector('.relation-details'));check('缺输入建立区禁用',document.querySelector('.mapping-composer summary')?.getAttribute('aria-disabled')==='true');pane('input').click();await wait();await control('input','L1');await create('input');check('补齐输入后原地建立',!pane('input').classList.contains('is-summary'));
 await choice('input','长按');await create('input');await choice('input','双击');await create('input');check('同目标多行为分页可达',!!pane('output').querySelector('[aria-label="下一组行为"]'));pane('output').querySelector<HTMLButtonElement>('[aria-label="下一组行为"]')!.click();await wait();check('下一组可编辑双击',pane('output').querySelector('.relation-mode')!.textContent!.includes('双击'));
 for(const id of ['pad:south','pad:east','pad:lb','pad:rb']){await control('output',id);await create('output')}
 await control('input','L1');check('多目标分页且所选目标可见',!!pane('output').querySelector('.relation-pages')&&selected('output','pad:rb'));
 await request('test.viewport',{width:1100,height:800,scale:1});await wait();const many=pane('output').querySelector<HTMLElement>('.mapping-panel-content')!;check('多关系窄窗无裁切与滚动',many.scrollHeight<=many.clientHeight+2&&getComputedStyle(many).overflowY==='hidden');await request('test.capture',{name:'bidirectional-many-relations'});
 await request('test.viewport',{width:1600,height:1100,scale:1});await control('input','L2');await control('output','pad:rb');const tc=document.querySelector<HTMLDetailsElement>('.mapping-composer')!;if(!tc.open)tc.querySelector<HTMLElement>('summary')!.click();await wait();const block=tc.querySelector('.output-parameters')!;check('触发区去除原型预览',!block.textContent?.includes('原型预览'));check('触发区无空白占位',block.getBoundingClientRect().top-tc.querySelector('.composer-scroll')!.getBoundingClientRect().top<20);await request('test.capture',{name:'v03-trigger-composer'});location.hash='home';await wait();const outLabel=[...document.querySelectorAll('label')].find(e=>e.textContent==='虚拟输出目标')!;document.getElementById(outLabel.htmlFor)!.click();await wait();check('工作台目标显示无且不再显示仅键鼠',[...document.querySelectorAll('[role="option"]')].some(e=>e.textContent?.trim()==='无')&&![...document.querySelectorAll('[role="option"]')].some(e=>e.textContent?.trim()==='仅键鼠'));document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}));

 }finally{window.alert=originalAlert}
 return checks;
}
