import {request} from '../bridge';
const wait=()=>new Promise(r=>setTimeout(r,350));
export async function reviewResponsive(check:(name:string,pass:boolean)=>void){
 const originalClose=await request<{behavior:string}>('service.window-close-settings');
 try{for(const behavior of ['minimize','exit','ask']){await request('service.window-close-settings',{behavior});check('native close settings round trip '+behavior,(await request<{behavior:string}>('service.window-close-settings')).behavior===behavior)}}finally{await request('service.window-close-settings',{behavior:originalClose.behavior})}
 for(const [width,height] of [[900,900],[1280,720],[1600,1000],[1920,1080],[2560,1080],[1920,1200]]){
  await request('test.viewport',{width,height,scale:1});location.hash='home';await wait();
  const main=document.getElementById('main-content')!;
  const studio=main.querySelector<HTMLElement>('.workbench-studio')!;
  check(`home has no redundant headings ${width}`,!main.querySelector('h1')&&!main.querySelector('.eyebrow'));
  check(`home fits width ${width}x${height}`,main.scrollWidth<=main.clientWidth+2);
  check(`home information remains prominent ${width}`,!!studio.querySelector('.source-connection')&&studio.querySelector('.source-route')!.getBoundingClientRect().top<studio.querySelector('.device-stage-content')!.getBoundingClientRect().top);
  check(`no page-level status or onboarding ${width}`,!main.querySelector('.workspace-statusbar,.help-inline'));
  check(`reconnect is in layout tools ${width}`,!main.textContent?.includes('会话状态：'));
  const source=studio.querySelector('.device-stage')!.getBoundingClientRect(),config=studio.querySelector('.workspace-card')!.getBoundingClientRect();
  check(`home responsive columns ${width}`,width===900?config.top>=source.bottom:config.left>=source.right);
  check(`home uses available content width ${width}`,Math.abs(studio.getBoundingClientRect().width-(main.clientWidth-parseFloat(getComputedStyle(main).paddingLeft)-parseFloat(getComputedStyle(main).paddingRight)))<3);
  const art=studio.querySelector<SVGSVGElement>('.control-layout')!,box=art.viewBox.baseVal,rect=art.getBoundingClientRect();
  check(`home controller keeps aspect ${width}`,Math.abs(rect.width/rect.height-box.width/box.height)<.02&&rect.width/box.width<=1.501);
  check(`home canvas uses its full frame ${width}`,Math.abs(rect.width-art.parentElement!.clientWidth)<3);
  if(width===2560)check('ultrawide content fills width without blank margins',parseFloat(getComputedStyle(main).paddingLeft)<=36&&parseFloat(getComputedStyle(main).paddingRight)<=36);
  if(width===1920&&height===1080||width===900)await request('test.capture',{name:`responsive-home-${width}`});
  location.hash='mapping';await wait();
  const mapping=document.getElementById('main-content')!;check(`mapping has no page heading ${width}`,!mapping.querySelector('h1'));check(`mapping fits width ${width}x${height}`,mapping.scrollWidth<=mapping.clientWidth+2);
  const panes=[...document.querySelectorAll('.focus-workspace .mapping-side')].map(e=>e.getBoundingClientRect());
  check(`mapping panels have usable space ${width}`,panes.length===2&&panes.every(p=>p.width>=150&&p.height>=180));
  for(const page of ['gyro','touch','profiles','diagnostics','settings']){location.hash=page;await wait();const content=document.getElementById('main-content')!;check(`${page} fits width ${width}x${height}`,content.scrollWidth<=content.clientWidth+2);check(`${page} has no redundant page heading ${width}`,!content.querySelector('h1'));const titles=[...content.querySelectorAll<HTMLElement>('.card-title')].filter(e=>e.getClientRects().length);check(`${page} uses consistent card titles ${width}`,titles.every(e=>getComputedStyle(e).fontSize==='18px'&&getComputedStyle(e).fontWeight==='600'));if(page==='gyro')check(`gyro has one title per group ${width}`,!content.querySelector('.aim-focus-panel .card-title'));if(width===1920&&height===1080)await request('test.capture',{name:'hierarchy-'+page})}
 }
 location.hash='home';await wait();await request('test.window',{width:1200,height:800});await wait();
 const normal=await request('window.state') as {uiScale:number};
 const normalViewport={width:innerWidth,height:innerHeight};
 const normalNav=document.querySelector('.navigation')!.getBoundingClientRect().width*normal.uiScale;
 const normalFont=parseFloat(getComputedStyle(document.querySelector('.navigation a')!).fontSize)*normal.uiScale;
 await request('window.toggleMaximize');await wait();
 const maximized=await request('window.state') as {uiScale:number};
 check('native maximize preserves readable scale',maximized.uiScale===1&&normal.uiScale===1);
 check('sidebar remains readable at native maximize',document.querySelector('.navigation')!.getBoundingClientRect().width*maximized.uiScale>=normalNav);
 check('sidebar typography remains stable',parseFloat(getComputedStyle(document.querySelector('.navigation a')!).fontSize)*maximized.uiScale===normalFont);
 check('maximize exposes more workspace',innerWidth>normalViewport.width&&innerHeight>normalViewport.height);
 check('native maximize updates window state',(await request('window.state') as {maximized:boolean}).maximized);
 const main=document.getElementById('main-content')!;check('maximized home stays inside viewport',main.scrollWidth<=main.clientWidth+2&&document.querySelector('.savebar')!.getBoundingClientRect().bottom<=innerHeight+1);
 await request('test.capture',{name:'responsive-native-maximized'});
 await request('window.toggleMaximize');await wait();check('restoring window restores scale',Math.abs((await request('window.state') as {uiScale:number}).uiScale-normal.uiScale)<.01);await request('test.viewport',{width:1440,height:1000,scale:1});
}
