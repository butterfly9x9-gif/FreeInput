// Real Orbit UI + an in-memory host. No physical devices or OS input.
const {chromium}=require('playwright')
const assert=require('node:assert/strict')
const path=require('node:path')
const fs=require('node:fs')
const web=path.resolve(process.argv[2]||path.join(__dirname,'../../frontend/Orbit/Web'))
const shots=process.argv[3]
async function check(browser){
  const page=await browser.newPage({viewport:{width:1444,height:928},reducedMotion:'reduce'})
  page.setDefaultTimeout(4500)
  const errors=[]
  page.on('pageerror',e=>{errors.push(e.message);console.error(e)})
  await page.route('**/*',route=>{
    const url=new URL(route.request().url()),file=path.resolve(web,url.pathname.slice(1))
    return url.origin==='https://appassets.local'&&file.startsWith(web+path.sep)&&fs.existsSync(file)
      ?route.fulfill({path:file}):route.abort()
  })
  await page.addInitScript(()=>{
    const host=window.chrome.webview=new EventTarget()
    const emit=data=>host.dispatchEvent(new MessageEvent('message',{data}))
    window.orbitStartupCheck=true
    window.freeInputMapping={revision:0,document:null}
    const checks=window.checks=[]
    let reply
    window.complete=outcome=>{
      const status={hidHide:{state:'ready'},virtualOutput:{state:'registered',detail:'Ready',usbip:'12.1.30.403'},
        recovery:{state:'clear'},attention:[]}
      if(outcome==='broken'){
        status.hidHide={state:'missing',detail:'未找到 HidHide'}
        status.recovery={state:'pending',detail:'上次会话待恢复'}
        status.attention=['recovery','hidHide']
      }
      if(outcome==='unreadable'){
        status.hidHide={state:'error',detail:'无法读取 HidHide 驱动状态。'}
        status.attention=['hidHide']
      }
      emit({...reply,...(outcome==='error'?{error:'无法检测组件'}:{status})})
    }
    host.postMessage=req=>{
      if(req.type==='freeinput-mapping'){
        // Exercise the actual asynchronous startup save, not a fake open().
        setTimeout(()=>emit({type:req.type,id:req.id,revision:req.revision+1,
          document:req.document,pending:[],issues:{},checks:[]}),25)
      }else if(req.type==='freeinput-maintenance'){
        checks.push(req.action)
        reply={type:req.type,id:req.id}
      }else if(req.type==='freeinput-live')throw new Error('unexpected live command')
    }
  })
  const boot=async()=>{
    await page.goto('https://appassets.local/index.html?v=mapping&page=home&touchLayout=folio')
    await page.waitForFunction(()=>checks.length===1)
    assert.deepEqual(await page.evaluate(()=>checks),['inspect'])
  }
  const report=page.locator('#overlay[open] .driverReport')
  const finish=async state=>page.evaluate(s=>complete(s),state)
  const manual=async()=>{
    await page.evaluate(()=>showOverlay('settings'))
    await page.locator('[data-drivers]').click()
  }
  await boot()
  await finish('ok')
  await page.evaluate(()=>changeMode('in'))
  assert.equal(await report.count(),0)
  assert.deepEqual(await page.evaluate(()=>checks),['inspect'])
  await boot()
  await finish('broken')
  await report.waitFor()
  assert.equal(await report.locator('.driverFlag').count(),2)
  assert.match(await report.innerText(),/上次会话待恢复/)
  if(shots)await page.screenshot({path:path.join(shots,'startup-repair.png')})
  assert.deepEqual(await page.evaluate(()=>checks),['inspect'])
  await report.locator('[data-maintenance=inspect]').click()
  await finish('ok')
  assert.equal(await report.locator('.driverFlag').count(),0)
  await page.locator('#overlay [data-close]').click()
  await page.evaluate(()=>changeMode('in'))
  assert.deepEqual(await page.evaluate(()=>checks),['inspect','inspect'])
  await boot()
  await finish('unreadable')
  await report.waitFor()
  assert.match(await report.innerText(),/无法读取 HidHide 驱动状态/)
  await page.locator('#overlay [data-close]').click()
  await page.evaluate(()=>changeMode('in'))
  assert.equal(await report.count(),0)
  assert.deepEqual(await page.evaluate(()=>checks),['inspect'])
  await boot()
  await finish('error')
  assert.match(await report.innerText(),/无法检测组件/)
  await boot()
  await manual()
  await finish('broken')
  assert.equal(await report.locator('.driverFlag').count(),2)
  assert.deepEqual(await page.evaluate(()=>checks),['inspect'])
  await boot()
  await page.evaluate(()=>showOverlay('library'))
  await finish('broken')
  assert.equal(await report.count(),0)
  await page.locator('#overlay [data-close]').click()
  await report.waitFor()
  assert.deepEqual(await page.evaluate(()=>checks),['inspect'])
  assert.deepEqual(errors,[])
  console.log('PASS: automatic read-only inspection, healthy launch, missing drivers, recovery, retry, failure, manual and deferred navigation')
}
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true})
  try{await check(browser)}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
