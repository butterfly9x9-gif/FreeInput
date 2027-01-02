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
    window.orbitSources=true
    const initial=window.freeInputMapping=JSON.parse(localStorage.host||'{"revision":0,"document":null}')
    let snapshot=structuredClone(initial),version=0
    const queue=[]
    window.runtime={
      commands:[],writes:[],hold:false,valid:true,
      sensor(calibration,state='paused',hasBias=false,offset=0){
        emit({type:'freeinput-sensors',version:version+offset,report:calibration?
          {canCalibrate:calibration!=='collecting',state,calibration,samples:751,hasBias}:null})
      },
      event(state,text=state,warning=false){emit({type:'freeinput-live',state,version,text,warning})},
      reviewGravity(requestId,gravityReview){
        emit({type:'freeinput-live',state:'starting',version,requestId,gravityReview})
      },
      review(requestId,extra={},offset=0){
        emit({type:'freeinput-live',state:'starting',version:version+offset,requestId,
          review:{actions:2,skipped:[],partial:[],hiding:'HidHide 临时隐藏所选手柄，FreeInput 仍可读取。停止后恢复原设置。',
            devices:null,...extra}})
      },
      acknowledgeStart(index){
        const expected=snapshot.revision++
        snapshot.document.history[index]={in:['A'],out:['键盘 / Q'],
          settings:{[index+'|in|A']:{trigger:'按下'}}}
        emit({type:'freeinput-started',expected,...structuredClone(snapshot)})
        return snapshot.revision
      },
      reply(error){
        const req=queue.shift()
        const {id,type,finish,document,edits=[]}=req
        if(error)return emit({type,id,error})
        if(document)snapshot.document=document
        for(const edit of edits){
          const key=edit.path.at(-1)
          const owner=edit.path.slice(0,-1).reduce((o,k)=>o[k],snapshot.document)
          if(edit.erase)delete owner[key];else owner[key]=edit.value
        }
        if(document||edits.length)snapshot.revision++
        localStorage.host=JSON.stringify(snapshot)
        if(finish)version++
        emit({type,id,...structuredClone(snapshot),pending:[],checks:[],issues:{},version,
          validated:finish&&this.valid,liveReady:finish&&this.valid&&!!req.sourceKey})
      }
    }
    host.postMessage=req=>{
      if(req.type==='freeinput-maintenance'){
        if(req.action!=='inspect')throw Error('Unexpected device write')
        return emit({type:req.type,id:req.id,status:{administrator:false,
          hidHide:{state:'ready',path:'test',version:'1.5.230.0'},virtualOutput:{state:'registered',version:'2.0.0.2201',
            detail:'基础驱动包已发现。登记和版本不代表设备能创建，请通过输出自检确认。',usbip:'12.1.30.403'},recovery:{state:'clear'}}})
      }
      if(req.type==='freeinput-live')runtime.commands.push(req)
      if(req.type!=='freeinput-mapping')return
      runtime.writes.push(req)
      queue.push(structuredClone(req))
      if(!runtime.hold)setTimeout(()=>runtime.reply(),1)
    }
  })
  await page.goto('https://appassets.local/index.html?v=mapping')
  const chip=page.locator('#finish')
  const label=()=>chip.getAttribute('aria-label')
  const lit=()=>chip.evaluate(el=>el.hasAttribute('data-powered'))
  const commands=()=>page.evaluate(()=>runtime.commands.map(c=>c.cmd))
  const show=async name=>{
    if(!shots)return
    await page.mouse.move(30,400)
    await page.waitForTimeout(500)
    await page.screenshot({path:path.join(shots,name+'.png')})
  }
  const enter=()=>page.evaluate(async()=>{await behaviorLink.drain();changeMode('in')})
  const drag=async distance=>{
    const box=await chip.boundingBox(),x=box.x+box.width/2,y=box.y+20
    await page.mouse.move(x,y);await page.mouse.down()
    await page.mouse.move(x+distance,y,{steps:5})
    await page.mouse.up()
  }
  await enter()
  assert.equal(await label(),'启动映射')
  assert.equal(await page.evaluate(()=>inputKind()),'扩展 9 键')
  await chip.click()
  await page.waitForFunction(()=>!$('#finish').hasAttribute('data-busy'))
  assert.match(await page.locator('#finishResult').innerText(),/连接/)
  assert.deepEqual(await commands(),[])
  await page.evaluate(async()=>{
    window.edge=sourceModel.describe({key:'edge',vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',
      buttons:17,axes:6,hats:1,contacts:2,gyro:1,accel:1})
    deviceBar.syncSources([edge],edge)
    await behaviorLink.drain()
  })
  await page.locator('#equipment [data-id=BackL]').click({button:'middle'})
  const field=page.locator('.componentTitle input')
  await field.fill('左拨片')
  await field.press('Enter')
  await page.evaluate(async()=>{
    await behaviorLink.drain()
    deviceBar.syncSources([],null)
  })
  await page.reload()
  await enter()
  assert.deepEqual(await page.evaluate(()=>[inputKind(),displayName('BackL'),activeInput]),['DSE','左拨片',null])
  await page.evaluate(async()=>{
    const edge=sourceModel.describe({key:'edge',vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',
      buttons:17,axes:6,hats:1,contacts:2,gyro:1,accel:1})
    const hid=sourceModel.describe({key:'hid',vendor:1,product:2,driver:'generic-hid',buttons:18,axes:7,hats:1})
    for(const controller of [edge,hid])db.profiles.push({...blank('游戏'),libraryId:'game',controller})
    deviceLibrary.select(2)
    await behaviorLink.drain()
  })
  await page.reload()
  await enter()
  assert.deepEqual(await page.evaluate(()=>[inputKind(),hidKeys.length,hidAxes.length]),['通用 HID',18,7])
  const offlineBar=page.locator('#equipment .devices')
  assert.equal(await offlineBar.locator('button').count(),0)
  assert.match(await offlineBar.innerText(),/未连接手柄/)
  await page.locator('#library').click()
  await page.locator('.profileTag[data-profile="1"]').click()
  assert.deepEqual(await page.locator('#overlay [data-profile-action]').allInnerTexts(),['导入','改名','导出','删除'])
  await show('library')
  await page.locator('#overlay [data-profile-action=rename]').click()
  assert.equal(await page.locator('#newName').inputValue(),'游戏')
  await show('rename')
  await page.locator('#nameDialog [type=button]').click()
  await page.locator('#overlay [data-profile-action=delete]').click()
  assert.equal(await page.locator('.removeProfile input').isChecked(),false)
  await show('confirm')
  await page.locator('.removeProfile input').check()
  assert.match(await page.locator('.removeProfile p').innerText(),/DualSense Edge.*通用 HID/)
  await page.locator('.removeProfile [data-cancel]').click()
  assert.equal(await page.locator('.profileTag').count(),2)
  assert.ok(await page.evaluate(async()=>{
    const saved=db.profiles.length,original=db.profile
    overlay.close()
    for(let i=0;i<24;++i)db.profiles.push(blank('游戏 '+i))
    db.profile=db.profiles.length-1
    showOverlay('library')
    await Promise.resolve()
    const frame=overlay.querySelector('.profileList').getBoundingClientRect()
    const inView=selector=>{
      const rect=overlay.querySelector(selector).getBoundingClientRect()
      return rect.top>=frame.top&&rect.bottom<=frame.bottom
    }
    const ok=inView('.profileTitle[aria-pressed=true]')&&inView('.profileCommands')
    db.profiles.length=saved
    db.profile=original
    paintLibrary()
    return ok
  }),'active profile and actions scroll into view')
  await page.evaluate(()=>overlay.close())
  assert.equal(await page.locator('#equipment [data-id=BackL]').count(),1)
  assert.equal(await page.locator('#equipment [data-id=HidButton1]').count(),0)
  assert.equal(await offlineBar.innerText(),'未连接手柄')
  await show('offline')
  await page.evaluate(()=>showOverlay('settings'))
  assert.equal(await page.locator('#hideController').isChecked(),true)
  await show('settings')
  await page.locator('[data-drivers]').click()
  await page.locator('[data-maintenance=probe]').waitFor()
  await show('drivers')
  await page.locator('.driverReport [data-return]').click()
  assert.ok(await page.locator('[data-session-gyro]').isHidden())
  await page.evaluate(()=>runtime.sensor('idle'))
  await page.locator('[data-recalibrate]').click()
  assert.deepEqual(await commands(),['calibrate'])
  await page.evaluate(()=>{runtime.commands.length=0;runtime.sensor('collecting')})
  assert.ok(await page.locator('[data-recalibrate]').isDisabled())
  await page.evaluate(()=>runtime.sensor('ready'))
  assert.match(await page.locator('[data-session-gyro]').innerText(),/751/)
  await show('sensors')
  await page.evaluate(()=>runtime.sensor(null))
  await page.evaluate(()=>overlay.close())
  await page.evaluate(async()=>{
    showOverlay('settings')
    if(overlay.querySelector('select#source'))throw Error('manual layout override')
    overlay.close()
    await behaviorLink.drain()
    const edge=profile().controller
    deviceBar.syncSources([edge],edge)
    bind('in','A');bind('out','键盘 / Q')
    await behaviorLink.drain()
    runtime.event('ready')
  })
  assert.deepEqual(await commands(),[])
  assert.equal(await lit(),false)
  await drag(20)
  assert.deepEqual(await commands(),[])
  await page.evaluate(()=>runtime.hold=true)
  await drag(-30)
  await chip.click()
  assert.equal(await label(),'启动中')
  assert.deepEqual(await commands(),[])
  await page.evaluate(()=>{profile().name='最新';save();runtime.reply()})
  assert.deepEqual(await commands(),[])
  await page.evaluate(()=>runtime.reply())
  assert.equal(await page.evaluate(()=>runtime.commands[0].version),2)
  assert.deepEqual(await commands(),['start'])
  assert.equal(await lit(),false)
  await page.evaluate(()=>runtime.event('starting'))
  assert.equal(await lit(),false)
  // Edits during startup must wait for the native revision and survive
  // the arrival of the older approved settings.
  assert.equal(await page.evaluate(()=>{
    const n=runtime.writes.length
    const key=current+'|in|A'
    profile().params[key]={trigger:'双击',doubleMs:237}
    save()
    if(runtime.writes.length!==n)return 'sent while starting'
    const revision=runtime.acknowledgeStart(current)
    if(runtime.writes.length!==n||profile().params[key].doubleMs!==237||
      db.history[current].settings[key].trigger!=='按下')return 'overwrote tuning'
    runtime.event('paused','映射已启动 · 切出 FreeInput 后生效')
    const req=runtime.writes.at(-1)
    if(runtime.writes.length!==n+1||req.finish||req.revision!==revision||
      req.edits.some(e=>e.path[0]==='history'))return 'stale revision'
    runtime.reply()
    return 'ok'
  }),'ok')
  assert.equal(await lit(),true)
  assert.equal(await label(),'停止映射')
  await show('paused')
  await page.evaluate(()=>{runtime.event('active');render()})
  assert.equal(await lit(),true)
  assert.equal(await page.locator('#quickPair').isVisible(),false)
  await page.evaluate(()=>runtime.event('waiting'))
  assert.equal(await lit(),false)
  assert.equal(await label(),'停止映射')
  await page.evaluate(()=>runtime.event('paused'))
  await drag(-25)
  assert.deepEqual(await commands(),['start'])
  await drag(30)
  assert.deepEqual(await commands(),['start','stop'])
  await page.evaluate(()=>runtime.event('release'))
  assert.equal(await label(),'重试释放')
  await chip.click()
  assert.deepEqual(await commands(),['start','stop','stop'])
  await page.evaluate(()=>runtime.event('idle'))
  assert.equal(await label(),'启动映射')
  await chip.click()
  await page.evaluate(()=>runtime.reply('写入失败'))
  assert.equal(await label(),'启动映射')
  assert.deepEqual(await commands(),['start','stop','stop'])
  await chip.click()
  await page.evaluate(()=>{runtime.valid=false;runtime.reply()})
  assert.deepEqual(await commands(),['start','stop','stop'])
  await chip.click()
  await page.evaluate(()=>{runtime.valid=true;runtime.reply()})
  await page.evaluate(()=>runtime.event('idle','已取消启动'))
  assert.equal(await label(),'启动映射')
  assert.equal(await lit(),false)
  assert.deepEqual(await commands(),['start','stop','stop','start'])
  const panel=page.locator('dialog.startReview')
  const begin=async()=>{
    await chip.click()
    await page.evaluate(()=>runtime.reply())
    assert.equal(await label(),'启动中')
  }
  const last=()=>page.evaluate(()=>runtime.commands.at(-1))
  await begin()
  const attempt=await last()
  await page.evaluate(()=>runtime.review('expired',{},-1))
  assert.equal(await panel.count(),0)
  await page.evaluate(()=>runtime.review('first'))
  assert.equal(await panel.locator('button:focus').innerText(),'取消')
  await show('start-hiding')
  await page.keyboard.press('Escape')
  await page.waitForFunction(()=>runtime.commands.at(-1).cmd==='answer')
  assert.deepEqual(await last(),{cmd:'answer',accepted:false,requestId:'first',type:'freeinput-live',version:attempt.version})
  await page.evaluate(()=>runtime.event('idle'))
  await begin()
  await page.evaluate(()=>runtime.review('second',{skipped:['「换弹」缺少输出'],partial:['「瞄准」缺少加速度计，跳过四元数输入，其他输入仍可用'],
    devices:'将创建 DSE 虚拟手柄。官方组件可能安装或更新驱动、配置 GameInput。'}))
  assert.match(await panel.innerText(),/仅使用可用输入.*1[\s\S]*本次跳过.*1/)
  await show('start-mixed')
  await panel.locator('.primary').click()
  assert.equal((await last()).accepted,true)
  assert.equal((await last()).requestId,'second')
  assert.equal(await lit(),false) // Only a live host receipt lights the chip.
  await page.evaluate(()=>{runtime.event('starting');runtime.reviewGravity('gravity','rejected')})
  assert.match(await panel.innerText(),/加速度计异常[\s\S]*简单模式/)
  await panel.getByText('仍用四元数').click()
  assert.equal((await last()).accepted,true)
  assert.equal((await last()).requestId,'gravity')
  assert.equal(await lit(),false)
  await page.evaluate(()=>{runtime.event('paused');runtime.event('idle')})
  await begin()
  await page.evaluate(()=>runtime.reviewGravity('skip','unconfirmed'))
  await panel.getByRole('button',{name:'跳过四元数'}).click()
  assert.equal((await last()).accepted,false)
  assert.equal((await last()).requestId,'skip')
  await page.evaluate(()=>runtime.event('idle'))
  await begin()
  await page.evaluate(()=>runtime.review('lost',{skipped:Array(60).fill('「<img>」缺少输入')}))
  assert.equal(await panel.locator('img').count(),0)
  assert.equal(await panel.locator('section').evaluate(el=>el.scrollHeight>el.clientHeight),true)
  assert.ok(await panel.locator('.primary').isVisible())
  await page.evaluate(()=>runtime.event('idle','计划已失效'))
  assert.equal(await panel.count(),0)
  assert.equal((await last()).cmd,'start')
  await begin()
  await page.evaluate(()=>runtime.review('cancelled'))
  await panel.getByText('取消',{exact:true}).click()
  assert.equal((await last()).accepted,false)
  await page.evaluate(()=>runtime.event('idle'))
  await calibrationChecks(page,begin,show)
  await wheelChecks(page,show)
  await actionEditorChecks(page)
  assert.deepEqual(errors,[])
  console.log('PASS: autosave, offline profile variants, versioned start, reconnect, drag to stop, release and cancel')
}
async function calibrationChecks(page,begin,show){
  const result=page.locator('#finishResult')
  const text=()=>result.innerText()
  const board=page.locator('#finish')
  const reset=()=>page.evaluate(()=>{runtime.sensor(null);runtime.event('idle')})
  await begin()
  await page.clock.install()
  await page.evaluate(()=>{
    runtime.event('starting')
    runtime.sensor('idle')
  })
  assert.equal(await board.getAttribute('aria-label'),'启动中')
  await page.evaluate(()=>runtime.event('paused','实体手柄已隐藏 · 切出 FreeInput 后生效'))
  assert.match(await text(),/自动校准.*10 秒/)
  assert.equal(await board.getAttribute('aria-label'),'停止映射')
  assert.equal(await result.locator('button').count(),0)
  await show('gyro-start')
  await page.evaluate(()=>{
    runtime.sensor('observing')
    render()
    runtime.sensor('ready','paused',true,-1)
  })
  assert.ok(await result.isVisible())
  assert.match(await text(),/自动校准/)
  await page.clock.fastForward(10500)
  assert.ok(await result.isVisible())
  await page.evaluate(()=>{
    runtime.sensor('idle','active')
    runtime.event('active','映射运行中 · 实体手柄已隐藏')
  })
  await page.clock.fastForward(2500)
  assert.match(await text(),/校准未完成.*手动校准/)
  await show('gyro-retry')
  await page.evaluate(()=>runtime.sensor('ready','active',true))
  assert.match(await text(),/^映射运行中 · 实体手柄已隐藏/)
  assert.ok(await result.getByText('试运行 ↗').isVisible())
  await page.clock.fastForward(10100)
  assert.ok(await result.isHidden())
  await reset()
  for(const phase of ['ready','unavailable']){
    await begin()
    await page.evaluate(phase=>{
      runtime.sensor(phase)
      runtime.event('paused','切出 FreeInput 后生效')
    },phase)
    assert.match(await text(),/^切出 FreeInput 后生效/)
    await reset()
  }
  await begin()
  await page.evaluate(()=>{
    runtime.sensor('collecting')
    runtime.event('paused','切出后生效')
  })
  assert.match(await text(),/静置约 3 秒/)
  await page.evaluate(()=>runtime.sensor('failed','paused',true))
  assert.match(await text(),/校准失败.*保留上次/)
  await page.evaluate(()=>runtime.sensor('failed'))
  assert.match(await text(),/校准失败.*重试/)
  await page.evaluate(()=>{runtime.sensor('observing');runtime.event('waiting','输入断开')})
  assert.equal(await text(),'输入断开')
  await page.evaluate(()=>{runtime.sensor('idle');runtime.event('paused','恢复映射')})
  assert.match(await text(),/自动校准/)
  await board.click()
  assert.ok(await result.isHidden())
  await page.evaluate(()=>{runtime.sensor('ready');runtime.event('error','输出释放失败')})
  assert.match(await text(),/输出释放失败/)
  await begin()
  await page.evaluate(()=>{
    runtime.sensor('observing')
    runtime.event('paused','加速度计异常，已停用四元数',true)
    runtime.sensor('ready')
  })
  assert.match(await text(),/^加速度计异常/)
  await reset()
  console.log('PASS: live gyro notices, retry, stale state, priority, deferred actions, resume and cancel')
}
async function actionEditorChecks(page){
  await page.emulateMedia({reducedMotion:'reduce'})
  const editor=page.locator('.inlineName')
  const state=button=>button.evaluate(b=>{
    const s=getComputedStyle(b)
    return [s.backgroundColor,s.color,s.translate,s.boxShadow,s.padding]
  })
  const ink='rgb(25, 24, 32)',face='rgb(255, 253, 247)'
  const marker='rgb(255, 202, 53)',signal='rgb(255, 113, 154)'
  async function press(button,rest=face,hover=rest){
    await page.mouse.move(20,400)
    const expect=(fill,travel,shadow)=>[fill,ink,travel,shadow,'5px 8px']
    assert.deepEqual(await state(button),expect(rest,'none',ink+' 2px 3px 0px 0px'))
    await button.hover()
    assert.deepEqual(await state(button),expect(hover,'0px -1px',ink+' 2px 4px 0px 0px'))
    await page.mouse.down()
    assert.deepEqual(await state(button),expect(hover,'2px 3px','none'))
    await page.mouse.up()
  }
  const selected=page.locator('#actions button[aria-pressed=true]')
  const remove=editor.locator('[data-del]')
  const original=await page.evaluate(()=>db.names.slice())
  for(const mode of ['in','out','both']){
    await page.evaluate(m=>changeMode(m),mode)
    await (mode==='both'?page.locator('#actionTitle'):selected).click()
    assert.equal(await editor.evaluate(el=>getComputedStyle(el).transitionProperty),'none')
    const fields=editor.locator('input')
    const shadow=field=>field.evaluate(el=>getComputedStyle(el).boxShadow)
    assert.equal(await shadow(fields.first()),marker+' 0px 3px 0px 0px')
    await fields.last().click()
    assert.equal(await shadow(fields.first()),'none')
    assert.equal(await shadow(fields.last()),marker+' 0px 3px 0px 0px')
    await press(remove,face,signal)
    assert.equal(await remove.innerText(),'确认删除')
    assert.equal(await editor.locator('button:focus').innerText(),'取消')
    await press(editor.getByText('取消',{exact:true}))
    assert.deepEqual(await page.evaluate(()=>db.names),original)
  }
  await page.locator('#library').click()
  await page.locator('#overlay [data-pick] b').first().click()
  await press(editor.locator('[data-cancel]'))
  await page.evaluate(()=>{overlay.close();changeMode('in')})
  await page.locator('#equipment [data-id=A]').click({button:'right'})
  await page.locator('#strip button[aria-pressed=true]').click()
  await press(remove,face,signal)
  await page.keyboard.press('Escape')
  assert.ok(await editor.isHidden())
  assert.ok(await page.locator('#detail').isVisible())
  await page.keyboard.press('Escape')
  await selected.click()
  await editor.locator('input').first().fill('改名测试')
  await press(editor.locator('[data-save]'),marker)
  assert.equal(await page.evaluate(()=>actionsView.primary(current)),'改名测试')
  await selected.click()
  await press(remove,face,signal)
  await press(remove,face,signal)
  assert.equal(await page.evaluate(()=>db.names.length),original.length-1)
  console.log('PASS: action editor focus, button colors and travel, rename, both cancel actions and confirmed deletion')
}
async function wheelChecks(page,show){
  await page.evaluate(()=>mappingChip.dismiss())
  const setup=async(mode,count)=>page.evaluate(({mode,count})=>{
    profile().bindings={}
    for(let i=0;i<count;i++)profile().bindings[i]={in:[],out:['键盘 / Q']}
    current=0
    changeMode(mode)
    actionsView.scope(true)
  },{mode,count})
  for(const mode of ['in','out','both']){
    for(let n=1;n<=7;n++){
      await setup(mode,n)
      const rows=await page.evaluate(n=>Array.from({length:n},()=>{
        const labels=[...document.querySelectorAll('#actions button')]
        const visible=labels.filter(b=>!b.inert&&Number(b.style.opacity)>.2)
        const result=[visible.length,visible.filter(b=>b.ariaPressed==='true').length]
        spin(1)
        return result
      }),n)
      for(const row of rows)assert.deepEqual(row,[n,1],mode+' / '+n)
    }
    await setup(mode,2)
    await show('pair-'+mode)
    await page.locator('#actions button[data-action="1"]').click()
    assert.equal(await page.evaluate(()=>current),1)
    await page.keyboard.press('ArrowDown')
    assert.equal(await page.evaluate(()=>current),0)
  }
  await page.emulateMedia({reducedMotion:'no-preference'})
  for(const mode of ['in','out']){
    await setup(mode,2)
    await page.locator('#actions button[data-action="0"]').hover()
    await page.mouse.wheel(0,120)
    await page.waitForFunction(()=>current===1)
    const visible=await page.evaluate(async()=>{
      do{
        await new Promise(requestAnimationFrame)
        if(reel.labels.some(b=>b.inert||Number(b.style.opacity)<.5))return false
      }while(reel.frame)
      return true
    })
    assert.ok(visible,mode+' / both labels during motion')
  }
  console.log('PASS: application confirmation, status invalidation and short filtered wheels')
}
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true})
  try{await check(browser)}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
