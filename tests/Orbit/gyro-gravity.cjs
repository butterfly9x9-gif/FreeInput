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
    host.postMessage=()=>{}
    window.orbitSources=true
    const emit=data=>host.dispatchEvent(new MessageEvent('message',{data}))
    window.connectSensor=(key,accel,accelRejected)=>{
      const device={key,vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',buttons:17,
        axes:6,hats:1,contacts:2,gyro:true,accel}
      emit({type:'orbit-list',key,state:'已连接',items:[device]})
      emit({type:'orbit-batch',key,frames:[{...device,accelRejected,motionSample:true,
        angular:[0,0,0],gravity:[0,0,0],values:Array(6).fill(0),keys:[],directions:[0],touch:[]}]})
    }
    window.liveSensor=gravity=>emit({type:'freeinput-sensors',report:{state:'paused',gravity}})
  })
  await page.goto('https://appassets.local/index.html?v=gyro-instrument')
  const gyro=page.frameLocator('#detail iframe')
  await gyro.locator('button:visible').filter({hasText:'模式与投影'}).first().click()
  const option=gyro.locator('.mode-choices51 button').filter({hasText:'四元数'})
  const dial=gyro.locator('.mode-card49 .mode-handle52')
  const hint=gyro.locator('#motion-focus .lineHint')
  const dialog=page.locator('dialog.startReview')
  const mode=()=>dial.getAttribute('aria-valuetext')
  assert.equal(await mode(),'简单')
  await page.evaluate(()=>connectSensor('A',true,true))
  await gyro.locator('.mode-choices51 .gravityWarning').waitFor()
  assert.ok(await option.evaluate(b=>+getComputedStyle(b).opacity<.65&&!b.disabled))
  assert.match(await hint.innerText(),/加速度计异常.*简单模式.*可能有误/)
  await option.click()
  assert.match(await dialog.innerText(),/四元数模式[\s\S]*加速度计异常/)
  assert.equal(await mode(),'简单')
  if(shots)await page.screenshot({path:path.join(shots,'gravity-confirm.png')})
  await dialog.getByText('取消',{exact:true}).click()
  await dial.press('ArrowRight')
  await dialog.getByText('仍用四元数').click()
  await gyro.locator('.mode-choices51 .gravityWarning[aria-pressed=true]').waitFor()
  assert.equal(await mode(),'四元数')
  if(shots)await page.screenshot({path:path.join(shots,'gravity-accepted.png')})
  await gyro.locator('.mode-choices51 button').filter({hasText:'简单'}).click()
  await option.click()
  await dialog.waitFor()
  await page.keyboard.press('Escape')
  await dialog.waitFor({state:'detached'})
  assert.equal(await mode(),'简单')
  await page.evaluate(()=>connectSensor('B',false,false))
  await hint.filter({hasText:'缺少加速度计'}).waitFor()
  await option.click()
  assert.equal(await mode(),'简单')
  assert.equal(await dialog.count(),0)
  await page.evaluate(()=>connectSensor('C',true,false))
  await gyro.locator('.mode-choices51 .gravityWarning').waitFor({state:'detached'})
  await page.evaluate(()=>liveSensor('unconfirmed'))
  await hint.filter({hasText:'未通过验证'}).waitFor()
  await page.evaluate(()=>liveSensor('verified'))
  await gyro.locator('.mode-choices51 .gravityWarning').waitFor({state:'detached'})
  await option.click()
  assert.equal(await mode(),'四元数')
  assert.equal(await dialog.count(),0)
  assert.deepEqual(errors,[])
  console.log('PASS: quaternion mode warning, cancellation, dial confirmation and device isolation')
}
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true})
  try{await check(browser)}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
