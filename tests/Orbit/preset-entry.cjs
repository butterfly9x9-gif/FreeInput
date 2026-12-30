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
  else if(method==='layer')await checkLayerPresets(page)
  else if(method==='navigation')await checkLayerNavigation(page)
  else if(method==='chord')await checkChordEdits(page)
  else await checkPreset(page,method,operations)
  assert.deepEqual(errors,[])
  await page.close()
}
async function checkLayerNavigation(page){
  const click=s=>page.locator(s).click()
  const add=async(host,name)=>{
    await click(host+' .fiLayerKey')
    await click('dialog.fiLayers [data-add]')
    await page.locator('dialog.fiLayers input[name=name]').fill(name)
    await click('dialog.fiLayers [type=submit]')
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
  await click('#strip [data-scope-step="1"]')
  assert.equal(await page.locator('#strip .scopeLabel b').innerText(),'本配置')
  assert.deepEqual(await page.evaluate(()=>actionsView.list().map(i=>db.names[i])),['新行为 1','新行为 2'])
  await click('#strip [data-scope-step="-1"]')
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
  assert.equal(await picker.inputValue(),'1')
  await page.locator('#importKeys section .layerSelect').selectOption('base')
  assert.equal(await picker.inputValue(),'0')
  await page.locator('#importKeys section .layerSelect').selectOption('layer:new-ads')
  assert.equal(await picker.inputValue(),'1')
  await page.locator('#importKeys [data-confirm]').click()
  await page.locator('#importKeys [data-undo]').waitFor()
  const values=()=>page.evaluate(()=>[profile().params['0|in|X']?.hold,profile().params['0|out|键盘 / Q']?.hz])
  assert.deepEqual(await values(),[250,12])
  await page.locator('#importKeys [data-undo]').click()
  await page.locator('#importKeys [data-undo]').waitFor({state:'hidden'})
  await page.locator('#importKeys [data-dismiss]').click()
  await page.locator('.recall [data-recall="X"]').click()
  const options=page.locator('.mappingReview[open] section button')
  const labels=await options.allTextContents()
  assert.match(labels[0],/开镜/)
  assert.match(labels[1],/基础层/)
  await options.nth(1).click()
  await page.waitForFunction(()=>profile().bindings[0]?.in.includes('X'))
  await page.evaluate(()=>behaviorLink.drain())
  assert.deepEqual(await values(),[500,12])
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
  const cases=['m08-hold','m08-release','m08-hold-out','m08-release-out','choose','bind','stale','chord','layer','navigation']
  try{
    for(const method of cases)await check(browser,method,folder)
    console.log('PASS M08 first click X and J/K, preset choices across autosave, stale rejection, chord edits, layer-specific OCR / manual recall and new layer navigation')
  }finally{
    await browser.close()
    for(const name of cases)fs.rmSync(path.join(folder,name+'.json'),{force:true})
    fs.rmdirSync(folder)
  }
})().catch(e=>{console.error(e);process.exitCode=1})
