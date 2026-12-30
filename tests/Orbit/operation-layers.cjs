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
const range=async (n,expected,host='#scopeChoice')=>{
  await click(host+' [data-scope-step="'+n+'"]')
  check.equal(await page.locator(host+' .scopeLabel b').textContent(),expected)
  check.equal(await page.locator('dialog[open].fiLayers').count(),0)
}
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
await step(1)
check.deepEqual(await state(),['商店','购买物品',['购买物品','查看详情']])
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
    await range(1,'本配置')
    check.equal((await state())[2].length,4)
    await range(1,'全部')
    await range(1,'商店')
    check.equal((await state())[0],'商店')
  }
}
await range(-1,'全部')
await range(-1,'本配置')
await range(-1,'商店')
await click('#homeLayer')
check.equal(await page.locator('[data-edit]').count(),1)
await click('dialog.fiLayers [data-close]')
await click('#homeLayer')
await click('dialog.fiLayers [data-add]')
await page.fill('dialog.fiLayers input[name=name]','载具')
await click('dialog.fiLayers [type=submit]')
check.deepEqual(await state(),['载具','新行为 1',['新行为 1']])
check.equal(await page.locator('#scopeChoice .scopeLabel b').textContent(),'载具')
const firstID=await page.evaluate(()=>db.actionIds[current])
await step(1)
await step(-1)
check.deepEqual(await state(),['载具','新行为 1',['新行为 1']])
await click('#actions [aria-pressed=true]')
await page.fill('.inlineName [aria-label=名称]','刹车')
await click('.inlineName [data-save]')
check.equal(await page.evaluate(()=>db.actionIds[current]),firstID)
await page.evaluate(()=>{bind('in','A',true,true);bind('out','键盘 / Q',true,true);actionsView.scope('layer')})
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
check.equal(await page.locator('#scopeChoice .scopeLabel b').textContent(),'全部')
await click('#add')
await page.fill('#newName','油门')
await page.press('#newName','Enter')
check.deepEqual(await state(),['载具','油门',['油门']])
await step(-1)
for(const name of ['载具','商店']){
  await click('#homeLayer')
  await click('dialog.fiLayers [aria-label="编辑 '+name+'"]')
  await click('dialog.fiLayers [data-remove]')
  await click('dialog.fiLayers [data-confirm]')
}
check.equal(await page.locator('#scopeChoice .scopeLabel b').textContent(),'本配置')
await range(1,'全部')
await range(1,'本配置')
check.deepEqual(errors,[])
console.log('OK: three views, three viewport sizes, scopes, wrapping, stable-ID bindings, reload')
}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
