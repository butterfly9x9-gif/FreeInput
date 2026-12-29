const fs=require('fs'),path=require('path'),http=require('http'),assert=require('assert');const req=require('module').createRequire(path.resolve('frontend/spike/package.json'));const {chromium}=require(process.env.FREEINPUT_PLAYWRIGHT_MODULE||'playwright');
(async()=>{const root=path.resolve('build/responsive-review/app');fs.mkdirSync(root,{recursive:true});await req('esbuild').build({stdin:{contents:`import React from 'react';import{createRoot}from'react-dom/client';import{AppShell}from'./src/product/AppShell';import{devices}from'./src/product/model';window.testDevices=devices;createRoot(document.getElementById('root')).render(<AppShell/>);`,loader:'tsx',resolveDir:path.resolve('frontend/spike')},bundle:true,outfile:root+'/app.js',platform:'browser',tsconfig:'frontend/spike/tsconfig.json',alias:{'@':path.resolve('frontend/spike/src')},define:{'import.meta.env.MODE':'"verification"'},loader:{'.svg':'dataurl'}});fs.copyFileSync('frontend/spike/dist/assets/'+fs.readdirSync('frontend/spike/dist/assets').find(n=>n.endsWith('.css')),root+'/app.css');fs.writeFileSync(root+'/index.html','<html class="dark" data-theme="dark"><meta charset="utf-8"><link rel="stylesheet" href="app.css"><div id="root"></div><script src="app.js"></script>');const server=http.createServer((req,res)=>{const file=path.join(root,decodeURI(req.url.split('?')[0]==='/'?'/index.html':req.url.split('?')[0]));if(!file.startsWith(root)||!fs.existsSync(file)){res.writeHead(404);return res.end()}res.setHeader('Content-Type',file.endsWith('.js')?'application/javascript':file.endsWith('.css')?'text/css':file.endsWith('.svg')?'image/svg+xml':'text/html');res.end(fs.readFileSync(file))});await new Promise(r=>server.listen(0,'127.0.0.1',r));const b=await chromium.launch({headless:true,channel:'msedge'});try{const p=await b.newPage({viewport:{width:1088,height:748}});p.on('pageerror',console.error);await p.goto('http://127.0.0.1:'+server.address().port+'/?main-review=1');await p.waitForTimeout(900);fs.mkdirSync('build/responsive-review',{recursive:true});for(const size of [{width:1088,height:948},{width:1280,height:1000},{width:1600,height:900},{width:1920,height:1080},{width:2560,height:1440}]){
 await p.setViewportSize(size);
 for(const page of ['home','gyro','mapping','touch','profiles','diagnostics','settings']){
  await p.evaluate(page=>location.hash=page,page);await p.waitForTimeout(250);
  assert(await p.locator('main').evaluate(e=>e.scrollWidth<=e.clientWidth+1),page+' no horizontal page overflow');
  if(page==='home')assert.equal(await p.locator('.workbench-studio').evaluate(e=>getComputedStyle(e).gridTemplateColumns.split(' ').length),2);
  if(page==='gyro'){
   for(const focus of ['processing','motion']){
    await p.locator(focus==='processing'?'.aim-processing summary':'.aim-main summary').first().click();await p.waitForTimeout(150);
    assert.equal(await p.locator('.aim-workspace').evaluate(e=>getComputedStyle(e).gridTemplateColumns.split(' ').length),2);
    assert(await p.locator('.aim-focus-panel:not([open])').evaluate(e=>{const a=e.getBoundingClientRect(),b=e.querySelector('summary').getBoundingClientRect();return b.left>=a.left&&b.right<=a.right&&b.bottom<=a.bottom+1}), 'Collapsed aim summary inside card');
    await p.screenshot({path:`build/responsive-review/gyro-${focus}-${size.width}.png`});
   }
  }
  if(page==='mapping'){
   assert.equal(await p.getByRole('radio',{name:'监看',exact:true}).count(),0);
   assert.equal(await p.getByRole('button',{name:'重新连接输入',exact:true}).count(),0);

   await p.locator('[data-entity="Cross"]').first().click();
   if(await p.locator('.relation-card').count()===0){await p.getByRole('button',{name:'＋ 新映射',exact:true}).click();await p.locator('.mapping-choice-scroll button').filter({hasText:/^A/}).first().click();}
   await p.locator('.relation-mode button').first().click();await p.waitForTimeout(250);
   if(!await p.locator('.mapping-composer[open]').count())await p.locator('.mapping-composer>summary').click();
   await p.locator('main').evaluate(e=>e.scrollTop=0);
   if(size.width===1088){const summary=p.locator('.output-side .mapping-panel-content');assert(await summary.evaluate(e=>e.scrollHeight<=e.clientHeight+1),'At minimum window a single row plus source and action must fit without scrolling');}
   const sizes=await p.locator('main').evaluate(e=>({h:e.clientHeight,s:e.scrollHeight}));assert(sizes.s<=sizes.h+2,'Button settings must fit without global scrolling '+JSON.stringify({size,sizes}));
   const panel=p.locator('.input-side .mapping-panel-content');await panel.evaluate(e=>e.scrollTop=0);await panel.hover();await p.mouse.wheel(0,300);await p.waitForTimeout(200);assert(await panel.evaluate(e=>e.scrollTop>0),'Expanded input responds to wheel');
   assert(await p.locator('.input-side').evaluate(e=>Math.abs(e.getBoundingClientRect().height-e.closest('.focus-workspace').getBoundingClientRect().height)<2),'Expanded pane fills assigned height after scrolling');await p.screenshot({path:`build/responsive-review/mapping-${size.width}.png`});
   if(size.width===1088){await p.getByRole('combobox',{name:'触发行为',exact:true}).click();await p.getByRole('option',{name:'长按',exact:true}).click();await p.waitForTimeout(150);assert(await p.locator('main').evaluate(e=>e.scrollHeight<=e.clientHeight+2),'Advanced button settings use local scrolling');await p.getByRole('combobox',{name:'触发行为',exact:true}).click();await p.getByRole('option',{name:'普通按压',exact:true}).click();}

  }
 }
}
await p.evaluate(()=>location.hash='home');await p.waitForTimeout(250);await p.evaluate(()=>{const d=window.testDevices.find(d=>d.id==='dse');d.gyro=false;d.touch=false;});for(const page of ['gyro','touch']){await p.evaluate(page=>location.hash=page,page);await p.waitForTimeout(200);assert.equal(await p.locator('.capability-notice[role=alert]').count(),1);assert((await p.locator('.capability-notice').innerText()).includes(page==='gyro'?'空间运动':'触摸板'));}console.log('RESPONSIVE_PASS: seven pages at five window sizes; horizontal layout, aim containment, input wheel and button settings without page scroll');}finally{await b.close();server.close()}})().catch(e=>{console.error(e);process.exit(1)});
