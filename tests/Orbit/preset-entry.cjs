// Exercise picker and gesture edits through the native workspace, without OS input.
const {chromium}=require('playwright')
const assert=require('node:assert/strict')
const {execFileSync}=require('node:child_process')
const fs=require('node:fs'),path=require('node:path')
const web=path.resolve(process.argv[2]),dll=path.resolve(process.argv[3])
const host='https://appassets.local/'
async function check(browser,method,folder){
  const page=await browser.newPage({viewport:{width:1444,height:928},reducedMotion:'reduce'})
  const errors=[],operations=[]
  let writes=0
  page.setDefaultTimeout(6000)
  page.on('pageerror',e=>errors.push(e))
  await page.route('**/*',route=>{
    const url=new URL(route.request().url()),file=path.resolve(web,decodeURIComponent(url.pathname.slice(1)))
    return url.origin+'/'===host&&file.startsWith(web+path.sep)&&fs.existsSync(file)&&fs.statSync(file).isFile()
      ?route.fulfill({path:file}):route.abort()
  })
  const call=msg=>JSON.parse(execFileSync('python',['-B',path.join(__dirname,'preset-host.py'),dll,
      path.join(folder,method+'.json')],{input:JSON.stringify(msg),encoding:'utf8',env:{...process.env,PYTHONUTF8:'1'}}))
  await page.exposeFunction('writeNative',msg=>{
    writes++
    if(msg.commands)operations.push(...msg.commands.map(c=>c.op))
    const reply=call(msg)
    if(reply.error)errors.push([reply.error,msg.revision,msg.commands])
    return reply
  })
  await page.addInitScript(d=>{
    window.freeInputMapping=d
    const bridge=window.chrome.webview=new EventTarget()
    bridge.postMessage=async q=>{
      if(q.type==='freeinput-mapping')bridge.dispatchEvent(new MessageEvent('message',{data:await window.writeNative(q)}))
    }
  },call())
  await page.goto(host+'index.html?v=mapping')
  await page.evaluate(async()=>{$('#start').click();current=0;showMode('in');await behaviorLink.flush()})
  if(method.startsWith('m08'))await checkFirstClick(page,method,operations,errors)
  else if(method==='pad')await checkPad(page,errors)
  else if(method==='defaults')await checkDefaults(page)
  else if(method==='layer')await checkLayerPresets(page)
  else if(method.startsWith('surface-'))await checkSurfacePreset(page,method)
  else if(method==='axes'){
    await checkAxisViews(page)
    await page.evaluate(()=>actionsView.go(1))
    await checkRangeDrag(page,'LS X',()=>writes)
    await checkRangeDrag(page,'RS',()=>writes)
  }else if(method==='travel')await checkRangeDrag(page,'LT',()=>writes)
  else if(method==='navigation')await checkLayerNavigation(page)
  else if(method==='chord')await checkChordEdits(page)
  else await checkPreset(page,method,operations)
  assert.deepEqual(errors,[])
  await page.close()
}
async function checkPad(page,errors){
  const flush=async()=>{await page.evaluate(()=>behaviorLink.flush().then(()=>true));assert.deepEqual(errors,[])}
  const count=()=>page.evaluate(()=>db.names.length)
  const open=async(id,position)=>{
    await page.locator('#equipment [data-id="'+id+'"]').first().click({button:'right',position})
    await page.waitForSelector('#detail[open] #strip')
    await page.waitForTimeout(400)
  }
  const back=async()=>{
    await page.locator('#back').click()
    await page.waitForSelector('#detail:not([open])',{state:'attached'})
    await flush()
  }
  const switcher=page.locator('[data-pad-defaults="DSE"]')
  await page.evaluate(()=>{family='DSE';showMode('out')})
  await switcher.click()
  await flush()
  assert.equal(await count(),3)
  assert.equal(await page.evaluate(()=>padDefaults.direct('A','DSE / ×')),true)
  await open('DSE / ×')
  assert.equal(await page.locator('#strip div button').first().innerText(),'整套映射')
  await back()
  assert.equal(await count(),3)
  await open('DSE / ×')
  await page.locator('#detail [data-opt=repeat]').click()
  await flush()
  assert.equal(await count(),4)
  await back()
  const get=()=>page.evaluate(()=>[active().in,active().out,settingsFor('out','DSE / ×').repeat])
  assert.deepEqual(await get(),[['A'],['DSE / ×'],true])
  assert.equal(await page.evaluate(()=>padDefaults.direct('A','DSE / ×')),false)
  await page.evaluate(()=>{actionsView.go(0);showMode('in')})
  await open('RS',{x:7,y:42})
  await back()
  assert.equal(await count(),4)
  await open('LT')
  await back()
  await open('陀螺仪')
  await back()
  await open('触摸板')
  await back()
  await open('Y')
  await page.locator('#detail [data-row="2"]').first().click()
  await back()
  assert.equal(await count(),4)
  await page.evaluate(()=>{showMode('out');family='DSE';render()})
  await flush()
  const press=keys=>page.evaluate(keys=>quickPair.observe({keys,axes:[0,0,0,0],native:true}),keys)
  await press({});await press({B:true})
  await page.locator('#equipment [data-id="DSE / □"]').first().click()
  await press({});await flush()
  await page.waitForFunction(()=>active().in.includes('B'))
  assert.deepEqual(await page.evaluate(()=>active().out),['DSE / □'])
  assert.equal(await count(),5)
  assert.deepEqual(await page.evaluate(()=>db.history),{})
  await page.evaluate(()=>{layers.collect();layers.select('shop');render()})
  assert.equal(await switcher.getAttribute('aria-checked'),'false')
  await switcher.click();await flush()
  assert.equal(await page.evaluate(()=>padDefaults.direct('A','DSE / ×')),true)
  // The held layer gate does not count as an extra button. Picking an
  // already active default pair must not create a manual action or memory.
  await press({});await press({X:true,A:true})
  await page.locator('#equipment [data-id="DSE / ×"]').first().click()
  await press({});await flush()
  assert.equal(await count(),5)
  assert.equal(await page.evaluate(()=>padDefaults.direct('A','DSE / ×')),true)
  assert.deepEqual(await page.evaluate(()=>db.history),{})
  await press({});await press({X:true,A:true})
  await page.locator('#equipment [data-id="DSE / ○"]').first().click()
  await press({});await flush()
  await page.waitForFunction(()=>active().out.includes('DSE / ○'))
  assert.deepEqual(await page.evaluate(()=>active().in),['A'])
  await page.evaluate(()=>{layers.collect();layers.select('');actionsView.go(3)})
  assert.deepEqual(await get(),[['A'],['DSE / ×'],true])
  await page.evaluate(()=>{actionsView.go(0);showMode('in')})
  await open('RS',{x:7,y:42})
  await page.locator('.shapeSwitch').click()
  await flush();await back()
  assert.deepEqual(await page.evaluate(()=>[active().in,active().out,settingsFor('in','RS').stickShape.on]),[['RS'],['DSE / RS'],true])
  await open('LT')
  const field=page.locator('.entryBand input').first()
  await field.fill('31')
  await field.press('Enter')
  await flush();await back()
  assert.deepEqual(await page.evaluate(()=>[active().in,active().out,settingsFor('in','LT').axisBand]),[['LT'],['DSE / L2'],[31,100]])
  await open('Y')
  await page.locator('#detail [data-row="2"]').first().click()
  await page.locator('#detail #bind').click()
  await flush();await back()
  assert.deepEqual(await page.evaluate(()=>[active().in,active().out,settingsFor('in','Y').trigger]),[['Y'],['DSE / △'],'长按'])
  assert.equal(await count(),9)
  await page.evaluate(()=>{family='DSE';showMode('out')})
  const slot=page.locator('#equipment [data-id="DSE / R3"]').first()
  await slot.click({button:'middle'})
  await page.locator('.buildTools button').filter({hasText:'停用默认映射'}).click()
  await flush()
  assert.equal(await page.evaluate(()=>padDefaults.direct('R3','DSE / R3')),false)
  await slot.click({button:'middle'})
  await page.locator('.buildTools button').filter({hasText:'恢复默认映射'}).click()
  await flush()
  assert.equal(await page.evaluate(()=>padDefaults.direct('R3','DSE / R3')),true)
  await page.evaluate(()=>{
    const s={native:true,keys:{},axes:[0,0,0,0]}
    quickPair.observe(s);quickPair.observe({...s,axes:[.9,0,0,0]})
  })
  await page.locator('#equipment [data-id="DSE / RS"]').first().click({position:{x:6,y:36}})
  await press({});await flush()
  await page.locator('#fastMapping button').filter({hasText:'新建行为'}).click()
  await page.waitForFunction(()=>active().in.includes('LS'))
  assert.deepEqual(await page.evaluate(()=>active().out),['DSE / RS'])
  assert.deepEqual(await page.evaluate(()=>db.history),{})
  assert.equal(await page.evaluate(()=>mappingBatch.undo()),true)
  await flush()
  assert.equal(await count(),9)
  assert.equal(await page.evaluate(()=>padDefaults.direct('LS','DSE / LS')),true)
  await switcher.click();await flush()
  assert.equal(await page.evaluate(()=>padDefaults.direct('LS','DSE / LS')),false)
  assert.equal(await page.evaluate(()=>profile().params['3|out|DSE / ×'].repeat),true)
  await page.evaluate(()=>{
    const id=db.names.findIndex((_,i)=>profile().bindings[i]?.in.includes('RS')&&profile().bindings[i].out.includes('DSE / RS'))
    if(id<0)throw Error('missing explicit stick')
    actionsView.go(id)
    family='DSE';showMode('out')
  })
  await open('DSE / RS',{x:6,y:36})
  await page.locator('#detail [data-ao=route-split]').click()
  await flush()
  const snapshot=()=>page.evaluate(()=>structuredClone([active(),profile().params,db.history]))
  const before=await snapshot()
  await page.locator('#detail [data-ao=edit-y]').click()
  assert.equal(await page.locator('#detail [data-ao=edit-y]').getAttribute('aria-pressed'),'true')
  await back()
  assert.deepEqual(await snapshot(),before)
}
async function checkDefaults(page){
  const drain=async()=>assert.ok(await page.evaluate(()=>behaviorLink.drain()))
  const gyro='陀螺仪'
  const go=async i=>{await page.evaluate(i=>actionsView.go(i),i);await drain()}
  const click=async(i,id=gyro)=>{
    await go(i)
    const key=page.locator('#equipment [data-id="'+id+'"]').first()
    await key.click(id===gyro?{}:{position:{x:8,y:46}})
    await drain()
    return page.evaluate(id=>active().in.includes(id)?profile().params[paramKey('in',id)]:null,id)
  }
  const device=async(accel,rejected=false)=>{
    await page.evaluate(({accel,rejected})=>{
      const d=sourceModel.describe({key:'edge',vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',
        buttons:17,axes:6,hats:1,contacts:2,gyro:true,accel})
      deviceBar.syncSources([d],d)
      gyroSafety.observe({gyro:true,accel,accelRejected:rejected})
    },{accel,rejected})
    await drain()
  }
  await device(true)
  const aim=await click(0)
  assert.equal(aim.motion.mode,'四元数')
  await page.locator('#equipment [data-id="陀螺仪"]').first().click({button:'right'})
  const panel=page.frameLocator('#detail iframe')
  await panel.locator('button:visible').filter({hasText:'模式与投影'}).first().click()
  assert.equal(await panel.locator('.mode-card49 .mode-handle52').getAttribute('aria-valuetext'),'四元数')
  for(const stage of ['space','flat']){
    const toggle=panel.locator('[data-stage-toggle='+stage+']')
    assert.equal(await toggle.getAttribute('aria-pressed'),'false')
    await toggle.evaluate(el=>el.click())
  }
  await page.keyboard.press('Escape')
  await page.locator('#detail').waitFor({state:'hidden'})
  await drain()
  const stick=await click(1,'LS')
  assert.equal(stick.stickShape.on,false)
  assert.deepEqual(stick.stickShape.dead,[0,0])
  assert.deepEqual(stick.stickShape.end,[0,0])
  assert.deepEqual(stick.stickRanges.map(r=>r.direction),[0,2,4,6])
  assert.ok(stick.stickRanges.every(r=>r.linked&&r.preset==='eight'&&r.width===135&&r.batch===stick.stickRanges[0].batch))
  assert.equal(stick.editOperation.kind,'regions')
  const ordinary=await click(9,'RS')
  assert.equal(ordinary.stickShape.on,false)
  assert.equal(ordinary.stickRanges,undefined)
  await page.locator('#equipment .stick[data-id="RS"]').first().click({button:'right',position:{x:8,y:46}})
  await page.locator('.stickFlow .shapeSwitch').click()
  await drain()
  await page.keyboard.press('Escape')
  await page.locator('#detail').waitFor({state:'hidden'})
  await drain()
  const shape=await page.evaluate(()=>settingsFor('in','RS').stickShape)
  assert.deepEqual(shape,{on:true,form:'圆形',dead:[0,0],end:[0,0]})
  await device(true,true)
  assert.equal((await click(10)).motion.mode,'简单')
  await device(false)
  assert.equal((await click(11)).motion.mode,'简单')
  await device(true)
  let owner
  for(let i=0;i<6;i++){
    const pose=await click(i+2)
    assert.equal(pose.motion.mode,'姿态')
    assert.deepEqual(Object.keys(pose.motion.gestures),[String(i)])
    owner??=pose.editOperation.id
    assert.equal(pose.editOperation.id,owner)
  }
  assert.equal(await click(8),null)
  assert.equal(await click(4),null)
  assert.deepEqual(Object.keys((await click(8)).motion.gestures),['2'])
  assert.equal(await click(4),null) // stale draft cannot take the new owner's slot
  assert.equal(await click(7),null)
  assert.deepEqual(Object.keys((await click(4)).motion.gestures),['5'])
  const currentAim=await page.evaluate(()=>gyroParams(0))
  assert.equal(currentAim.mode,aim.motion.mode)
  // Inspect what survived the native save and subsequent edits. Switching
  // shape must not uncover a hidden per-axis dead zone or reduction.
  for(const stage of [currentAim.stages.space,currentAim.stages.flat]){
    assert.equal(stage.on,true)
    for(const key of ['dead','y','z','end','endY','endZ','axis21_dead','axis21_end','overall21_dead','overall21_end'])
      assert.equal(stage[key],0,key)
    for(const key of ['filter','peak','accel'])assert.equal(stage[key],false,key)
    assert.deepEqual([stage.startGain22,stage.gain],[1,1])
    assert.ok(!stage.customFilters?.length)
  }
  assert.equal(await page.evaluate(()=>gyroMode(10)),'简单')
}
// Each native acknowledgement can repopulate the inspector. Wait for real
// traffic between moves to catch both lost capture and intermediate saves.
async function checkRangeDrag(page,id,writes){
  const drain=async()=>assert.ok(await page.evaluate(()=>behaviorLink.drain()))
  const open=async()=>{
    const position=id==='RS'?{x:8,y:45}:undefined
    await page.locator('#equipment [data-id="'+id+'"]').first().click({button:'right',position})
    await page.locator('.entryBand').waitFor()
  }
  await drain()
  await open()
  const bind=page.locator('#bind')
  if(await bind.getAttribute('aria-pressed')!=='true'){await bind.click();await drain()}
  const read=()=>page.locator('.travelScale:visible input').evaluateAll(nodes=>nodes.map(n=>n.valueAsNumber))
  const drag=async(selector,index,dir)=>{
    const start=writes(),before=await read()
    const grip=page.locator(selector).first()
    await grip.hover()
    const b=await grip.boundingBox()
    const x=b.x+b.width/2,y=b.y+b.height/2
    // Stay within the endpoint's legal travel. The hold start cannot
    // move beyond the activation start, even on the shorter stick rail.
    const stepPx=id==='RS'&&index===2?5:12
    await page.mouse.move(x,y)
    await page.mouse.down()
    let prev=before[index]
    for(let step=1;step<=4;step++){
      await page.mouse.move(x+dir*step*stepPx,y+step*7,{steps:4})
      await drain()
      const next=(await read())[index]
      assert.ok((next-prev)*dir>0,id+' stopped moving at '+prev)
      prev=next
    }
    assert.equal(writes(),start,id+' saved during a drag')
    await page.mouse.up()
    await drain()
    assert.equal(writes(),start+1,id+' should commit exactly once')
    const after=await read()
    assert.equal(after[index],prev)
    if(index>=2)assert.deepEqual(after.slice(0,2),before.slice(0,2))
    await page.locator('#back').click()
    await open()
    assert.deepEqual(await read(),after)
  }
  await drag('.entryBand [data-edge=hi]',1,-1)
  await drag('.entryBand [data-edge=lo]',0,1)
  await page.locator('.rangeSwitch button').click()
  await drain()
  if(id==='RS')await drag('.extraBand [data-edge=holdLo]',2,1)
  else{
    await drag('.extraBand [data-edge=holdLo]',2,-1)
    await drag('.bandLane[aria-current=true] .bandLimit.start',2,-1)
  }
  await page.locator('#back').click()
}
async function checkAxisViews(page){
  const key=id=>page.locator('#equipment [data-id="'+id+'"]')
  const switchView=id=>page.locator('#equipment [data-axis-view="'+id+'"]').click()
  const drain=async()=>assert.ok(await page.evaluate(async()=>!!await behaviorLink.flush()))
  const monitor=async()=>assert.deepEqual(await page.evaluate(()=>{
    const conditions=conditionSources('A')
    const sample=(x,y)=>{
      paintSample({...idleReport,axes:[x,y]})
      return conditions.filter(k=>sourceActive(k)&&k.id.startsWith('LS')).map(k=>k.id).sort()
    }
    return [sample(.4,-.4),sample(.65,-.75),sample(0,0)]
  }),[['LS'],['LS','LS X','LS X+','LS Y','LS Y−'],[]])
  const go=async i=>{await page.evaluate(i=>actionsView.go(i),i);await drain()}
  const state=()=>page.evaluate(()=>({input:active().in,open:board().open,half:board().halves||[]}))
  const preview=async(id,role)=>{
    const before=await state()
    await page.locator('#views [data-mode=both]').click()
    const control=page.locator('#left .mini .featured.'+role+'[data-port="'+id+'"]')
    await control.waitFor({state:'visible'})
    await page.locator('#left .ports .mapped [data-port="'+id+'"]').click()
    await page.waitForFunction(()=>mode==='in')
    assert.deepEqual(await state(),before)
  }
  const split=async id=>{
    await key(id).click({button:'middle'})
    await page.locator('.buildTools [data-command=split]').first().click()
    await drain()
  }
  const whole={input:['LS'],open:[],half:[]}
  assert.deepEqual(await state(),whole)
  await monitor()
  // An output recalls the X axis. Replaying that binding must not expand LS.
  await go(1)
  await page.evaluate(()=>bind('out','键盘 / Q'))
  await drain()
  assert.deepEqual(await state(),{...whole,input:['LS X']})
  assert.deepEqual(await page.evaluate(()=>settingsFor('in','LS X').axisBand),[35,90])
  await preview('LS X','rail')
  await go(0)
  await split('L3')
  const opened={...whole,open:['LS']}
  assert.deepEqual(await state(),opened)
  await preview('LS','stick')
  await monitor()
  await go(1)
  await key('LS X').waitFor({state:'visible'})
  await go(2)
  await page.locator('#equipment [data-recall="LS Y−"]').click()
  await drain()
  assert.deepEqual(await state(),{...opened,input:['LS Y−']})
  await preview('LS Y−','rail')
  await switchView('LS Y−')
  await drain()
  await key('LS Y−').waitFor({state:'visible'})
  // First reveal from history has no saved pair positions. Keep both rails
  // clear of the other controls, including the detached press button.
  assert.deepEqual(await page.evaluate(()=>{
    const keys=[...document.querySelectorAll('#equipment .pad .control')].filter(b=>b.offsetWidth)
    const rect=b=>b.getBoundingClientRect()
    return keys.filter(a=>parentAxis(a.dataset.id)==='LS Y').flatMap(a=>keys.filter(b=>
      a!==b&&rect(a).right>rect(b).left&&rect(a).left<rect(b).right&&
      rect(a).bottom>rect(b).top&&rect(a).top<rect(b).bottom).map(b=>b.dataset.id))
  }),[])
  await go(0)
  const splitBoth={...opened,half:['LS Y']}
  assert.deepEqual(await state(),splitBoth)
  await switchView('LS')
  await drain()
  assert.deepEqual(await state(),{...whole,half:['LS Y']})
  await go(1)
  await switchView('LS X')
  await drain()
  await key('LS Y−').waitFor({state:'visible'})
  // A second layer edits the same physical layout, with a separate mapping.
  await page.locator('#profiles .fiLayerKey').click()
  await page.locator('dialog.fiLayers [data-add]').click()
  await page.locator('dialog.fiLayers input[name=name]').fill('开镜')
  await page.locator('dialog.fiLayers [type=submit]').click()
  await page.waitForFunction(()=>layers.current()?.name==='开镜')
  await createMember(page,'精瞄')
  await split('LS X')
  await monitor()
  await key('LS X+').click()
  await drain()
  await page.locator('#profiles [data-step="1"]').click()
  await page.waitForFunction(()=>!layers.current())
  await go(0)
  assert.deepEqual(await state(),{...splitBoth,half:['LS Y','LS X']})
  await preview('LS','stick')
  await go(1)
  await preview('LS X','rail')
  await switchView('LS X')
  await drain()
  await go(0)
  assert.deepEqual(await state(),splitBoth)
  const p=await page.evaluate(()=>{const d=behaviorLink.open();return d.profiles[d.profile]})
  assert.deepEqual(p.layout.boards.DSE.open,['LS'])
  assert.deepEqual(p.layout.boards.DSE.halves,['LS Y'])
  assert.deepEqual(p.bindings[0].in,['LS'])
  assert.deepEqual(p.bindings[1].in,['LS X'])
  assert.deepEqual(p.bindings[2].in,['LS Y−'])
  assert.deepEqual(p.params['2|in|LS Y−'].axisBand,[-95,-50])
  assert.ok(Object.values(p.behaviorLayers[0].rows).some(row=>row.in?.includes('LS X+')))
  await page.evaluate(()=>deviceLibrary.select(0))
  await drain()
  await page.evaluate(()=>deviceLibrary.select(1))
  await drain()
  await go(0)
  assert.deepEqual(await state(),splitBoth)
  await key('LS Y−').waitFor({state:'visible'})
}
async function createMember(page,name){
  const dialog=page.locator('dialog.actionManager[open]')
  await dialog.locator('[data-new]').click()
  await dialog.locator('[name=action]').fill(name)
  await dialog.locator('[type=submit]').click()
  await dialog.waitFor({state:'hidden'})
}
async function checkLayerNavigation(page){
  const click=s=>page.locator(s).click()
  const add=async(host,name)=>{
    await click(host+' .fiLayerKey')
    await click('dialog.fiLayers [data-add]')
    await page.locator('dialog.fiLayers input[name=name]').fill(name)
    await click('dialog.fiLayers [type=submit]')
    await createMember(page,name==='商店'?'新行为 1':'新行为 2')
  }
  const expectLayer=async (layer,action)=>{
    await page.waitForFunction(name=>layers.current()?.name===name,layer)
    assert.deepEqual(await page.evaluate(()=>[db.names[current],actionsView.list().map(i=>db.names[i])]),[action,[action]])
  }
  await click('#library')
  await click('#overlay [data-create=profile]')
  await page.locator('#newName').fill('操作层导航')
  await page.locator('#newName').press('Enter')
  await click('#overlay [data-close]')
  const before=await page.evaluate(()=>db.actionIds[current])
  await add('#profiles','商店')
  await expectLayer('商店','新行为 1')
  // Navigate immediately, with the native save still in charge of its acknowledgement.
  await click('#profiles [data-step="1"]')
  await page.waitForFunction(()=>!layers.current())
  assert.equal(await page.evaluate(()=>db.actionIds[current]),before)
  await click('#profiles [data-step="-1"]')
  await expectLayer('商店','新行为 1')
  await page.locator('#equipment [data-id=X]').click({button:'right'})
  await add('#detail','驾驶')
  await expectLayer('驾驶','新行为 2')
  await click('#detail [data-step="1"]')
  await expectLayer('商店','新行为 1')
  assert.match(await page.locator('#bind').innerText(),/新行为 1/)
  await click('#strip .scopeLabel')
  assert.equal(await page.locator('#strip .scopeLabel b').innerText(),'全部')
  for(const [width,height] of [[1100,800],[1366,768],[1444,928]]){
    await page.setViewportSize({width,height})
    await page.waitForFunction(()=>Math.abs(parseFloat(getComputedStyle(document.querySelector('#detail')).getPropertyValue('--rig-scale'))-Math.min(innerWidth/1680,innerHeight/960))<.001)
    const [scope,action,addAction,rig]=await Promise.all(['#strip .scopeLabel','#strip [aria-pressed=true]','#newAction','.buttonRig'].map(s=>page.locator(s).boundingBox()))
    assert.ok(scope.y>=0&&scope.y+scope.height<action.y)
    assert.ok(action.y+action.height<addAction.y&&addAction.y+addAction.height<rig.y)
    for(const b of [scope,action,addAction])assert.ok(Math.abs(b.x+b.width/2-width/2)<1)
  }
  if(process.env.FI_TURN_SHOTS){
    await page.mouse.move(20,20)
    await page.screenshot({path:path.join(process.env.FI_TURN_SHOTS,'layer-strip.png')})
  }
  assert.deepEqual(await page.evaluate(()=>actionsView.list().map(i=>db.names[i])),['新行为 1'])
  await page.locator('#strip .scopeLabel').click({button:'right'})
  await expectLayer('商店','新行为 1')
  await click('#back')
  await page.locator('#detail').waitFor({state:'hidden'})
  assert.equal(await page.evaluate(()=>behaviorLink.drain()),true)
  const data=await page.evaluate(()=>behaviorLink.open())
  const p=data.profiles[data.profile]
  for(const [name,title] of [['商店','新行为 1'],['驾驶','新行为 2']]){
    const i=data.names.indexOf(title),id=data.actionIds[i]
    const rows=p.behaviorLayers.find(l=>l.name===name).rows
    assert.deepEqual(Object.keys(rows).filter(k=>rows[k].member),[id])
    assert.ok(!p.bindings[i]?.in.length&&!p.bindings[i]?.out.length)
    assert.ok(!data.history[i]?.in.length&&!data.history[i]?.out.length)
  }
}
async function checkSurfacePreset(page,method){
  await page.evaluate(async()=>{
    layers.select('shop')
    current=9
    render()
    await behaviorLink.flush()
  })
  const before=await page.evaluate(()=>structuredClone(db.history[9]))
  if(method==='surface-chip'){
    await page.locator('.recall [data-recall="触摸板"]').click()
    const options=page.locator('.mappingReview[open] section button')
    assert.equal(await options.count(),0)
    assert.equal(await page.evaluate(()=>bindingHistory.records(9,'in','触摸板').length),1)
  }else await page.locator('#equipment [data-id="触摸板"]').first().click()
  await page.waitForFunction(()=>profile().bindings[9]?.in.includes('触摸板'))
  await page.evaluate(()=>behaviorLink.drain())
  const expected=15
  assert.deepEqual(await page.evaluate(()=>[
    profile().params['9|in|触摸板'].touchInput[0].op.distance,
    profile().touchBoard.zones[1].input.distance,
    layers.base().touchBoard.zones[1].input.distance,
    profile().bindings[9].out,
    db.history[9]
  ]),[expected,expected,40,['键盘 / F'],before])
}
async function checkLayerPresets(page){
  const selectLayer=async()=>{await page.locator('#profiles [data-step="1"]').click()
    await page.waitForFunction(()=>layers.current()?.name==='开镜')}
  await selectLayer()
  assert.deepEqual(await page.evaluate(()=>[settingsFor('in','X').hold,settingsFor('out','键盘 / Q').hz]),[250,12])
  // Table preview uses the row's own layer. Its ordinal is still the native
  // ordinal even though the preferred option renders first.
  await page.evaluate(()=>{
    tableImport.begin()
    tableImport.add({rows:[[{x:5,y:0,w:80,h:20,text:'瞄准',score:1},{x:150,y:0,w:25,h:20,text:'Q',score:1}]],image:''})
    tableImport.preview()
  })
  const picker=page.locator('#importKeys select[aria-label="输出参数"]')
  assert.equal(await picker.count(),0)
  assert.deepEqual(await page.evaluate(()=>bindingHistory.records(0,'out','键盘 / Q').map(x=>x.variant)),[1])
  await page.locator('#importKeys section .layerSelect').selectOption('base')
  assert.equal(await picker.count(),0)
  assert.deepEqual(await page.evaluate(()=>bindingHistory.records(0,'out','键盘 / Q','').map(x=>x.variant)),[0])
  await page.locator('#importKeys section .layerSelect').selectOption('layer:new-ads')
  assert.equal(await picker.count(),0)
  assert.deepEqual(await page.evaluate(()=>bindingHistory.records(0,'out','键盘 / Q').map(x=>x.variant)),[1])
  await page.locator('#importKeys [data-confirm]').click()
  await page.locator('#importKeys [data-undo]').waitFor()
  const values=()=>page.evaluate(()=>[profile().params['0|in|X']?.hold,profile().params['0|out|键盘 / Q']?.hz])
  assert.deepEqual(await values(),[250,12])
  await page.locator('#importKeys [data-undo]').click()
  await page.locator('#importKeys [data-undo]').waitFor({state:'hidden'})
  await page.locator('#importKeys [data-dismiss]').click()
  await page.locator('.recall [data-recall="X"]').click()
  const options=page.locator('.mappingReview[open] section button')
  assert.equal(await options.count(),0)
  assert.deepEqual(await page.evaluate(()=>bindingHistory.records(0,'in','X').map(x=>x.settings.hold)),[250])
  await page.waitForFunction(()=>profile().bindings[0]?.in.includes('X'))
  await page.evaluate(()=>behaviorLink.drain())
  assert.deepEqual(await values(),[250,12])
  assert.deepEqual(await page.evaluate(()=>layers.base().bindings[0]?.in||[]),[])
  // Switch back to a clean profile with both variants. A direct device
  // click takes the unique local setting without displaying the chooser.
  await page.evaluate(async()=>{
    layers.select(null)
    const fresh=blank('另一配置')
    fresh.behaviorLayers=[{id:'ads-2',name:'开镜',port:'LT',mode:'hold',rows:{}}]
    db.profile=db.profiles.push(fresh)-1
    current=0;render();save()
    await behaviorLink.drain()
  })
  await selectLayer()
  await page.locator('#equipment [data-id=X]').click()
  await page.waitForFunction(()=>profile().bindings[0]?.in.includes('X'))
  await page.evaluate(()=>behaviorLink.drain())
  assert.equal(await options.count(),0)
  assert.deepEqual(await values(),[250,12])
}
async function checkFirstClick(page,method,operations,errors){
  const i=method.includes('hold')?0:1,output=i?'键盘 / K':'键盘 / J'
  await page.locator('#library').click()
  await page.locator('#overlay [data-create=profile]').click()
  await page.locator('#newName').fill('空白配置')
  await page.locator('#newName').press('Enter')
  await page.locator('#overlay [data-close]').click()
  await page.evaluate(()=>behaviorLink.drain())
  if(i)await page.locator('#actions [data-action="1"]').click()
  assert.equal(await page.evaluate(()=>current),i)
  // Do not flush the default layout and newly visited action before clicking.
  if(method.endsWith('-out')){
    await page.locator('#views [data-mode=out]').click()
    await page.locator('[data-family="键盘"]:visible').click()
    await page.locator('#equipment [data-id="'+output+'"]').click()
  }else await page.locator('#equipment [data-id=X]').click()
  await page.waitForFunction(()=>profile().bindings[current]?.in.includes('X')||!$('#finishResult').hidden)
  await page.evaluate(()=>behaviorLink.drain())
  assert.deepEqual(errors,[])
  assert.deepEqual(operations,method.endsWith('-out')?[]:['bind'])
  const p=await page.evaluate(()=>profile())
  assert.equal(p.name,'空白配置')
  assert.deepEqual(p.bindings[i].in,['X'])
  assert.deepEqual(p.bindings[i].out,[output])
  const params=p.params[i+'|in|X']
  assert.equal(params.trigger,i?'松开':'长按')
  assert.equal(i?params.releaseMs:params.hold,i?300:1100)
  assert.deepEqual(p.bindings[1-i]?.in??[],[])
  assert.deepEqual(p.bindings[1-i]?.out??[],[])
}
async function checkPreset(page,method,operations){
  await page.evaluate(method=>{
    // Visiting another empty row leaves a local edit. Its save must not
    // invalidate a choice that still has the same candidates.
    actionsView.go(2)
    actionsView.go(0)
    if(method==='choose'){
      save() // The dialog opens before this acknowledgement arrives.
      behaviorLink.choose()
    }else bind('in','X')
  },method)
  if(method==='stale'){
    await page.evaluate(()=>behaviorLink.execute({op:'forget',action:'aim',side:'in',port:'X'}))
    await page.locator('.mappingReview[open] section button').filter({hasText:'长按'}).click()
    assert.match(await page.locator('#finishResult').innerText(),/重新选择/)
    assert.deepEqual(operations,['forget'])
    assert.deepEqual(await page.evaluate(()=>active().in),[])
    return
  }
  await page.locator('.mappingReview[open] section button').filter({hasText:'长按'}).click()
  await page.waitForFunction(()=>active().in.includes('X'))
  const values=await page.evaluate(()=>[profile().params['1|in|X'].exclusive,
    profile().params['0|in|X'].exclusive,profile().params['0|in|X'].hold])
  assert.deepEqual(operations,[method])
  assert.deepEqual(values,[true,true,610])
}
async function checkChordEdits(page){
  const drain=async()=>assert.ok(await page.evaluate(()=>behaviorLink.drain()))
  const selectAction=i=>page.locator('#strip [data-index="'+i+'"]').click()
  const plus=page.locator('#detail .addMember')
  const members=page.locator('#detail .memberSlot')
  const title=page.locator('#detail .keyReadout h3')
  const press=page.locator('#bind')
  const checkMembers=async(expected,trigger='按下')=>{
    await drain()
    assert.equal(await title.innerText(),'组合键')
    assert.deepEqual(await members.evaluateAll(keys=>keys.map(k=>k.querySelector('.removeMember').value)),expected)
    const p=await page.evaluate(()=>settingsFor('in','X'))
    assert.deepEqual(p.members,expected)
    assert.equal(p.trigger,trigger)
  }
  // X is already bound as an ordinary press. Each member edit goes through
  // autosave before the next click. Only explicit rebinding changes the trigger.
  await page.locator('#actions [data-action="1"]').click()
  await page.locator('#equipment [data-id=X]').click({button:'right'})
  assert.equal(await title.innerText(),'普通按压')
  await page.locator('.buttonRig [data-row="4"] .laneName').click()
  await page.locator('.choosePartner').click()
  assert.ok(await plus.evaluate(el=>el.matches(':open')))
  await page.keyboard.press('Escape')
  await plus.selectOption('Y')
  await checkMembers(['Y'])
  await plus.selectOption('B')
  await checkMembers(['Y','B'])
  await members.first().selectOption('A')
  await checkMembers(['A','B'])
  await members.last().selectOption({label:'删除'})
  await checkMembers(['A'])
  await page.locator('.chords [data-key=order][data-value=ordered]').click()
  await checkMembers(['A'])
  assert.match(await press.innerText(),/改绑/)
  await press.click()
  await checkMembers(['A'],'组合键')
  await selectAction(0)
  assert.equal(await title.innerText(),'双击')
  await selectAction(1)
  await checkMembers(['A'],'组合键')
  assert.equal(await page.evaluate(()=>settingsFor('in','X').order),'ordered')
  await selectAction(0)
  await page.keyboard.press('Escape')

  // A touch area can have an ordinary press bound alongside a draft chord.
  await page.locator('#equipment [data-id="触摸板"]').click({button:'right'})
  await page.locator('.tpFlow [data-stage=zones]').click()
  await page.locator('.touchRig [data-menu=type]').selectOption('click')
  await drain()
  await press.click()
  await drain()
  await page.locator('.touchRig').getByText('组合键',{exact:true}).click()
  await plus.selectOption('Y')
  await drain()
  await page.evaluate(()=>render())
  assert.match(await page.locator('.tpGestures .editing').innerText(),/组合键/)
  assert.equal(await members.count(),1)
  await selectAction(1)
  await selectAction(0)
  assert.match(await page.locator('.tpGestures .editing').innerText(),/普通按压/)
}
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true})
  const folder=fs.mkdtempSync(path.join(require('node:os').tmpdir(),'orbit-picker-'))
  const cases=['pad','defaults','surface-chip','surface-mark','m08-hold','m08-release','m08-hold-out','m08-release-out','choose','bind','stale','chord','layer','navigation','axes','travel']
  try{
    for(const method of cases)await check(browser,method,folder)
    console.log('PASS',cases.join(', '),'including virtual pad defaults, promotion, quick edits and undo, gyro and stick defaults, pose slots and direction groups, surface history chip and device preset, M08 first click X and J/K, preset choices across autosave, stale rejection, chord edits, layer-specific OCR / manual recall and new layer navigation, shared stick / axis layouts and range drag commits')
  }finally{
    await browser.close()
    for(const name of cases)fs.rmSync(path.join(folder,name+'.json'),{force:true})
    fs.rmdirSync(folder)
  }
})().catch(e=>{console.error(e);process.exitCode=1})
