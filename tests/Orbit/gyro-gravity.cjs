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
    window.calibrationRequests=[]
    host.postMessage=msg=>{if(msg?.cmd==='calibrate')calibrationRequests.push(msg)}
    window.orbitSources=true
    const emit=data=>host.dispatchEvent(new MessageEvent('message',{data}))
    window.connectSensor=(key,accel,accelRejected)=>{
      const device={key,vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',buttons:17,
        axes:6,hats:1,contacts:2,gyro:true,accel}
      emit({type:'orbit-list',key,state:'已连接',items:[device]})
      emit({type:'orbit-batch',key,frames:[{...device,accelRejected,motionSample:true,
        angular:[0,0,0],gravity:[0,0,0],values:Array(6).fill(0),keys:[],directions:[0],touch:[]}]})
    }
    window.publishCalibration=(calibration,gyroBiasDps)=>emit({type:'orbit-batch',key:'A',frames:[{
      buttons:17,axes:6,hats:1,contacts:2,gyro:true,accel:true,motionSample:true,angular:[0,.12,0],gravity:[0,9.81,0],measurementNs:performance.now()*1e6,
      values:[0,0,0,0,-1,0],keys:[],directions:[0],touch:[],calibration,gyroBiasDps,
      gyroActive:true,triggerActive:[0,1],calibrationSamples:gyroBiasDps?301:0
    }]})
    window.liveSensor=gravity=>emit({type:'freeinput-sensors',report:{state:'paused',gravity}})
  })
  await page.goto('https://appassets.local/index.html?v=gyro-instrument')
  await page.evaluate(()=>connectSensor('A',true,false))
  const gyro=page.frameLocator('#detail iframe')
  await gyro.locator('button:visible').filter({hasText:'原始六轴'}).first().click()
  await page.evaluate(()=>{
    connectSensor('A',true,false)
    window.currentPhase='observing'
    window.publish=setInterval(()=>publishCalibration(currentPhase,currentPhase==='ready'?[0,.1,0]:undefined),40)
  })
  const calibrate=gyro.locator('button.calibrate:visible')
  await gyro.locator('.status:visible').filter({hasText:'自动校准中'}).first().waitFor()
  if(!await calibrate.isVisible())await gyro.locator('button:visible').filter({hasText:'监看工具'}).first().click()
  await calibrate.click()
  await page.waitForFunction(()=>calibrationRequests.length===1)
  assert.equal(await page.evaluate(()=>calibrationRequests[0].type),'freeinput-live')
  await page.evaluate(()=>{window.currentPhase='collecting'})
  await gyro.locator('button.calibrate:disabled:visible').waitFor()
  await page.evaluate(()=>{window.currentPhase='ready'})
  await gyro.locator('.status:visible').filter({hasText:'已校准'}).first().waitFor()
  assert.equal(await calibrate.isEnabled(),true)
  const active=await page.evaluate(()=>{
    clearInterval(window.publish)
    const m=sourceModel.sample({order:[],directions:[],kind:'DSE'},{
      gyro:true,gyroActive:true,triggerActive:[0,1],angular:[0,.12,0],values:[0,0,0,0,-1,0],keys:[],directions:[],touch:[]})
    paintSample(m)
    return ['陀螺仪','LT','RT'].map(id=>{
      const el=document.createElement('button')
      el.className=id==='陀螺仪'?'gyro':'travel'
      el.dataset.depth='50'
      return sourceActive({id,el})
    })
  })
  assert.deepEqual(active,[true,false,true])
  await page.evaluate(()=>showOverlay('settings'))
  const settings=page.locator('[data-session-gyro]:visible')
  assert.match(await settings.innerText(),/已校准.*301/)
  await settings.locator('[data-recalibrate]').click()
  await page.waitForFunction(()=>calibrationRequests.length===2)
  assert.deepEqual(await page.evaluate(()=>calibrationRequests[1]),{type:'freeinput-live',cmd:'calibrate'})
  await page.evaluate(()=>overlay.close())
  console.log('PASS: calibration handoff, both entry points and unrounded member conditions')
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
  const stage=id=>gyro.locator('[data-stage-toggle='+id+']')
  const switches=()=>Promise.all(['space','flat'].map(id=>stage(id).getAttribute('aria-pressed')))
  assert.deepEqual(await switches(),['false','false'])
  await stage('space').evaluate(b=>b.click())
  assert.deepEqual(await switches(),['true','false'])
  await gyro.locator('.mode-choices51 button').filter({hasText:'穿透'}).click()
  assert.deepEqual(await switches(),['false','false'])
  assert.ok(await stage('space').isDisabled()&&await stage('flat').isDisabled())
  await option.click()
  assert.deepEqual(await switches(),['true','false'])
  assert.ok(await stage('space').isEnabled()&&await stage('flat').isEnabled())
  assert.deepEqual(errors,[])
  console.log('PASS: processing switches start off and preserve independent choices across passthrough')
  console.log('PASS: quaternion mode warning, cancellation, dial confirmation and device isolation')
}
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true})
  try{await check(browser)}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
