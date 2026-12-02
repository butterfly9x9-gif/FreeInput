import {request} from '../bridge';
import {createRoot} from 'react-dom/client';
import {LanguageSettings} from './LanguageSettings';
import {ControllerSupport} from './ControllerSupport';
import {controllerSupport} from './controllerSupportData';
import {ThemeSettings,applyTheme} from './Theme';
import {setLanguage,readLanguage} from './i18n';
const wait=()=>new Promise(r=>setTimeout(r,200));
const checks:{name:string;pass:boolean;detail?:unknown}[]=[];
const check=(name:string,pass:boolean,detail?:unknown)=>checks.push({name,pass,detail});
function chinese(root:Element){const out=new Set<string>(),walker=document.createTreeWalker(root,NodeFilter.SHOW_TEXT);let node;while(node=walker.nextNode()){const parent=node.parentElement;if(!parent||parent.closest('[translate=no],[data-translate=no],pre,textarea,option')||!parent.getClientRects().length)continue;const text=node.textContent?.trim()??'';if(/[\u3400-\u9fff]/.test(text)&&!['新配置','新配置 · 当前草稿'].includes(text))out.add(text)}return [...out]}
async function run(){try{
 await wait();await request('test.viewport',{width:1440,height:1000,scale:1});
 setLanguage('zh-CN');await wait();
 const navigationGeometry=()=>[...document.querySelectorAll('.navigation>a')].map(a=>{const icon=a.querySelector('svg')!,r=a.getBoundingClientRect(),s=icon.getBoundingClientRect();return {href:a.getAttribute('href'),x:r.x,y:r.y,w:r.width,h:r.height,iconX:s.x,iconY:s.y,iconW:s.width,iconH:s.height,shape:icon.innerHTML}});
 const chineseNavigation=navigationGeometry();
 window.__freeinputSystemLanguage='en-US';setLanguage('system');await wait();
 check('English preserves every sidebar icon and layout',JSON.stringify(navigationGeometry())===JSON.stringify(chineseNavigation),{chinese:chineseNavigation,english:navigationGeometry()});
 check('all sidebar icons retain 20px size',navigationGeometry().every(a=>a.iconW===20&&a.iconH===20));
 check('system language resolves to English',document.documentElement.lang==='en'&&document.querySelector('main')?.getAttribute('aria-label')==='Dashboard');
 for(const page of ['home','mapping','gyro','touch','profiles','diagnostics']){
  location.hash=page;await wait();const main=document.querySelector('main')!;
  check(page+' visible UI is English',chinese(main).length===0,chinese(main));
  check(page+' content fits viewport',document.documentElement.scrollWidth<=innerWidth+1,{width:innerWidth,scroll:document.documentElement.scrollWidth});
  if(['home','gyro','touch'].includes(page))await request('test.capture',{name:'english-'+page});
 }
 location.hash='gyro';await wait();let mode=document.querySelector<HTMLSelectElement>('select[aria-label="Gyro mode"]');
 check('English gyro selector exists',!!mode);
 if(mode){mode.value='姿态';mode.dispatchEvent(new Event('change',{bubbles:true}));await wait();mode=document.querySelector<HTMLSelectElement>('select[aria-label="Gyro mode"]');check('translated selection keeps model enum and activates gesture',mode?.value==='姿态'&&!!document.querySelector('.posture-row'));check('gesture UI English',chinese(document.querySelector('main')!).length===0,chinese(document.querySelector('main')!));}
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:0;z-index:10000;overflow:auto;padding:32px;background:var(--background);color:var(--foreground)';document.body.append(area);const root=createRoot(area);
 root.render(<><LanguageSettings/><ThemeSettings theme="dark" setTheme={applyTheme}/><ControllerSupport/></>);await wait();
 check('support table is collapsed by default',!area.querySelector('details')?.open);
 check('one row per supported entry, five columns',area.querySelectorAll('tbody tr').length===controllerSupport.length&&area.querySelectorAll('thead th').length===5);
 const details=area.querySelector('details')!;details.open=true;await wait();
 check('support table fully translated',chinese(area).length===0,chinese(area));
 await request('test.capture',{name:'english-settings-table'});
 const language=area.querySelector<HTMLSelectElement>('select[aria-label="Interface language"]')!;language.value='zh-CN';language.dispatchEvent(new Event('change',{bubbles:true}));await wait();
 check('explicit Chinese overrides English system',readLanguage()==='zh-CN'&&document.documentElement.lang==='zh-CN');
 setLanguage('en');await wait();check('preference persisted',localStorage.getItem('freeinput.settings.language.v1')==='en');
 await request('test.viewport',{width:960,height:780,scale:1});await wait();check('narrow support table scrolls within its own container',area.querySelector('.support-table-scroll')!.clientWidth<area.querySelector('table')!.scrollWidth&&area.scrollWidth<=area.clientWidth+1);
 check('collapsed navigation retains all icons',navigationGeometry().every(a=>a.iconW===20&&a.iconH===20));
 await request('test.capture',{name:'english-settings-narrow'});
 root.unmount();area.remove();setLanguage('zh-CN');
 }catch(error){check('language review exception',false,String(error))}
 await request('test.complete',{suite:'language-and-support',checks});await request('test.close');
}
void run();
