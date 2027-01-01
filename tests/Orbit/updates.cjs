// Real Orbit DOM with a local, message-only update host.
const {chromium}=require('playwright')
const assert=require('node:assert/strict')
const path=require('node:path'),fs=require('node:fs')
const web=path.resolve(process.argv[2]||path.join(__dirname,'../../frontend/Orbit/Web'))
const shots=process.argv[3]
async function check(browser,width,height){
  const page=await browser.newPage({viewport:{width,height},reducedMotion:'reduce'})
  page.setDefaultTimeout(5000)
  const errors=[]
  page.on('pageerror',e=>errors.push(e.message))
  await page.route('**/*',route=>{
    const url=new URL(route.request().url()),file=path.resolve(web,url.pathname.slice(1))
    return url.origin==='https://appassets.local'&&file.startsWith(web+path.sep)&&fs.existsSync(file)
      ?route.fulfill({path:file}):route.abort()
  })
  await page.addInitScript(()=>{
    const host=window.chrome.webview=new EventTarget()
    window.orbitUpdates=true
    window.freeInputMapping={revision:0,document:null}
    window.commands=[]
    const emit=data=>host.dispatchEvent(new MessageEvent('message',{data}))
    const state={current:'v0.2.1',installed:false,automatic:true,preview:false,phase:'idle'}
    window.updateStatus=patch=>emit({type:'freeinput-updates',state:Object.assign(state,patch)})
    host.postMessage=req=>{
      if(req.type==='freeinput-mapping')return setTimeout(()=>emit({type:req.type,id:req.id,revision:req.revision+1,
        document:req.document,pending:[],issues:{},checks:[]}),20)
      if(req.type!=='freeinput-updates')return
      commands.push(req.command)
      if(req.command==='state')return updateStatus({})
      if(req.command==='disable')return updateStatus({automatic:false})
      if(req.command==='preview')return updateStatus({preview:true,version:null,notify:false,phase:'idle',notes:null})
      if(req.command==='download')return updateStatus({phase:'downloading',percent:56})
      if(req.command==='cancel')return updateStatus({phase:'available'})
      if(req.command==='skip')return updateStatus({phase:'skipped',notify:false,version:null,notes:null})
    }
  })
  const status=patch=>page.evaluate(p=>updateStatus(p),patch)
  const click=selector=>page.locator(selector).click()
  const cmd=name=>click('[data-command='+name+']')
  await page.goto('https://appassets.local/index.html?v=mapping&page=home&touchLayout=folio')
  await page.evaluate(()=>changeMode('in'))
  await status({phase:'available',notify:true,version:'v0.2.2',size:120000000,
    notes:'支持在程序内检查更新，安装后保留原有配置和行为记忆。\n改进操作层的切换体验。'})
  assert.equal(await page.locator('#settings[data-update]').count(),1)
  assert.equal(await page.locator('#overlay[open]').count(),0)
  await click('#settings')
  await page.locator('#overlay').evaluate(el=>el.getAnimations().forEach(a=>a.finish()))
  assert.ok(await page.locator('#overlay').evaluate(el=>el.scrollHeight<=el.clientHeight+1))
  if(shots)await page.screenshot({path:path.join(shots,'settings-'+width+'.png')})
  await click('[data-updates]')
  if(shots)await page.screenshot({path:path.join(shots,'offer-'+width+'.png')})
  await cmd('download')
  assert.equal(await page.locator('progress[aria-label=下载进度]').evaluate(el=>el.value),56)
  await cmd('cancel')
  await click('[data-auto]')
  await page.selectOption('.updatePanel select','preview')
  assert.equal(await page.locator('#settings[data-update]').count(),0)
  await cmd('check')
  await status({version:'v0.2.2-beta.13',phase:'available',installed:true,notify:true,notes:'<b>unchanged</b>'+'新版改进。'.repeat(120)})
  assert.equal(await page.locator('.updatePanel p b').count(),0)
  await cmd('skip')
  await cmd('check')
  await status({phase:'ready',notify:true,version:'v0.2.2-beta.13',notes:'<b>unchanged</b>'+'新版改进。'.repeat(120)})
  await page.evaluate(()=>document.querySelector('#mappingTools').setAttribute('data-live',''))
  assert.equal(await page.locator('[data-command=install]').isDisabled(),true)
  await page.evaluate(()=>document.querySelector('#mappingTools').removeAttribute('data-live'))
  await cmd('install')
  assert.deepEqual(await page.evaluate(()=>commands),['state','download','cancel','disable','preview','check','skip','check','install'])
  assert.ok(await page.locator('.updatePanel').evaluate(p=>p.scrollWidth<=p.clientWidth))
  await click('[data-update-back]')
  assert.equal(await page.locator('[data-updates]').count(),1)
  assert.deepEqual(errors,[])
  await page.close()
}
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true})
  try{for(const [w,h] of [[1280,800],[1680,960]])await check(browser,w,h)}
  finally{await browser.close()}
  console.log('PASS: updates, badge, no forced popup, download, channel, skip, mapping lock, inert release notes')
})().catch(e=>{console.error(e);process.exitCode=1})
