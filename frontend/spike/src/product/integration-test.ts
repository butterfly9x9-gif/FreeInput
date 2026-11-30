import {request} from '../bridge';
import {initial} from './model';
import {levelValues} from './FilterTuning';
const delay=(ms:number)=>new Promise(r=>setTimeout(r,ms));
async function run(){const checks:unknown[]=[];try{
 await delay(1500);
 const resume=sessionStorage.getItem('mapper-integration-resume');
 if(resume){sessionStorage.removeItem('mapper-integration-resume');const previous=JSON.parse(resume);checks.push(...previous.checks);const state=await request<any>('service.status',{});checks.push({name:'reload-preserves-native-session',pass:state.pid===previous.pid&&state.state==='preview'&&!!state.input});await request('test.complete',{checks,failures:checks.filter((c:any)=>!c.pass),closeWithActivePreview:true});await request('test.close');return;}
 const cap=await request<any>('service.capabilities',{},60000);checks.push({name:'capabilities',pass:cap.protocol===1&&cap.real});
 const devices=await request<any[]>('service.devices',{},60000);const device=devices.find(x=>x.Driver==='ps5-wired-dualsense-edge');if(!device)throw Error('DSE_USB_NOT_AVAILABLE');
 const draft=structuredClone(initial);draft.device=device.Key;draft.name='integration-verification-'+new Date().toISOString();
 draft.buttons.L1=[{id:'review-l1-press',type:'press',target:'pad:north',ms:200},{id:'review-l1-hold',type:'hold',target:'pad:west',ms:250}];
 draft.buttons.R1=[{id:'review-r1-press',type:'press',target:'pad:west',ms:200},{id:'review-r1-hold',type:'hold',target:'pad:north',ms:250}];
 draft.gyroClutch={mode:'toggle',input:'L2_analog',unipolar:true,direction:1,press:.5,release:.4};
 draft.gyroEnabled=true;draft.counts360=5000;draft.gyro.filter='WDP';draft.filterTuning.wdp={advanced:false,custom:false,curveVersion:2,level:80,values:levelValues(80,'wdp')};
 draft.name+=' 新配置 · 仅键鼠 中文 "quoted" \nsecond line';
 const id=crypto.randomUUID();const saved=await request<any>('service.save',{id,revision:null,draft,deviceKey:device.Key},60000);checks.push({name:'formal-profile-save',pass:!!saved.revision,profile:saved.profilePath});
 window.dispatchEvent(new Event('mapper:profiles-changed'));
 for(let i=0;i<100;i++){await delay(100);const select=document.querySelector<HTMLSelectElement>('#profile-select');if(select?.querySelector(`option[value="${id}"]`)){Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype,'value')!.set!.call(select,id);select.dispatchEvent(new Event('change',{bubbles:true}));await delay(200);break;}}
 checks.push({name:'visible-profile-selected',pass:!document.querySelector('.contextbar') && document.body.textContent?.includes(draft.name)});
 const entries=await request<any[]>('service.profiles',{},60000);checks.push({name:'reload',pass:entries.some(x=>x.id===id&&x.revision===saved.revision)});
 try{await request('service.save',{id,revision:'wrong',draft,deviceKey:device.Key},60000);throw Error('conflict accepted')}catch(e){checks.push({name:'conflict-rejected',pass:String(e).includes('PROFILE_CONFLICT')})}
 const canonical=(rows:any[])=>JSON.stringify(rows?.map(({id,type,target,ms})=>({id,type,target,ms})));
 const restored=entries.find(x=>x.id===id)?.document?.draft;checks.push({name:'four-cross-relations-preserve-ids-modes-and-targets',expected:[draft.buttons.L1,draft.buttons.R1],actual:[restored?.buttons?.L1,restored?.buttons?.R1],pass:canonical(restored?.buttons?.L1)===canonical(draft.buttons.L1)&&canonical(restored?.buttons?.R1)===canonical(draft.buttons.R1)});
 location.hash='gyro';await delay(400);checks.push({name:'real-clutch-save-reload-ui',pass:restored?.gyroClutch?.mode==='toggle'&&document.querySelector<HTMLSelectElement>('[aria-label="陀螺仪启停方式"]')?.value==='toggle'&&document.querySelector<HTMLSelectElement>('[aria-label="启停输入"]')?.value==='L2_analog'});document.querySelector<HTMLElement>('.aim-processing summary')!.click();await delay(200);
 checks.push({name:'real-backend-strength-slider',pass:document.querySelector<HTMLInputElement>('[aria-label="滤波强度"]')?.value==='80'&&restored?.filterTuning.wdp.curveVersion===2});
 document.querySelector<HTMLInputElement>('[aria-label="滤波高级模式"]')!.click();await delay(200);
 checks.push({name:'real-backend-advanced-matches-strength',pass:document.querySelector<HTMLInputElement>('[aria-label="参考速度"]')?.value===String(levelValues(80,'wdp').reference_speed)&&restored?.filterTuning.wdp.values.strength_limit===levelValues(80,'wdp').strength_limit});
 document.querySelector('.filter-tuning')!.scrollIntoView({block:'start'});await delay(250);await request('test.capture',{name:'v03-real-filter-advanced'});
 location.hash='mapping';await delay(400);
 const fullIds=['L3','R3','PS','Mute','FnL','FnR'];
 const controls=fullIds.map(id=>document.querySelector<SVGGraphicsElement>(`.input-side [data-control="${id}"]`));
 checks.push({name:'real-dse-extra-controls-present',pass:controls.every(Boolean)});
 const boxes=[...document.querySelectorAll<SVGGraphicsElement>('.input-side .control-layout [data-control]')].map(e=>{const surface=e.matches('circle')?e:e.querySelector('.control-surface')!;return {id:e.dataset.control,circle:surface.tagName.toLowerCase()==='circle',b:surface.getBoundingClientRect()}});
 const intersections=boxes.flatMap((a,i)=>boxes.slice(i+1).filter(b=>{if(['L3,LS','R3,RS'].includes([a.id,b.id].sort().join(',')))return false;if(a.circle&&b.circle)return Math.hypot((a.b.left+a.b.right-b.b.left-b.b.right)/2,(a.b.top+a.b.bottom-b.b.top-b.b.bottom)/2)<(a.b.width+b.b.width)/2-1;if(a.circle||b.circle){const c=a.circle?a:b,r=a.circle?b:a,x=(c.b.left+c.b.right)/2,y=(c.b.top+c.b.bottom)/2;return Math.hypot(x-Math.max(r.b.left,Math.min(r.b.right,x)),y-Math.max(r.b.top,Math.min(r.b.bottom,y)))<c.b.width/2-1}return Math.min(a.b.right,b.b.right)-Math.max(a.b.left,b.b.left)>1&&Math.min(a.b.bottom,b.b.bottom)-Math.max(a.b.top,b.b.top)>1}).map(b=>[a.id,b.id]));
 checks.push({name:'real-dse-default-controls-do-not-overlap',pass:intersections.length===0,intersections});
 await request('test.capture',{name:'v03-real-dse-layout'});location.hash='home';await delay(200);
 const live=new URLSearchParams(location.search).has('live-test');
 if(live)await request('service.start',{id,revision:saved.revision,feedback:false},300000);else {
 let observed:any;for(let i=0;i<100;i++){observed=await request<any>('service.status',{});if(observed.state==='preview'&&observed.input)break;await delay(100)}
 checks.push({name:'automatic-monitor-before-apply',pass:observed.state==='preview'&&!!observed.input});
 const monitor=await request<any>('service.monitor',{deviceKey:device.Key},60000);
 const same=await request<any>('service.monitor',{deviceKey:device.Key},60000);
 checks.push({name:'monitor-without-mapping-idempotent',pass:monitor.pid===same.pid&&same.state!=='running'});
 }
 let st:any;for(let i=0;i<120;i++){await delay(100);st=await request('service.status',{});if(st.input)break;if(st.state==='exited')throw Error(JSON.stringify(st))}
 checks.push({name:'production-input-preview',pass:!!st.input,instance:st.input?.instance,input:st.input});
 await request('test.capture',{name:'integration-workbench'});
 if(live){
 const observations:unknown[]=[];let last='',captured=false,downAt=0,longReleased=false,quietAt=0;const until=performance.now()+600000;
 while(performance.now()<until){await delay(100);const state=await request<any>('service.status',{});if(state.state==='exited')break;
 const input=state.input,mark=JSON.stringify([input?.presses,input?.buttons]);if(mark!==last){last=mark;observations.push({utc:new Date().toISOString(),input,visualCrossDown:document.querySelector('.device-stage [data-control="Cross"]')?.classList.contains('physically-down')});}
 if(input?.buttons[0]){quietAt=0;if(!downAt)downAt=performance.now();}
 else {if(downAt&&performance.now()-downAt>=300)longReleased=true;downAt=0;if(!quietAt)quietAt=performance.now();}
 if(!captured&&document.querySelector('.device-stage [data-control="Cross"].physically-down')){captured=true;await request('test.capture',{name:'physical-cross-down'});}
 if((input?.presses?.[0]??0)>=4&&longReleased&&quietAt&&performance.now()-quietAt>=1500)break;
 }
 checks.push({name:'physical-input-and-visual-observation',pass:captured,observations});
 checks.push({name:'real-session-final-status',pass:true,status:await request('service.status',{logs:true})});
 }
 const stop=await request<any>('service.stop',{},30000);checks.push({name:'normal-stop',pass:stop.state==='exited',status:stop});
 if(!live){const restarted=await request<any>('service.preview',{deviceKey:device.Key},60000);await delay(1000);sessionStorage.setItem('mapper-integration-resume',JSON.stringify({checks,pid:restarted.pid}));location.reload();return;}
 await request('test.complete',{checks,failures:checks.filter((c:any)=>!c.pass)});
 }catch(e){await request('service.stop',{},30000).catch(()=>{});await request('test.complete',{checks,error:String(e)});await request('test.close');}}
void run();
