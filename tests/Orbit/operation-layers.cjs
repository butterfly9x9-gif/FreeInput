// Desktop editor in local preview mode, no bridge or devices required.
const {chromium}=require('playwright'),path=require('path'),fs=require('fs')
;(async()=>{
const browser=await chromium.launch({channel:'msedge',headless:true,args:['--allow-file-access-from-files']})
try{
const page=await browser.newPage({viewport:{width:1560,height:920},reducedMotion:'reduce'})
page.setDefaultTimeout(3500)
const errors=[]
page.on('pageerror',e=>errors.push(e.message))
const click=s=>page.locator(s).first().click()
const web=path.resolve(process.argv[2]||path.join(__dirname,'../../frontend/Orbit/Web'))
await page.goto('file:///'+path.resolve(web,'index.html').replaceAll('\\','/'))
await click('#start')
await page.waitForTimeout(400)
const check=require('node:assert/strict')
// Collecting an override must retain user-supplied keys even when their
// names also occur in the visualizer's own view state.
const retained=await page.evaluate(()=>{
  const result=[]
  for(const key of ['focus','camera','expanded','panelOpen','viewport','selected','amount']){
    const motion={mode:'简单',focus:'dead',stages:{flat:{customFilters:[{key:'scale@1',params:{[key]:1}}]}}}
    const profile={bindings:{0:{in:['陀螺仪'],out:['鼠标 / 移动']}},params:{'0|in|陀螺仪':{motion}},
      behaviorLayers:[{id:'scope',rows:{}}]}
    const m=layerModel({profile:0,actionIds:['aim'],profiles:[profile]},bindingHistory.stable)
    const value=()=>m.effective().params['0|in|陀螺仪'].motion
    m.select('scope')
    if(Object.keys(m.effective().params).length)throw Error('base parameter leak')
    m.collect()
    if(Object.keys(m.current().rows).length)throw Error('view-only layer override')
    m.effective().params['0|in|陀螺仪']={motion:structuredClone(motion)}
    value().stages.flat.customFilters[0].params[key]=2
    m.collect()
    m.select('scope')
    result.push(value().stages.flat.customFilters[0].params[key])
    if(motion.stages.flat.customFilters[0].params[key]!==1)throw Error('base modified')
  }
  return result
})
check.deepEqual(retained,Array(7).fill(2))
const range=async (n,expected,host='#scopeChoice')=>{
  await page.locator(host+' .scopeLabel').click({button:n>0?'left':'right'})
  check.equal(await page.locator(host+' .scopeLabel b').textContent(),expected)
  check.equal(await page.locator('dialog[open].fiLayers').count(),0)
}
const checkHover=async selector=>{
  const target=page.locator(selector)
  const colors=()=>target.evaluate(node=>[node.parentElement,node,node.querySelector('svg')].filter(Boolean)
    .map(el=>[getComputedStyle(el).backgroundColor,getComputedStyle(el).color]))
  await page.mouse.move(2,2)
  await target.waitFor({state:'visible'})
  const resting=await colors()
  await target.hover()
  check.deepEqual(await colors(),resting,selector+' hover changed the layer colors')
  await page.mouse.move(2,2)
}
// Capture the actual Settings face so the segments cannot drift to a separate hover style.
const keyFaces=locator=>locator.evaluateAll(async nodes=>{
  const transitions=nodes.flatMap(el=>el.getAnimations({subtree:true})).filter(a=>a instanceof CSSTransition)
  await Promise.all(transitions.map(a=>a.finished))
  return nodes.map(el=>{
    const s=getComputedStyle(el)
    return {background:s.backgroundColor,color:s.color,icon:getComputedStyle(el.querySelector('svg')||el).color,
      border:s.border,shadow:s.boxShadow,translate:s.translate,transition:s.transition}
  })
})
const settings=page.locator('#settings')
await settings.hover()
const [hoverFace]=await keyFaces(settings)
await page.mouse.down()
const [pressFace]=await keyFaces(settings)
await page.mouse.move(2,2)
await page.mouse.up()
const checkLayerHover=async host=>{
  const nav=page.locator(host+' .fiLayerNav')
  const frame=()=>nav.evaluate(el=>[el,...el.children].map(item=>{
    const style=getComputedStyle(item)
    return [item.offsetLeft,item.offsetWidth,item.offsetHeight,style.transform,style.translate,style.boxShadow,style.backgroundColor,style.color]
  }))
  const caps=()=>keyFaces(nav.locator('.fiLayerCap'))
  await nav.waitFor({state:'visible'})
  await page.mouse.move(2,2)
  const resting=await frame()
  const flat=await caps()
  check.equal(flat.length,3)
  check.ok(flat.every(c=>c.shadow==='none'&&c.border.includes('rgba(0, 0, 0, 0)')),'segments must blend together at rest')
  for(const [index,button] of (await nav.locator('button').all()).entries()){
    await button.hover()
    check.deepEqual(await frame(),resting,'hover moved or recolored the layer switch')
    const expected=flat.slice()
    if(await button.isEnabled())expected[index]=hoverFace
    check.deepEqual(await caps(),expected,'only the hovered segment should match Settings')
    await page.mouse.down()
    check.deepEqual(await frame(),resting,'press moved the click targets')
    if(await button.isEnabled())expected[index]=pressFace
    check.deepEqual(await caps(),expected,'press should match Settings')
    await page.mouse.move(2,2)
    await page.mouse.up()
    check.deepEqual(await caps(),flat,'leaving the switch should restore the seamless face')
  }
}
await checkLayerHover('#profiles')
await checkHover('#scopeChoice .scopeLabel')
await range(1,'本配置')
await range(-1,'全部')
const sample=JSON.parse(fs.readFileSync(path.join(__dirname,'../../sdk/mapping/examples/operation-layers.freeinput.json'),'utf8')).document
await page.evaluate(doc=>{
  const p=doc.profiles[0]
  Object.assign(layers.base(),p)
  db.names=doc.names;db.actionIds=doc.actionIds
  current=0;render()
},sample)
const step=async direction=>{await click('#profiles [data-step="'+direction+'"]');await page.waitForTimeout(130)}
const state=()=>page.evaluate(()=>[layers.current()?.name||'基础层',db.names[current],actionsView.list().map(i=>db.names[i])])
await checkLayerHover('#profiles')
await step(1)
check.deepEqual(await state(),['商店','购买物品',['购买物品','查看详情']])
await checkLayerHover('#profiles')
await click('#views [data-mode=out]')
await page.locator('#equipment .mouse7').click({button:'right'})
await checkLayerHover('#detail')
await checkHover('#strip .scopeLabel')
await click('#back')
for(const size of [[1560,920],[1280,720],[1444,928]]){
  await page.setViewportSize({width:size[0],height:size[1]})
  let rect
  for(const m of ['in','both','out']){
    await click('#views [data-mode="'+m+'"]')
    await page.waitForTimeout(360)
    const [x,y,gap,visible]=await page.evaluate(()=>{
      const pos=q=>document.querySelector(q).getBoundingClientRect(),r=pos('#homeLayer'),label=document.querySelector('.profileName')
      return [r.x,r.y,pos('#profiles').left-pos('#finish').right,label.clientWidth>=label.scrollWidth]
    })
    console.log(size[0],m,x,y,gap,visible)
    if(!rect)rect=[x,y]
    check.deepEqual([x,y],rect)
    check.ok(visible&&gap>10,'clipped profile or chip collision')
    await step(-1);check.deepEqual(await state(),['基础层','跳跃',['跳跃','移动']])
    await step(1);check.equal((await state())[0],'商店')
    await range(1,'全部')
    check.equal((await state())[2].length,2)
    await range(1,'本配置')
    check.equal((await state())[0],'商店')
  }
}
await range(-1,'全部')
await range(-1,'本配置')

await click('#homeLayer')
check.equal(await page.locator('[data-edit]').count(),1)
check.ok(await page.locator('dialog.fiLayers [data-edit]').evaluate(b=>
  b.offsetWidth===b.parentElement.clientWidth&&getComputedStyle(b).boxShadow==='none'))
const reference=page.locator('dialog.fiLayers .layerReference')
const beforePreview=await page.evaluate(()=>JSON.stringify([profile().bindings,profile().params,db.history]))
check.equal(await reference.isVisible(),false)
await click('dialog.fiLayers [data-base]')
check.match(await reference.innerText(),/跳跃/)
check.equal(await reference.locator('button,input,select').count(),0)
check.equal(await page.evaluate(()=>JSON.stringify([profile().bindings,profile().params,db.history])),beforePreview)
check.equal(await page.evaluate(()=>profile().bindings[0]?.in?.length||0),0)
await click('dialog.fiLayers [data-close]')
await click('#homeLayer')
check.equal(await reference.isVisible(),false)
await click('dialog.fiLayers [data-add]')
await page.fill('dialog.fiLayers input[name=name]','载具')
await click('dialog.fiLayers [type=submit]')
check.deepEqual((await state())[2],[])
await page.fill('.actionManager [name=action]','新行为 1')
await click('.actionManager [type=submit]')
check.deepEqual(await state(),['载具','新行为 1',['新行为 1']])
check.equal(await page.locator('#scopeChoice .scopeLabel b').textContent(),'本配置')
const firstID=await page.evaluate(()=>db.actionIds[current])
await step(1)
await step(-1)
check.deepEqual(await state(),['载具','新行为 1',['新行为 1']])
await click('#actions [aria-pressed=true]')
await page.fill('.inlineName [aria-label=名称]','刹车')
await click('.inlineName [data-save]')
check.equal(await page.evaluate(()=>db.actionIds[current]),firstID)
await page.evaluate(()=>{bind('in','A',true,true);bind('out','键盘 / Q',true,true);actionsView.scope('profile')})
check.deepEqual(await state(),['载具','刹车',['刹车']])
await step(1)
check.equal((await state())[0],'商店')
await step(1)
check.equal((await state())[0],'基础层')
await step(-1)
check.deepEqual(await state(),['商店','购买物品',['购买物品','查看详情']])
await step(-1)
check.deepEqual(await state(),['载具','刹车',['刹车']])
await page.reload()
await click('#start')
await step(1)
check.deepEqual(await state(),['载具','刹车',['刹车']])
await click('#homeLayer')
await click('dialog.fiLayers [data-edit="0"]')
await click('dialog.fiLayers [type=submit]')
check.deepEqual(await state(),['载具','刹车',['刹车']])
// Same OCR name, different destinations. Check the current-layer default,
// batch changes, staged cancellation and local preview undo from a layer.
await page.evaluate(()=>{
  const cells=(a,b,y)=>[{x:5,y,w:80,h:20,text:a,score:1},{x:150,y,w:25,h:20,text:b,score:1}]
  tableImport.begin()
  tableImport.add({rows:[cells('确认','E',0),cells('确认','F',30),cells('返回','J',60)],image:''})
  tableImport.preview()
})
const lines=page.locator('#importKeys section .line')
const picker=i=>lines.nth(i).locator('.layerSelect')
const vehicle=await page.evaluate(()=>layers.id())
check.equal(await picker(0).inputValue(),'layer:'+vehicle)
await picker(1).selectOption('new')
await click('dialog.fiLayers [data-back]')
check.equal(await picker(1).inputValue(),'layer:'+vehicle)
await picker(1).selectOption('new')
await page.fill('dialog.fiLayers input[name=name]','对话')
await click('dialog.fiLayers [type=submit]')
const target=await picker(1).inputValue()
check.ok(target.startsWith('layer:')&&target!=='layer:'+vehicle)
check.equal(await page.evaluate(()=>layers.list().length),2)
check.ok(await lines.nth(0).locator('[type=checkbox]').isChecked())
await lines.nth(1).locator('[type=checkbox]').uncheck()
await page.selectOption('.batchLayer select','base')
check.equal(await picker(1).inputValue(),target)
check.equal(await picker(0).inputValue(),'base')
check.equal(await picker(2).inputValue(),'base')
await lines.nth(1).locator('[type=checkbox]').check()
for(const width of [1280,1560]){
  await page.setViewportSize({width,height:850})
  check.ok(await lines.evaluateAll(items=>items.every(r=>r.scrollWidth<=r.clientWidth+1)))
}
await click('#importKeys [data-confirm]')
await page.locator('#importKeys [data-view]').waitFor()
check.deepEqual(await page.evaluate(()=>{
  const i=db.names.indexOf('确认'),id=db.actionIds[i]
  return [db.names.filter(n=>n==='确认').length,layers.base().bindings[i].out,
          layers.list().find(l=>l.name==='对话').rows[id].out,layers.current().name,
          db.names.filter(n=>n.startsWith('新行为 '))]
}),[1,['键盘 / E'],['键盘 / F'],'载具',[]])
await click('#importKeys [data-undo]')
await page.locator('#importKeys [data-undo]').waitFor({state:'hidden'})
await click('#importKeys [data-dismiss]')
check.deepEqual(await page.evaluate(()=>[layers.list().length,db.names.includes('确认'),layers.id()]),[2,false,vehicle])
console.log('OK: per-row OCR targets, staging, mixed batch and undo from a non-base layer')
// Deleting the last member must not relabel a base action as a shop action.
await click('#actions [aria-pressed=true]')
await click('.inlineName [data-del]')
await click('.inlineName [data-del]')
check.equal((await state())[0],'载具')
check.deepEqual((await state())[2],[])
await click('.layerBlank button')
await page.fill('.actionManager [name=action]','油门')
await page.press('.actionManager [name=action]','Enter')
check.deepEqual(await state(),['载具','油门',['油门']])
await step(-1)
for(const name of ['载具','商店']){
  await click('#homeLayer')
  await click('dialog.fiLayers [aria-label="编辑 '+name+'"]')
  await click('dialog.fiLayers [data-remove]')
  await click('dialog.fiLayers [data-confirm]')
}
await range(1,'全部')
await range(1,'本配置')
check.deepEqual(errors,[])
console.log('OK: three views, three viewport sizes, scopes, wrapping, stable-ID bindings, reload')
}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
