// Browser coverage uses an isolated in-memory picker. Native catalog and signal tests live in sdk/mapping/tests/custom_filters.py.
const {chromium}=require('playwright'),path=require('path'),fs=require('fs'),assert=require('node:assert/strict')
const web=path.resolve(process.argv[2]),origin='https://appassets.local'
;(async()=>{
const browser=await chromium.launch({channel:'msedge',headless:true})
try{
const page=await browser.newPage({viewport:{width:1444,height:928},reducedMotion:'reduce'})
page.setDefaultTimeout(3500)
const errors=[]
page.on('pageerror',e=>{errors.push(e);console.error(e)})
page.on('console',m=>{if(m.type()==='error')console.log(m.text().slice(0,180))})
const click=s=>page.locator(s).first().click()
const shot=async name=>{await page.waitForTimeout(380);if(process.env.FI_SCRIPT_SHOTS)await page.screenshot({path:path.join(process.env.FI_SCRIPT_SHOTS,name+'.png')})}
await page.route('**/*',route=>{
 const url=new URL(route.request().url()),file=path.resolve(web,decodeURIComponent(url.pathname.slice(1)))
 return url.origin===origin&&file.startsWith(web+path.sep)&&fs.existsSync(file)&&fs.statSync(file).isFile()
   ?route.fulfill({path:file}):route.abort()
})
await page.addInitScript(()=>{
 const bridge=window.chrome.webview=new EventTarget(),filters=[]
 bridge.postMessage=q=>{
   if(q.type!=='freeinput-filters')return
   let data={filters}
   if(q.file){
     const filter=JSON.parse(q.file.split(']]')[0].slice(4))
     filter.key=filter.id+'@'+filter.version
     if(q.action==='install')filters.push(filter)
     if(q.action==='check')data={filter}
   }
   queueMicrotask(()=>bridge.dispatchEvent(new MessageEvent('message',{data:{type:q.type,id:q.id,data}})))
 }
})
await page.goto(origin+'/index.html')
await click('#start')
await page.waitForTimeout(400)
const f=page.frameLocator('#detail iframe')
async function install(root,file){
 await root.locator('.scriptEntry').click()
 await page.locator('#filterLibrary [data-example]').click()
 const d=page.locator('#filterLibrary')
 await page.waitForFunction(key=>document.querySelector('#filterLibrary textarea')?.value.includes(key),file)
 await d.getByText('验证并试运行',{exact:true}).click()
 await d.getByText('安装并添加',{exact:true}).click()
 await root.locator('.scriptSwitch span').first().click()
 await root.locator('.customDial input[type=number]').first().waitFor()
}
await page.locator('#equipment [data-id="陀螺仪"]').first().click({button:'right'})
await f.locator('.plate-tabs9').waitFor()
assert.equal(await f.locator('[data-focus=custom]').count(),0)
for(const stage of ['space','flat'])
 assert.equal(await f.locator('[data-stage-toggle='+stage+']').getAttribute('aria-pressed'),'false')
await f.locator('[data-stage-toggle=flat]').evaluate(el=>el.click())
await shot('before3')
await f.getByText('二维处理',{exact:true}).last().click()
await f.getByText('自定义二维整形？',{exact:true}).waitFor()
await shot('flat1')

await install(f,'freeinput.opposite-aim')
await f.getByText('加速前 → 整形末尾',{exact:true}).waitFor()
assert.equal(await f.locator('.customDial input[type=number]').first().inputValue(),'10')
assert.equal(await f.locator('.customParams .scriptSwitch input').isChecked(),true)
const mode=f.locator('.customChoices')
assert.equal(await mode.getByText('整体推幅',{exact:true}).getAttribute('aria-pressed'),'true')
const gain=f.locator('.customDial input[type=number]').last()
assert.equal(await gain.inputValue(),'1.5')
await shot('opposite-defaults')
const chart=f.locator('.scriptVisual'),graph=chart.locator('svg')
await chart.getByText('左摇杆推幅 → 水平增益').waitFor()
const inner=chart.locator('.handle[data-id="1"]')
assert.equal(await chart.locator('.handle').count(),5)
const curveState=()=>chart.evaluate(()=>rigState().stages.flat.customFilters[0].params)
const initial=await curveState()
const clip=await graph.boundingBox()
const xy=(x,y)=>[clip.x+clip.width*x/640,clip.y+clip.height*y/308]
async function drag(handle,x,y){
  await handle.hover()
  await page.mouse.down()
  await page.mouse.move(...xy(x,y),{steps:6})
  await page.mouse.up()
}
await drag(inner,373,120)
assert.ok((await curveState()).response.nodes[1].y>.7)
await chart.locator('.handle[data-id="1"]').click({button:'right'})
assert.equal((await curveState()).response.nodes.length,2)
await page.mouse.dblclick(...xy(373,200))
assert.equal((await curveState()).response.nodes.length,3)
await chart.getByText('自动平滑').click()
assert.equal((await curveState()).response.smooth,false)
await chart.getByText('恢复原曲线').click()
await chart.getByText('反转曲线').click()
assert.equal((await curveState()).response.nodes[1].x,.25)
await chart.getByText('回归线性').click()
assert.deepEqual((await curveState()).response,{nodes:[],smooth:false,inverse:false})
await chart.getByText('恢复原曲线').click()
assert.deepEqual((await curveState()).response,initial.response)
await drag(chart.locator('[data-id="start"]'),183,269)
assert.equal((await curveState()).threshold,20)
assert.equal(await f.locator('.customDial input[type=number]').first().inputValue(),'20')
await drag(chart.locator('[data-id="maximum"]'),618,108)
assert.equal(await gain.inputValue(),'1.4')
await chart.getByText('反转曲线').click()
await page.mouse.move(10,10)
assert.equal(await chart.evaluate(el=>{
  el.read({x:40,y:1.2,active:true})
  const text=el.shadowRoot.querySelector('output.on')?.textContent
  el.read(null)
  return text
}),'40%    1.2×')
assert.ok(await mode.evaluate(el=>el.getBoundingClientRect().bottom<=el.closest('.controlbody9').getBoundingClientRect().bottom+1))
await mode.getByText('水平分量',{exact:true}).click()
assert.equal((await curveState()).threshold,20)
assert.equal((await curveState()).response.inverse,true)
await f.locator('.customParams .scriptSwitch span').click()
await gain.fill('2')
await gain.blur()
await f.locator('[data-focus=filter]').click()
assert.equal(await chart.count(),0)
await f.locator('[data-focus=custom]').click()
assert.equal((await curveState()).response.inverse,true)
assert.equal(await gain.inputValue(),'2')
assert.equal(await f.locator('.customParams .scriptSwitch input').isChecked(),false)
assert.equal(await mode.getByText('水平分量',{exact:true}).getAttribute('aria-pressed'),'true')
await shot('flat2')
await f.getByText('三维处理',{exact:true}).last().click()
await f.getByText('自定义三维整形？',{exact:true}).waitFor()
assert.equal(await f.locator('[data-focus=custom]').count(),0)
await f.getByText('二维处理',{exact:true}).last().click()
await f.locator('[data-focus=custom]').click()
assert.equal(await gain.inputValue(),'2')
await f.locator('.customLine button[title*="移除"]').click()
assert.equal(await chart.count(),0)
await f.getByText('自定义二维整形？',{exact:true}).waitFor()
assert.equal(await f.locator('[data-focus=custom]').count(),0)
await page.keyboard.press('Escape');await page.waitForTimeout(500)
await page.locator('#equipment .stick[data-id="LS"]').first().click({button:'right',position:{x:8,y:46}})
await page.waitForTimeout(450)
await click('[data-view=shape]');await page.waitForTimeout(400)
const shape=page.locator('.stickFlow .shapeSwitch')
assert.equal(await shape.getAttribute('aria-pressed'),'false')
await shape.click()
await shot('beforestick')
assert.equal(await page.locator('[data-param=custom]').isVisible(),false)
// The same editor is also mounted on the stick, including curve-only scripts
// with no explicit graph. The default instrument must return on stage change.
const dlg=page.locator('#filterLibrary')
await click('.scriptEntry')
await dlg.getByText('粘贴代码',{exact:true}).click()
const travel={apiVersion:3,id:'demo.travel',version:'1',targets:['stick'],dimensions:[2],name:'行程',
  stages:['output'],parameters:[{key:'response',label:'行程曲线',type:'curve',default:{nodes:[]}}]}
await dlg.locator('textarea').fill('--[[\n'+JSON.stringify(travel)+'\n]]\nfunction process(input,state,params) return input end')
await dlg.getByText('验证并试运行',{exact:true}).click()
await dlg.getByText('安装并添加',{exact:true}).click()
await click('.scriptSwitch span')
await page.locator('.stickScreen .scriptVisual').getByText('行程曲线').waitFor()
await click('.scriptVisual button[aria-pressed]')
await click('[data-view=region]')
await page.waitForTimeout(400)
assert.equal(await page.locator('.scriptVisual').count(),0)
await click('[data-view=shape]')
await page.locator('.scriptVisual button[aria-pressed=true]').waitFor()
await click('.customLine button[title*="移除"]')
assert.equal(await page.locator('.scriptVisual').count(),0)
await install(page,'freeinput.stick-precision')
await shot('stick2')
const amount=page.locator('.customDial input[type=number]')
await amount.fill('35')
await amount.blur()
await click('[data-param=dead]');await page.waitForTimeout(450)
await click('[data-param=custom]');await page.waitForTimeout(450)
assert.equal(await amount.inputValue(),'35')
await click('.customHeading button')
assert.equal(await page.locator('#filterLibrary nav [data-compatible=false]').count(),1)
assert.equal(await page.locator('#filterLibrary nav [data-compatible=true]').count(),2)
await page.locator('#filterLibrary .dismiss').click()
await click('.scriptSwitch span')
assert.equal(await page.locator('[data-param=custom]').isVisible(),true)
await click('.customLine button[title*="移除"]')
await page.getByText('自定义二维整形？',{exact:true}).waitFor()
assert.equal(await page.locator('[data-param=custom]').isVisible(),false)
const kinds=await page.evaluate(()=>{
  const result=[]
  for(const type of ['trace','number','vector2','vector3','region']){
    let radius=.5
    const chart=scriptVisual({key:'demo',name:'demo',spec:{type,parameter:'radius'},live:true,
      parameters:[{key:'radius',min:0,max:1,step:.1}],get:()=>radius,edit:(_,x)=>radius=x},()=>{},false)
    document.body.append(chart)
    chart.read({x:.42,y:-.1,z:1,active:true})
    const root=chart.shadowRoot
    if(root.querySelector('output.on')?.textContent.includes('0.42')&&root.querySelector('g').childElementCount)result.push(type)
    chart.remove()
  }
  return result
})
assert.equal(kinds.length,5)
console.log('PASS: editable script curves, scope types, gyro and stick tabs, controls and target separation')
assert.deepEqual(errors,[])
}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
