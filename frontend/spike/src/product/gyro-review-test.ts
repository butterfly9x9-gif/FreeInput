import {request} from '../bridge';
import {publishInputSnapshot} from './InputMonitor';
import {initial,parseDraft,devices} from './model';
import {levelValues,migrateFilterTuning,validFilterTuning,filterFields} from './filterModel';
import legacyCurves from '../../../service/filter-strength-families-v1.json';
const wait=()=>new Promise(r=>setTimeout(r,400));
async function run(){const checks:{name:string;pass:boolean}[]=[];const check=(name:string,pass:boolean)=>checks.push({name,pass});try{
 await wait();location.hash='gyro';await wait();await request('test.viewport',{width:1500,height:1000,scale:1});await wait();
 const mode=document.querySelector<HTMLSelectElement>('[aria-label="陀螺仪模式"]')!;
 check('four-modes',mode.options.length===4);check('default-acceleration-off',initial.aim.simple.curve==='Off');
 const legacy=structuredClone(initial);legacy.aim.simple.curve='Concave';legacy.aim.simple.accelGain=3;check('legacy-curve-preserved',parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft:legacy})).aim.simple.curve==='Concave');
 mode.value='简单';mode.dispatchEvent(new Event('change',{bubbles:true}));await wait();
 check('enabled-simple',mode.value==='简单');
 devices.find(d=>d.id===initial.device)!.clutchControls=[{id:'L1',label:'左肩键',kind:'button',unipolar:false},{id:'L2_analog',label:'左扳机',kind:'axis',unipolar:true}];
 const select=async(label:string,value:string)=>{const el=document.querySelector<HTMLSelectElement>(`[aria-label="${label}"]`)!;el.value=value;el.dispatchEvent(new Event('change',{bubbles:true}));await wait();};
 await select('陀螺仪启停方式','hold_off');await select('启停输入','L1');
 check('clutch-button-has-no-axis-settings',!document.querySelector('[aria-label="启停触发阈值"]'));
 await select('陀螺仪启停方式','toggle');await select('启停输入','L2_analog');
 check('clutch-axis-hysteresis-visible',!!document.querySelector('[aria-label="启停触发阈值"]')&&!!document.querySelector('[aria-label="启停释放阈值"]'));
 check('clutch-axis-unipolar-default',document.querySelector<HTMLSelectElement>('[aria-label="启停轴范围"]')!.value==='unipolar');
 document.querySelector('.gyro-clutch')!.scrollIntoView({block:'start'});await wait();await request('test.capture',{name:'gyro-clutch-axis'});
 const fixture=structuredClone(initial);fixture.gyroClutch={mode:'toggle',input:'L2_analog',unipolar:true,direction:1,press:.5,release:.4};
 check('clutch-save-load-contract',JSON.stringify(parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft:fixture})).gyroClutch)===JSON.stringify(fixture.gyroClutch));
 await select('陀螺仪启停方式','hold_on');check('clutch-hold-on-selected',document.querySelector<HTMLSelectElement>('[aria-label="陀螺仪启停方式"]')!.value==='hold_on');

 publishInputSnapshot({device:initial.device,origin:'backend',buttons:[],sticks:{},triggers:[0,0],gyro:[0,0,0],orientation:[Math.cos(.4),0,Math.sin(.4),0]});await wait();
 const before=document.querySelector<HTMLElement>('.motion-controller')!.style.transform;await wait();check('pose-holds-at-zero-rate',before.startsWith('matrix3d')&&document.querySelector<HTMLElement>('.motion-controller')!.style.transform===before);
 await request('test.capture',{name:'gyro-four-modes-motion'});
 document.querySelector<HTMLElement>('.aim-processing summary')!.click();await wait();
 check('outer-scroll-only',getComputedStyle(document.querySelector('.aim-processing section.panel')!).maxHeight==='none');
 check('summary-target-details',document.querySelector('.aim-main summary')!.textContent!.includes('counts / 360'));
 for(const family of ['original','window','joint'] as const)for(const kind of ['wdp','combined','peak'] as const){
  const old=legacyCurves.families[family][kind][100],current=levelValues(20,kind,family);
  check(`filter-${family}-${kind}-20-equals-old-100`,Object.entries(old).every(([k,v])=>current[k as keyof typeof current]===v));
 }
 const oldTuning=Object.fromEntries(['wdp','combined','peak'].map(k=>[k,{advanced:false,curveVersion:1,level:100,custom:false,values:legacyCurves.families.original.wdp[100]}]));
 const migrated=migrateFilterTuning(oldTuning,'WDP');
 check('legacy-filter-parameters-preserved',validFilterTuning(migrated)&&migrated.wdp.level===20&&migrated.wdp.custom&&migrated.wdp.values.strength_limit===oldTuning.wdp.values.strength_limit);
 const filterLabel=[...document.querySelectorAll('label')].find(l=>l.textContent==='滤波类型')!;
 const filterChoice=document.getElementById(filterLabel.htmlFor)!;filterChoice.scrollIntoView({block:'center'});filterChoice.click();await wait();
 [...document.querySelectorAll<HTMLElement>('[role="option"]')].find(o=>o.textContent?.trim()==='WDP')!.click();await wait();
 const level=document.querySelector<HTMLInputElement>('[aria-label="滤波强度"]')!;
 Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value')!.set!.call(level,'20');level.dispatchEvent(new Event('input',{bubbles:true}));await wait();
 document.querySelector<HTMLInputElement>('[aria-label="滤波高级模式"]')!.click();await wait();
 check('slider-advanced-parameter-equivalence',filterFields.slice(0,10).every(([k,label])=>Number(document.querySelector<HTMLInputElement>(`[aria-label="${label}"]`)!.value)===levelValues(20,'wdp')[k]));

 await request('test.capture',{name:'gyro-processing-summary'});
 mode.value='关闭';mode.dispatchEvent(new Event('change',{bubbles:true}));await wait();check('off-disables-processing',document.querySelector<HTMLFieldSetElement>('.aim-processing fieldset')!.disabled);
 check('off-disables-custom-choices',[...document.querySelectorAll<HTMLButtonElement>('.aim-processing button[role="combobox"]')].every(b=>b.disabled));
 publishInputSnapshot(null);
 location.hash='home';await wait();const source=document.querySelector<HTMLSelectElement>('#asset-demo-device')!;source.value='hid-lab';source.dispatchEvent(new Event('change',{bubbles:true}));await wait();location.hash='gyro';await wait();
 check('no-gyro-cannot-enable',[...document.querySelector<HTMLSelectElement>('[aria-label="陀螺仪模式"]')!.options].filter(o=>o.value!=='关闭').every(o=>o.disabled));
 await request('test.complete',{checks,failures:checks.filter(c=>!c.pass)});
 }catch(e){await request('test.complete',{checks,error:String(e),failures:[String(e)]});}}
void run().finally(()=>request('test.close'));
