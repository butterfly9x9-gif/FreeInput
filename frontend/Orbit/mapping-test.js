// --self-test only. The host supplies a throwaway workspace and hits the
// same IPC, persistence and C++ validation paths as a real window.
;(async()=>{
  function check(condition,message){if(!condition)throw new Error(message)}
  if(window.orbitStartupCheck){
    const failed=()=>document.querySelector('#overlay[open] .driverReport [data-component="hidHide"] .driverFlag')
    for(let i=0;i<180&&!failed();i++)await new Promise(resolve=>setTimeout(resolve,50))
    check(failed(),'invalid isolated CLI path must open driver management at startup')
    overlay.close()
  }
  showOverlay('settings')
  try{
    const links=[...overlay.querySelectorAll('.settingsPanel a[target="_blank"]')]
    check(links.length===2,'both repositories are present')
    for(const [i,project] of ['FreeInput','FreeHid'].entries()){
      const opened=await new Promise(resolve=>{
        const bridge=window.chrome.webview
        const timeout=setTimeout(()=>finish(null),3000)
        function finish(url){
          clearTimeout(timeout)
          bridge.removeEventListener('message',receive)
          resolve(url)
        }
        function receive({data}){if(data?.type==='test-project-link')finish(data.url)}
        bridge.addEventListener('message',receive)
        links[i].click()
      })
      check(opened==='https://github.com/SHUxBUTTERFLY/'+project&&overlay.open,'shell project link '+project)
    }
  }finally{overlay.close()}
  async function confirmRun(update=false){
    const ack=await behaviorLink.flush()
    check(ack,'save before simulated native acknowledgement')
    const bridge=window.chrome.webview
    return new Promise(resolve=>{
      function receive({data}){
        if(data?.type!=='freeinput-started')return
        bridge.removeEventListener('message',receive)
        resolve(data)
      }
      bridge.addEventListener('message',receive)
      bridge.postMessage(update?'test-applied':'test-started')
    })
  }
  for(const checks of [[],['跳跃 · 缺少输出']]){
    behaviorLink.details(checks,['瞄准 · 略过四元数输入'])
    const dialog=document.querySelector('.mappingReview[open]')
    check(dialog.querySelector('p').textContent.includes('暂不运行')===!!checks.length&&
      dialog.textContent.includes('瞄准 · 略过四元数输入')&&dialog.textContent.includes('仍')&&
      !!dialog.querySelector('h4')===!!checks.length,'partial input must not read as a stopped behavior')
    dialog.close()
  }
  behaviorLink.details(['操作层「菜单」「购买」缺少输出'],[],['进入「菜单」时基础层暂停'])
  const scopedReview=document.querySelector('.mappingReview[open]')
  check(scopedReview.textContent.includes('基础层暂停')&&scopedReview.textContent.includes('购买')&&
    !scopedReview.textContent.includes('仅使用可用输入'),'inactive layer action must not be partial')
  scopedReview.close()
  let result=await behaviorLink.prepare()
  check(result?.validated,JSON.stringify(result?.checks)||'no reply')
  check(behaviorLink.blocked('Xbox / 主页')&&behaviorLink.blocked('Xbox / 分享')&&
    !behaviorLink.blocked('DSE / 主页'),'protocol capabilities in keyboard / pad editor')
  {
    const p=profile(),before=structuredClone(p.bindings[2])
    const target='鼠标 / 移动',key='2|out|'+target
    p.bindings[2].out.push(target)
    p.params[key]={analogOutput:{paths:{xy:{mode:'angle'}}}}
    const saved=await behaviorLink.flush()
    check(saved.issues[2]?.includes('不兼容'),'editor must expose incompatible bindings on save')
    const compiled=await behaviorLink.prepare()
    check(compiled.validated&&compiled.issues[2]===saved.issues[2]&&!compiled.channels.some(c=>c.id==='A'),
      'finish must keep siblings but exclude all outputs of the draft')
    p.bindings[2]=before
    delete p.params[key]
    check(!(await behaviorLink.flush()).issues[2],'cleared draft warning')
  }
  for(const trigger of ['长按','双击','组合键']){
    profile().params['2|in|A']={trigger,hold:670,doubleMs:240,members:['LB'],order:'held'}
    result=await behaviorLink.prepare()
    check(result.validated,trigger+JSON.stringify(result.checks))
  }
  profile().params['2|in|A']={trigger:'松开',releaseMs:350}
  result=await behaviorLink.prepare()
  check(result.validated,'new core supports timed release')
  const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms))
  async function timedRelease(result){
    mappingTrace.open(result)
    const testKey=document.querySelector('.tracePanel [data-channel="A"]')
    const simulate=down=>testKey.dispatchEvent(new KeyboardEvent(down?'keydown':'keyup',{key:' '}))
    simulate(true);await wait(70);simulate(false)
    window.dispatchEvent(new Event("blur"))
    for(let n=0;n<24&&document.querySelectorAll('.traceScreen li[data-high]').length<2;n++)await wait(50)
    const lines=document.querySelectorAll('.traceScreen li[data-high]')
    check(lines.length===2&&lines[0].textContent.includes('Space')&&lines[0].textContent.endsWith('按下')&&
      lines[1].firstChild.textContent==='350.0'&&lines[1].textContent.endsWith('松开'),'native release trace '+document.querySelector('.traceScreen').innerText)
    document.querySelector('.tracePanel').close()
    await wait(60)
  }
  await timedRelease(result)
  profile().params['2|in|A']={trigger:'长按',hold:650}
  profile().bindings[4]={in:['A'],out:['键盘 / R']}
  result=await behaviorLink.prepare()
  check(result.validated,'independent press and hold · '+JSON.stringify(result.checks))
  delete profile().bindings[4]
  check(!Object.keys(db.history).length,'preparing or testing an edit must not learn')
  profile().bindings[0].in.push('LB')
  await confirmRun()
  const liveGesture=()=>db.history[2].settings['2|in|A'].trigger
  check(liveGesture()==='长按','first received runtime settings')
  profile().params['2|in|A']={trigger:'双击',doubleMs:215}
  await behaviorLink.flush()
  check(liveGesture()==='长按','autosave is not a live replacement')
  await confirmRun(true)
  check(liveGesture()==='双击'&&!db.history[2].variants?.['in|A']?.length,'one run, one gesture')
  profile().params['2|in|A']={trigger:'按下'}
  await confirmRun(true)
  check(db.history[0].in.includes('LB'),'confirmed input')
  profile().bindings[0].in=['LT']
  $('#start').click()
  // Check each physical switch, not just the presence of its printed label.
  const original=activeInput?.key
  // P6 decoder capture of nine DSE USB reports, including motion and both contacts.
  const packets=[32,4096,2048,8192,16384,32768,65536,0,0].map((buttons,i)=>({
    type:'orbit-pad',source:-1,product:0xdf2,transport:'USB',buttons,hat:0,
    axes:Array(4).fill(.003921628),travel:{LT:0,RT:0},gyro:[0,0,0],accel:[0,0,9.80665],
    touch:i===8?[[.50026053,.50046337,3],[1,1,4]]:[[0,0,-1],[0,0,-1]]
  }))
  receivePad(packets[0])
  if(activeInput.key!=='native-1'){
    const select=()=>document.querySelector('#equipment [data-pad="native-1"]')
    if(!select())document.querySelector('#equipment .morePads').click()
    select().click()
  }
  const key=id=>document.querySelector('#equipment .control[data-id="'+id+'"]')
  const tab=document.querySelector('#equipment [aria-pressed=true][data-pad]')
  check(activeInput.kind==='DSE'&&tab?.textContent.includes('DualSense Edge')&&
    getComputedStyle(tab).backgroundColor==='rgb(25, 24, 32)','selected DSE')
  check(!key('P1')&&!key('P4'),'sample board leaked into DSE')
  const buttons=['M1','触摸板','Mute','FnL','FnR','BackL','BackR']
  for(const [i,packet] of packets.entries()){
    receivePad(packet)
    paintSample(nativePads.get(activeInput.key).sample)
    for(const id of buttons){
      const expected=id===buttons[i]||(i===8&&id==='触摸板')
      check(key(id)?.classList.contains('live')===expected,'DSE '+id+' at '+i)
    }
    check(key('触摸板').classList.contains('touch-down')===(i===1),'touch click is separate')
  }
  const dots=key('触摸板').querySelectorAll('.mechanism i:not([hidden])')
  check(dots.length===2&&dots[0].offsetLeft<dots[1].offsetLeft,'DSE contacts')
  check(nativePads.get('native-1').sample.motion?.angular.length===3,'motion snapshot')
  check(Math.abs(nativePads.get('native-1').sample.motion.acceleration[2]-1)<0.001,'accelerometer units')
  inspect(key('陀螺仪'))
  let reading=''
  for(let n=0;n<60;n++){
    receivePad(packets[7])
    await wait(50)
    const page=detail.querySelector('iframe')?.contentDocument
    reading=page?.querySelector('#calibration-state')?.textContent
    if(reading?.includes('设备输入'))break
  }
  check(reading?.includes('设备输入'),'gyro monitor '+reading)
  const gyroWindow=detail.querySelector('iframe').contentWindow
  for(let n=0;n<30&&!gyroWindow.document.body.dataset.observing;n++)await wait(50)
  check(gyroWindow.document.body.dataset.observing==='native','gyro did not reach native observer')
  gyroWindow.writeRig('stages.space.dead',7.25)
  gyroWindow.saveLab()
  check(await behaviorLink.drain(),'workspace drain failed')
  check(profile().params[current+'|in|陀螺仪']?.motion?.stages?.space?.dead===7.25,
    'last gyro edit lost during shutdown')
  // Use the actual WebView editor and native persistence adapter. Switching
  // context while the gyro is focused must neither close it nor edit base.
  {
    const panel=async()=>{
      detail.querySelector('.fiLayerKey').click()
      for(let i=0;i<60&&!document.querySelector('dialog.fiLayers[open]');i++)await wait(50)
      const popup=document.querySelector('dialog.fiLayers[open]')
      check(popup,'layer picker did not open')
      return popup
    }
    const key=current+'|in|陀螺仪',action=db.actionIds[current]
    const dead=p=>p.params[key]?.motion?.stages?.space?.dead
    const layerDialog=await panel()
    layerDialog.querySelector('[data-add]').click()
    const fields=layerDialog.querySelector('form').elements
    fields.name.value='开镜'
    check(layerDialog.querySelector('[data-prop="port"]').value==='LT','DSE L2 activation source')
    layerDialog.querySelector('[type=submit]').click()
    check(detail.open&&layers.current()?.name==='开镜','gyro edit context')
    const add=document.querySelector('dialog.actionManager[open]')
    check(add&&!actionsView.list().length,'new layer must open empty')
    add.querySelector('[data-item="'+action+'"]').click()
    add.querySelector('[data-share]').click()
    for(let n=0;n<80&&add.open;n++)await wait(40)
    check(!add.open&&await behaviorLink.drain(),'share gyro '+add.innerText)
    const created=behaviorLink.open()
    check(created.profiles[created.profile].behaviorLayers[0].conditions[0].port==='LT','saved layer condition')
    check(created.profiles[created.profile].behaviorLayers[0].rows[action]?.member,'missing shared member')
    check(db.actionIds[current]===action&&layers.current()?.name==='开镜','select existing gyro action inside a layer')
    await wait(180)
    gyroWindow.writeRig('stages.space.dead',11)
    gyroWindow.saveLab()
    check(await behaviorLink.drain(),'layer gyro drain')
    const snapshot=behaviorLink.open(),stored=snapshot.profiles[snapshot.profile]
    check(dead(stored)===7.25&&stored.behaviorLayers[0].rows[action]?.params?.['in|陀螺仪']?.motion.stages.space.dead===11,
      'layer gyro change did not survive the native workspace')
    const restored=layerModel(snapshot)
    restored.select(stored.behaviorLayers[0].id)
    check(dead(restored.effective())===11&&dead(restored.base())===7.25,'reopen layer')
    detail.querySelector('.fiLayerNav [data-step="-1"]').click()
    for(let i=0;i<60&&layers.current();i++)await wait(50)
    check(!layers.current()&&dead(profile())===7.25,'return to base gyro')
    await wait(150)
    const remove=await panel()
    remove.querySelector('[data-edit]').click()
    remove.querySelector('[data-remove]').click()
    remove.querySelector('[data-confirm]').click()
    check(await behaviorLink.drain()&&!layers.list().length&&dead(profile())===7.25,'delete layer retains base')
    current=db.actionIds.indexOf(action)
    save();render()
    check(await behaviorLink.drain(),'clean up gyro starter')
  }
  detail.querySelector('#back').click()
  await wait(600)
  // Go through the real autosave queue, the native editor projection and
  // stable IDs. A new action must not create a binding on the base layer.
  {
    const before=current
    document.querySelector('#homeLayer').click()
    for(let i=0;i<60&&!document.querySelector('dialog.fiLayers[open]');i++)await wait(50)
    const dialog=document.querySelector('dialog.fiLayers[open]')
    dialog.querySelector('[data-add]').click()
    dialog.querySelector('form').elements.name.value='商店'
    dialog.querySelector('[type=submit]').click()
    check(layers.current()?.name==='商店','home layer create')
    const add=document.querySelector('dialog.actionManager[open]')
    add.querySelector('[data-new]').click()
    add.querySelector('input[name=action]').value='购买物品'
    add.querySelector('[type=submit]').click()
    for(let n=0;n<80&&add.open;n++)await wait(40)
    const i=current,id=db.actionIds[i]
    check(!add.open&&actionsView.primary(i)==='购买物品'&&actionsView.list().length===1&&layers.current().rows[id].member,
      'new action inside layer '+add.innerText)
    const emptyLayer=await behaviorLink.flush()
    check(emptyLayer.layerIssues[layers.id()].status.includes('基础层暂停'),'empty shop keeps its own activation rule')
    bind('in','A',true,true)
    const pendingLayer=await behaviorLink.flush()
    check(pendingLayer.layerIssues[layers.id()].actions[id]==='缺少输出'&&behaviorLink.hint().includes('缺少输出'),
      'scoped editor reports only its own missing output')
    bind('out','键盘 / E',true,true)
    check(await behaviorLink.drain(),'save shop binding')
    check(!behaviorLink.hint().includes('缺少输出')&&!behaviorLink.hint().includes('基础层暂停'),
      'shop warning disappears when the row is runnable')
    const loaded=behaviorLink.open(),p=loaded.profiles[loaded.profile]
    const patch=p.behaviorLayers[0].rows[id]
    check(patch?.member&&patch.in[0]==='A'&&patch.out[0]==='键盘 / E'&&!p.bindings[i]?.in?.length,
          'shop leaked to base or lost through native autosave')
    actionsView.scope('profile')
    check(actionsView.list().length===1&&current===i,'layer catalog')
    document.querySelector('#profiles [data-step="1"]').click()
    for(let n=0;n<60&&layers.current();n++)await wait(50)
    check(!layers.current()&&!actionsView.list().includes(i),'shop hidden on base')
    actionsView.scope('profile')
    check(!actionsView.list().includes(i),'current profile must not expose other layers')
    actionManager.add(true)
    const transfer=document.querySelector('dialog.actionManager[open]')
    transfer.querySelector('[data-item="'+id+'"]').click()
    transfer.querySelector('[data-move]').click()
    for(let n=0;n<80&&transfer.open;n++)await wait(40)
    check(!transfer.open&&current===i&&active().in[0]==='A'&&active().out[0]==='键盘 / E'&&
      !layers.list()[0].rows[id],'move from shop to base '+transfer.innerText)
    actionManager.manage(i)
    const manager=document.querySelector('dialog.actionManager[open]')
    manager.querySelector('[data-target="'+layers.list()[0].id+'"]').click()
    manager.querySelector('[data-share]').click()
    for(let n=0;n<80&&manager.open;n++)await wait(40)
    const persisted=behaviorLink.open()
    const both=persisted.profiles[persisted.profile]
    check(!manager.open&&both.bindings[i].out[0]==='键盘 / E'&&
      both.behaviorLayers[0].rows[id].out[0]==='键盘 / E'&&!persisted.history[i],
      'share back keeps one identity and no premature memory '+manager.innerText)
    removeAction(i)
    delete layers.base().behaviorLayers
    current=before
    actionsView.scope(false)
    save()
    check(await behaviorLink.drain(),'cleanup shop scope fixture')
  }
  receivePad(packets[7])
  showOverlay('settings')
  check(overlay.querySelector('.deviceReadout')?.textContent.includes('DualSense Edge'),'device name')
  const hide=overlay.querySelector('#hideController')
  check(hide?.checked,'hide default')
  hide.click()
  check(await behaviorLink.drain()&&behaviorLink.open().hideController===false,'save hide opt-out')
  hide.click()
  check(await behaviorLink.drain()&&behaviorLink.open().hideController===true,'save hide opt-in')
  overlay.querySelector('[data-drivers]').click()
  const driverTool=name=>overlay.querySelector('[data-maintenance="'+name+'"]')
  for(let n=0;n<180&&!driverTool('probe');n++)await wait(50)
  for(const tool of ['prepare-base','prepare-usb','probe','install'])
    check(driverTool(tool),'driver inspection '+tool+' '+overlay.querySelector('[role=status]')?.textContent)
  overlay.querySelector('.driverReport [data-return]').click()
  // Driver signature verification can outlast the freshness of the simulated report.
  receivePad(packets[7])
  overlay.querySelector('[data-inspect]').click()
  const diagnostic=selector=>overlay.querySelector('.sessionReport '+selector)
  async function loaded(){
    for(let n=0;n<100&&diagnostic('[data-refresh]').disabled;n++)await wait(50)
    return diagnostic('[role=status]').textContent
  }
  check((await loaded()).includes('更新于'),'inspect '+diagnostic('[role=status]').textContent)
  for(const name of ['HidHide','所选手柄','本程序允许列表'])
    check(diagnostic('[data-system]').textContent.includes(name),'environment '+name)
  check(diagnostic('[data-summary]').textContent.includes('1.00 g'),'accelerometer reading')
  diagnostic('[data-refresh]').click()
  check((await loaded()).includes('更新于'),'refresh')
  // Environment probes can outlast the 250 ms sample freshness window.
  receivePad(packets[7])
  diagnostic('[data-export]').click()
  check((await loaded()).includes('已导出至'),'export')
  diagnostic('[data-return]').click()
  check(overlay.querySelector('.mouseRoles select'),'back to settings')
  overlay.close()
  receivePad({type:'orbit-pad',source:-1,removed:true})
  check(!nativePads.has('native-1')&&(!original||activeInput?.key===original),'DSE disconnect')
  // The new route uses standard frames, not native Sony bit masks.
  {
    const pad=sourceModel.describe({key:'p1',vendor:1,product:2,driver:'native-state',buttons:11,axes:6,hats:1})
    const edge=sourceModel.describe({key:'p2',vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',buttons:17,axes:6,hats:1,contacts:2,gyro:1,accel:1})
    const raw={keys:Array(17).fill(0),values:[0,0,0,0,-32768,32767],angular:[0,0,0],gravity:[0,0,9.81],directions:[3],touch:[]}
    raw.keys[15]=1
    const snap=sourceModel.sample(edge,raw)
    const gyroOnly={...raw,angular:[Math.PI,0,0],gyro:1,accel:0,gravity:undefined}
    const rate=sourceModel.sample(edge,gyroOnly).motion
    check(rate?.angular[0]===180&&rate.acceleration===null,'gyro without accelerometer')
    check(!sourceModel.sample(edge,{...gyroOnly,motionSample:false}).motion,'key report cannot synthesize gyro')
    check(sourceModel.sample(edge,{...gyroOnly,accel:1,gravity:[0,NaN,0]}).motion?.acceleration===null,'invalid accel leaves gyro intact')
    check(snap.keys.BackL&&snap.keys['↑']&&snap.keys['→']&&snap.travel.RT===1&&snap.travel.LT===0,'standard frame')
    const old={name:'测试',controller:edge,bindings:{0:{in:['A'],out:['DSE / ×']},1:{in:['陀螺仪'],out:['DSE / Fn左']}},
      params:{'0|in|A':{trigger:'组合键',members:['BackL'],hold:456},'1|in|陀螺仪':{motion:{activation:{key:'FnR'}}},'0|out|DSE / ×':{hz:14}}}
    const plan=deviceLibrary.plan(old,pad)
    check(!plan.refs.get('BackL').mapped&&!plan.refs.get('FnR').mapped,'members checked')
    plan.refs.get('BackL').mapped='LB'
    plan.refs.get('FnR').mapped=''
    plan.refs.get('陀螺仪').mapped=''
    const copy=plan.apply()
    check(copy.params['0|in|A'].members[0]==='LB'&&copy.params['0|in|A'].hold===456&&copy.bindings[1].clearedin,'conversion')
    check(old.params['0|in|A'].members[0]==='BackL'&&old.bindings[1].in.length,'non destructive')
    check(copy.bindings[0].out[0]==='DSE / ×'&&copy.bindings[1].out[0]==='DSE / Fn左'&&copy.params['0|out|DSE / ×'].hz===14,'input adaptation preserves outputs')
    const index=db.profile
    const generic=sourceModel.describe({key:'p3',driver:'generic-hid',product:3,vendor:1,buttons:16,axes:6,hats:1})
    deviceBar.syncSources([generic],generic)
    check(!!key('HidButton1')&&!key('A'),'real HID layout')
    document.querySelector('#equipment [data-hid-page]').click()
    check(!!key('HidAxis6')&&!!key('HidButton16'),'extended HID controls')
    deviceBar.syncSources([edge],edge)
    showOverlay('library')
    overlay.querySelector('[data-convert-input]').click()
    document.querySelector('.devicePreview footer button').click()
    check(db.profile===index&&db.profiles.length===1,'cancel compatibility')
    overlay.close()
    old.libraryId=copy.libraryId='fixture'
    db.profiles.push(old,copy)
    check(deviceLibrary.match(old,pad)===copy&&!deviceLibrary.match(old,{...pad,key:'other'}),'hardware match')
    db.profile=db.profiles.indexOf(old)
    deviceBar.syncSources([pad],pad)
    check(profile()===copy&&!!key('A')&&!key('BackL'),'auto select matching controller profile')
    deviceBar.syncSources([edge],edge)
    check(profile()===old&&!!key('BackL'),'restore previous controller profile')
    deviceBar.syncSources([],null)
    db.profile=index
    db.profiles.splice(-2)
    await behaviorLink.prepare()
    check(index===db.profile,'no implicit selection')
  }
  db.profiles.push(blank('独立测试'))
  db.profile=db.profiles.length-1
  current=0
  bind('out','鼠标 / 右键')
  result=await behaviorLink.prepare()
  check(result.pending[0]?.side==='in'&&!active().in.length,'must offer input choice')
  check(document.querySelector('.gesture [data-resolve]'),'missing choice button')
  document.querySelector('.gesture [data-resolve]').click()
  document.querySelector('.mappingReview section button').click()
  result=await behaviorLink.prepare()
  check(result.validated&&active().in[0]==='LT','manual choice')
  current=2
  bind('in','A')
  result=await behaviorLink.prepare()
  check(result.validated&&active().auto?.out==='键盘 / Space','entire binding')
  bind('out','键盘 / Space')
  result=await behaviorLink.prepare()
  check(!active().out.length&&result.checks.some(x=>x.includes('缺少输出')),'explicit removal')
  check(profile().params['2|in|A'].trigger==='按下','history did not acquire unrelated settings')
  check(db.profiles[0].bindings[2].out.length===1,'profile isolation')
  db.names=['瞄准','交互','喝药']
  db.actionIds=db.names.map(()=>crypto.randomUUID())
  const left='鼠标 / 左键',e='键盘 / E'
  db.history={}
  db.profiles=[blank('顺序测试')]
  db.profile=0
  // Learn the two alternatives on separate, successful runs.
  for(const target of [left,e]){
    profile().bindings={1:{in:['X'],out:[target]},2:{in:['A'],out:[target]}}
    if(target===left)profile().bindings[0]={in:['B'],out:[left]}
    await confirmRun()
  }
  db.profiles[0]=blank('顺序测试')
  current=2;bind('in','A')
  current=0;bind('in','B')
  result=await behaviorLink.prepare()
  check(result.validated&&profile().bindings[2].out[0]===e,'cascade')
  current=1;bind('in','X')
  result=await behaviorLink.prepare()
  check(!profile().bindings[2].out.length&&!active().out.length&&result.pending.length===2,'competition')
  check(result.pending.every(p=>p.kind==='conflict'),'conflict hint')
  bind('out',e)
  result=await behaviorLink.prepare()
  check(result.pending.length===1&&!result.pending[0].available.length,'manual reservation')
  db.profiles.push(blank('冲突测试'))
  db.profile=1
  current=2
  bind('in','A')
  current=1
  bind('in','X')
  current=0
  bind('in','B')
  result=await behaviorLink.prepare()
  check(result.pending.length===2&&result.pending.every(p=>p.kind==='conflict'),'rapid edits')
  current=2
  render()
  changeMode('both')
  await new Promise(resolve=>setTimeout(resolve,650))
  document.querySelector('.ports [data-resolve]').click()
  check(document.querySelector('.mappingReview button:disabled'),'occupied choices disabled')
  document.querySelector('.mappingReview').close()
  check(profile().bindings[0].out[0]===left,'singleton retained')
  await wait(50)
  changeMode('in')
  await wait(650)
  db.lastViewedPad='Switch 2'
  db.names.push('双手柄')
  db.actionIds.push(crypto.randomUUID())
  db.profiles.push({name:'按键测试',bindings:{0:{in:['LT'],out:['鼠标 / 右键']},1:{in:['A'],out:['键盘 / E']},2:{in:['B'],out:['键盘 / Q']},3:{in:['X'],out:['Xbox / A','DSE / ×']}},
    params:{'1|in|A':{trigger:'松开',releaseMs:350},'2|out|键盘 / Q':{repeat:true,hz:10,latch:true}}})
  db.profile=2;current=1;render()
  const board=document.querySelector('#finish')
  const lamps=[...board.querySelectorAll('.pcbLeds path')]
  const unlit=getComputedStyle(lamps[0]).fill
  document.querySelector('#finish').click()
  check(board.hasAttribute('data-busy')&&!board.hasAttribute('data-powered'),'completion waits for the host')
  for(let n=0;n<40&&!document.querySelector('#finishResult button');n++)await wait(50)
  check(document.querySelector('#finishResult button'),'missing trial '+document.querySelector('#finishResult').textContent)
  await wait(280)
  check(!board.hasAttribute('data-busy')&&!board.hasAttribute('data-powered')&&lamps.length===3&&lamps.every(lamp=>getComputedStyle(lamp).fill===unlit),'trial without a live device must not power the chip')
  document.querySelector('#finishResult button').click()
  const tap=async(id,ms)=>{
    const key=document.querySelector('.tracePanel [data-channel="'+id+'"]')
    key.dispatchEvent(new KeyboardEvent('keydown',{key:' '}))
    await wait(ms)
    key.dispatchEvent(new KeyboardEvent('keyup',{key:' '}))
  }
  await tap('X',40)
  await tap('B',25);await wait(201);await tap('B',25)
  await tap('A',30)
  for(let n=0;n<30&&!document.querySelector('.traceScreen li:last-child')?.textContent.includes('E松开');n++)await wait(50)
  const recorded=[...document.querySelectorAll('.traceScreen li[data-high]')]
  for(const id of ['Xbox / A','DSE / ×'])
    check(recorded.filter(r=>r.children[1].textContent===id).map(r=>r.dataset.high).join(',')==='true,false','press and release '+id+' '+document.querySelector('.traceScreen').innerText)
  check(!recorded.some(r=>r.textContent.includes('Switch 2')),'viewed model is not a destination')
  check(recorded.filter(row=>row.textContent.includes('Q')).length>=4,'repeat during toggle')
  check(recorded.at(-1)?.textContent.includes('E松开'),'release after toggle '+document.querySelector('.traceScreen').innerText)
  document.querySelector('.tracePanel').close()
  await wait(60)
  actionsView.rename(0,'瞄准','开镜，举枪，开镜')
  check(actionsView.lookup('开镜')[0]===0&&db.names[0]==='瞄准'&&db.aliases[db.actionIds[0]].length===2,'separate aliases')
  db.profile=db.profiles.push(blank('导入验证'))-1
  current=0
  const cells=(a,b,y)=>[{x:5,y,w:80,h:20,text:a,score:1},{x:150,y,w:25,h:20,text:b,score:1}]
  tableImport.begin()
  tableImport.add({rows:[cells('切换地图','-',0),cells('未绑定技能','—',30)],image:''})
  check(tableImport.draft.rows.length===2&&tableImport.draft.rows.every(r=>r.none&&!r.port&&!r.checked),'unbound dashes')
  {
    // Different screen regions can have identical row offsets. Page order
    // comes from capture time, even when OCR finishes out of order.
    tableImport.begin()
    const shot=(name,key)=>({rows:[cells(name,key,0)],image:''})
    tableImport.add(shot('地图','M'),1)
    const first=tableImport.draft.rows[0]
    Object.assign(first,{edited:true,name:'打开地图'})
    tableImport.add(shot('背包','B'),3)
    tableImport.add(shot('换弹','R'),2)
    check(tableImport.draft.rows.map(r=>r.name).join('/')==='打开地图/换弹/背包','reselect preserves edits and capture order')
    tableImport.preview()
    document.querySelector('#importKeys [data-pop]').click()
    check(tableImport.draft.rows.length===2&&tableImport.draft.rows[0]===first,'undo only the latest capture')
    document.querySelector('#importKeys [data-dismiss]').click()
    await wait(40)
  }
  {
    save()
    check(await behaviorLink.drain(),'prepare layered import')
    const original=structuredClone(db),saved=current
    tableImport.begin()
    tableImport.add({rows:[cells('店内确认','E',0),cells('店内确认','Q',30),cells('试验购买','F',60)],image:''})
    tableImport.preview()
    const panel=document.querySelector('#importKeys')
    const lines=()=>panel.querySelectorAll('section .line')
    const assign=(i,value)=>{
      const s=lines()[i].querySelector('select.layerSelect')
      s.value=value
      s.dispatchEvent(new Event('change'))
    }
    assign(1,'new')
    for(let n=0;n<60&&!document.querySelector('dialog.fiLayers[open]');n++)await wait(30)
    const form=document.querySelector('dialog.fiLayers[open] form')
    form.elements.name.value='试验商店'
    form.querySelector('[data-append="进入"]').click()
    form.querySelector('[data-append="退出"]').click()
    const exitEvent=form.querySelector('[data-row="2"] [data-prop="event"]')
    exitEvent.value='double'
    exitEvent.dispatchEvent(new Event('change',{bubbles:true}))
    form.querySelector('[type=submit]').click()
    await wait(60)
    const staged=tableImport.draft.rows[1].layer
    check(staged&&!layers.list().length,'new layers remain in the OCR draft')
    assign(2,'share')
    const pick=document.querySelector('dialog.actionManager[open]')
    pick.querySelector('[data-target="'+staged+'"]').click()
    pick.querySelector('[data-confirm]').click()
    check(lines().length===4,'OCR shared row needs two independent output editors')
    const first=lines()[0].querySelector('input[type=checkbox]')
    if(!first.checked)first.click()
    panel.querySelector('[data-confirm]').click()
    for(let i=0;i<60&&panel.querySelector('[data-view]').hidden;i++)await wait(40)
    check(layers.list().length===1,'layer import '+panel.querySelector('footer span').innerText)
    const a=db.names.indexOf('店内确认'),buy=db.actionIds[db.names.indexOf('试验购买')]
    check(db.names.lastIndexOf('店内确认')===a&&layers.base().bindings[a]?.out[0]==='键盘 / E'&&
          layers.list()[0].rows[db.actionIds[a]]?.out[0]==='键盘 / Q','one shared action across two layers')
    panel.querySelector('[data-view]').click()
    await wait(550)
    document.querySelector('#profiles [data-step="1"]').click()
    for(let n=0;n<60&&!layers.current();n++)await wait(30)
    check(layers.id()===staged,'open imported layer')
    const rules=layers.current().conditions
    check(rules.length===3&&rules[2].exit&&rules[2].event==='double','OCR lost a transition')
    const [gate,alternate]=rules.map(r=>r.port)
    check(gate==='LT'&&alternate==='RT','activation triggers were not preserved')
    db.quickMapping=true
    window.dispatchEvent(new Event('focus'))
    quickPair.paint()
    quickPair.observe({keys:{}})
    quickPair.observe({keys:{[gate]:true,[alternate]:true,A:true},travel:{[gate]:.9,[alternate]:.9}})
    const key=type=>document.querySelector('#studio').dispatchEvent(
      new KeyboardEvent(type,{code:'KeyF',key:'f',bubbles:true}))
    key('keydown')
    for(let n=0;n<70&&!layers.current()?.rows[buy]?.in?.length;n++)await wait(40)
    key('keyup')
    quickPair.observe({keys:{}})
    check(await behaviorLink.drain(),'layer pairing sync')
    const loaded=behaviorLink.open(),persisted=loaded.profiles[loaded.profile]
    check(persisted.behaviorLayers[0].rows[buy]?.in?.[0]==='A'&&
          !persisted.bindings[db.actionIds.indexOf(buy)]?.in?.length&&
          profile().bindings[db.actionIds.indexOf(buy)]?.in?.[0]==='A',
          'quick pair target '+gate+' '+document.querySelector('#pairNotice').innerText)
    check(await mappingBatch.undo()&&!layers.current()?.rows[buy].in?.length,'undo layer pairing')
    layers.select(null)
    Object.assign(db,original)
    current=saved
    actionsView.scope(false)
    render();save()
    check(await behaviorLink.drain(),'restore layered import fixture')
  }
  const testIndex=actionsView.add('翻越')
  mappingBatch.attach(testIndex,'in','B')
  await behaviorLink.flush()
  tableImport.begin()
  tableImport.add({rows:[cells('翻越','K',0)],image:''})
  tableImport.preview()
  const dest=document.querySelector('[data-destination]')
  dest.selectedIndex=1;dest.dispatchEvent(new Event('change'))
  document.querySelector('#importKeys [data-confirm]').click()
  for(let n=0;n<40&&document.querySelector('#importKeys [data-view]').hidden;n++)await wait(50)
  await behaviorLink.flush()
  check(!db.history[testIndex]&&memory(testIndex).out.includes('键盘 / K')&&!profile().bindings[testIndex].out.length,'library import does not complete current config')
  document.querySelector('#importKeys [data-undo]').click()
  for(let n=0;n<60&&!document.querySelector('#importKeys [data-undo]').hidden;n++)await wait(30)
  check(!memory(testIndex).out.length&&!profile().bindings[testIndex].deferOut,'undo library import')
  document.querySelector('#importKeys [data-dismiss]').click()
  removeAction(testIndex)
  await wait(60)
  tableImport.begin()
  tableImport.add({rows:['前进','右移','后退','左移'].map((a,i)=>cells(a,'WDAS'[i],i*30)),image:''})
  check(tableImport.draft.rows.length===1&&tableImport.draft.rows[0].port==='键盘 / 方向组:W,D,A,S','direction grouping preserves game order')
  tableImport.preview()
  document.querySelector('#importKeys [data-confirm]').click()
  for(let n=0;n<40&&document.querySelector('#importKeys [data-view]').hidden;n++)await wait(50)
  check(layout().keyGroups?.length===1,'import directions')
  document.querySelector('#importKeys [data-undo]').click()
  for(let n=0;n<60&&!document.querySelector('#importKeys [data-undo]').hidden;n++)await wait(30)
  check(!layout().keyGroups?.length&&!Object.keys(profile().gameWords||{}).length&&db.names.length===4,'undo group and game dictionary')
  document.querySelector('#importKeys [data-dismiss]').click()
  await wait(60)
  const table={rows:[cells('开镜','鼠标右键',0),cells('使用','E',30),cells('长按 E 复活队友','E',60)],image:''}
  tableImport.begin()
  tableImport.add(table);tableImport.add(table)
  check(tableImport.draft.rows.length===3,'dedup overlapping screenshots')
  tableImport.preview()
  check(document.querySelector('#importKeys section').scrollWidth<=document.querySelector('#importKeys section').clientWidth,'preview width')
  document.querySelector('#importKeys [data-confirm]').click()
  for(let n=0;n<40&&document.querySelector('#importKeys [data-view]').hidden;n++)await wait(50)
  check(actionsView.title(0)==='瞄准（开镜）','current alias')
  actionsView.rename(0,'瞄准','举枪')
  check(!actionsView.lookup('开镜').length&&!profile().gameNames[db.actionIds[0]]&&
    !Object.values(profile().gameWords).includes(db.actionIds[0]),'forgotten alias no longer maps via game dictionary')
  check(db.names.length===6&&db.names[5]==='复活队友','new actions and game-only hold')
  check([4,5].every(i=>profile().bindings[i].out[0]==='键盘 / E'&&!profile().bindings[i].in.length),'explicit shared output')
  check(!db.history[4]&&!db.history[5],'OCR is an editable draft')
  for(const [i,key] of [[4,'Y'],[5,'B']])profile().bindings[i].in=[key]
  await confirmRun()
  for(const i of [4,5]){profile().bindings[i].in=[];profile().bindings[i].clearedin=true}
  await behaviorLink.flush()
  document.querySelector('#importKeys [data-view]').click()
  await wait(220)
  check(actionsView.list().join(',')==='0,4,5','scope by either endpoint')
  current=4;bind('out','键盘 / E')
  check(actionsView.pinned&&actionsView.list().includes(4),'selection pinned after unbinding')
  spin(1);await wait(520)
  check(current===5&&!actionsView.list().includes(4),'move once and drop only old item')
  actionsView.scope(false)
  await behaviorLink.flush()
  const toggle=document.querySelector('#quickPair'),dialog=document.querySelector('#studio')
  // The hidden WebView can lose activation while running native diagnostics.
  // Exercise the same focus transitions as a foreground mapping window.
  window.dispatchEvent(new Event('focus'))
  check(toggle.getAttribute('aria-checked')==='true'&&!document.querySelector('#fastMapping'),'quick mapping on without modal')
  toggle.click()
  quickPair.observe({keys:{}})
  quickPair.observe({keys:{RT:true},travel:{RT:.65}})
  dialog.dispatchEvent(new KeyboardEvent('keydown',{code:'KeyZ',key:'z',bubbles:true}))
  await wait(110)
  check(db.names.length===6,'quick mapping can be disabled')
  toggle.click()
  quickPair.observe({keys:{}})
  quickPair.observe({keys:{RT:true},travel:{RT:.65}})
  document.querySelector('#captureTable').dispatchEvent(new MouseEvent('mousedown',{button:0,bubbles:true}))
  await wait(100)
  check(db.names.length===6&&!document.querySelector('#fastMapping'),'UI clicks excluded')
  dialog.dispatchEvent(new KeyboardEvent('keydown',{code:'KeyZ',key:'z',bubbles:true}))
  window.dispatchEvent(new Event('blur'))
  await wait(110)
  check(db.names.length===6,'blur aborts a pending pair')
  window.dispatchEvent(new Event('focus'))
  quickPair.observe({keys:{}})
  quickPair.observe({keys:{RT:true},travel:{RT:.65}})
  dialog.dispatchEvent(new KeyboardEvent('keydown',{code:'KeyZ',key:'z',bubbles:true}))
  for(let n=0;n<100 && (document.querySelector('#pairNotice').hidden||document.querySelector('#pairNotice button').hidden);n++)await wait(30)
  dialog.dispatchEvent(new KeyboardEvent('keyup',{code:'KeyZ',key:'z',bubbles:true}))
  quickPair.observe({keys:{}})
  check(active().in.includes('RT')&&active().out.includes('键盘 / Z'),'quick simultaneous pairing')
  document.querySelector('#pairNotice button').click()
  for(let n=0;n<60&&!document.querySelector('#pairNotice button').hidden;n++)await wait(30)
  check(db.names.length===6&&document.querySelector('#pairNotice button').hidden,'quick undo')
  await behaviorLink.flush()
  dialog.dispatchEvent(new MouseEvent('mousedown',{button:1,bubbles:true}))
  quickPair.observe({keys:{R3:true}})
  for(let n=0;n<100 && (!active().out.includes('鼠标 / 中键')||document.querySelector('#pairNotice button').hidden);n++)await wait(30)
  dialog.dispatchEvent(new MouseEvent('mouseup',{button:1,bubbles:true}))
  quickPair.observe({keys:{}})
  await behaviorLink.flush()
  check(active().in.includes('R3')&&active().out.includes('鼠标 / 中键'),'mouse-first pairing')
  quickPair.observe({keys:{R3:true}})
  dialog.dispatchEvent(new MouseEvent('mousedown',{button:1,bubbles:true}))
  for(let n=0;n<90&&!document.querySelector('#pairNotice').textContent.includes('已有映射');n++)await wait(30)
  dialog.dispatchEvent(new MouseEvent('mouseup',{button:1,bubbles:true}))
  quickPair.observe({keys:{}})
  check(document.querySelector('#pairNotice').textContent.includes('已有映射')&&
    document.querySelector('#pairNotice button').hidden,'existing pair must not create another undo')
  check(await mappingBatch.undo()&&db.names.length===6,'undo mouse pairing')
  await wait(50)
  db.profile=db.profiles.push(blank('共用按键验证'))-1
  await behaviorLink.flush()
  render()
  quickPair.observe({keys:{}})
  quickPair.observe({keys:{R3:true}})
  dialog.dispatchEvent(new KeyboardEvent('keydown',{code:'KeyE',key:'e',bubbles:true}))
  await wait(110)
  const picker=document.querySelector('#fastMapping')
  dialog.dispatchEvent(new KeyboardEvent('keyup',{code:'KeyE',key:'e',bubbles:true}))
  quickPair.observe({keys:{}})
  const options=picker.querySelectorAll('section button')
  check(options.length>=4,'shared key requires choice')
  options[0].focus()
  check(picker.open,'candidate focus keeps quick mapping open')
  options[0].click()
  for(let n=0;n<60&&!active().in.includes('R3');n++)await wait(30)
  await behaviorLink.flush()
  check(active().in.includes('R3')&&active().out.includes('键盘 / E'),'select from shared key options')
  check(!picker.open&&toggle.getAttribute('aria-checked')==='true','picker leaves pairing enabled')
  if(window.testTable){
    tableImport.begin();tableImport.add(window.testTable)
    check(tableImport.draft.rows.some(r=>r.name==='跳跃'&&r.port==='键盘 / Space'),'real OCR keyboard')
    check(tableImport.draft.rows.some(r=>r.name==='射击'&&r.port==='鼠标 / 左键'),'real OCR mouse')
  }
  // Two slots of one operation share its stage, never another operation
  // on the same sensor. Go through the actual editor and the save queue.
  {
    const prior=structuredClone(db),index=current
    db.profile=db.profiles.push(blank('原生链路'))-1
    const sensor='陀螺仪'
    profile().controller={kind:'DSE',ports:[sensor]}
    const gesture=gestureSession(()=>{},document.createElement('button'))
    const tune=(mode,dead)=>({mode,stages:{flat:{on:true,dead}}})
    current=0
    gesture.toggle(tune('四元数',5))
    const move='鼠标 / 移动'
    const output=analogOutput.defaultBinding(move)
    const stick=analogOutput.defaultBinding('Xbox / LS'),trigger=analogOutput.defaultBinding('Xbox / LT')
    const imu=analogOutput.defaultBinding('DSE / 陀螺仪')
    check(output.paths.xy.speed===1200&&!('full' in output.paths.xy)&&!('limit' in output.paths.xy)
      &&!('imuMode' in output),'mouse has only pointer settings')
    for(const a of [stick,trigger]){
      const lane=a.paths[a.route]
      check((a===stick?lane.full===360:!('full' in lane))&&!('speed' in lane)&&!('counts' in lane)&&!('scale' in lane)
        &&!('imuMode' in a),'pad settings are independent')
    }
    check(Object.keys(bindingHistory.defaults({},'out','键盘 / E')).length===0&&
      Object.keys(bindingHistory.defaults({},'out','鼠标 / 滚轮上')).length===0&&
      !('threshold' in bindingHistory.defaults({},'in','X'))&&
      !('trigger' in bindingHistory.defaults({},'in','LS'))&&
      !('gain' in bindingHistory.defaults({},'in','触摸板')),'unrelated fields on digital, sensor or axis controls')
    check(imu.imuMode==='raw'&&!('paths' in imu),'IMU has no response paths')
    Object.assign(output.paths.xy,{mode:'angle',counts:36000})
    rememberSettings('out',move,{analogOutput:output})
    bind('out',move,true,true)
    for(const [i,k,output] of [[1,4,'Q'],[2,5,'E']]){
      current=i
      const pose=tune('姿态',8)
      gesture.sync(pose)
      gesture.select(k)
      gesture.toggle(pose,{...defaultPose(),threshold:20+i})
      bind('out','键盘 / '+output,true,true)
    }
    const reviewed=await behaviorLink.prepare()
    check(reviewed?.inspection?.processors?.length===2&&reviewed.inspection.actions.length===3,
      'pose + aim '+JSON.stringify(reviewed?.checks))
    await confirmRun()
    const previousMode=mode,previousFamily=family
    family='鼠标'
    current=0
    showMode('out')
    inspect(document.querySelector('#equipment .mouse7'))
    await wait(600)
    const bank=Array.from(detail.querySelectorAll('.aoBank button'),b=>b.textContent)
    check(bank.join('/')==='速度/固定量/视角移动','one shared mouse view mode '+bank)
    const select=k=>detail.querySelector('[data-ao="'+k+'"]').click()
    const read=k=>detail.querySelector('[data-field="'+k+'"] input[type=number]').valueAsNumber
    select('route-split')
    check(read('scaleX')===1&&read('scaleY')===1&&read('counts')===36000,'split view calibration')
    select('route-xy')
    select('mode-speed')
    select('mode-fixed')
    select('mode-angle')
    check(read('scale')===1&&read('counts')===36000,'view calibration survived mode changes')
    detail.querySelector('#back').click()
    await wait(600)
    family=previousFamily
    current=2
    showMode(previousMode)
    check(await behaviorLink.drain(),'mouse view edits')
    const left=settingsFor('in',sensor,1)
    left.motion.stages.flat.dead=13
    left.motion.gestures[4].threshold=29
    rememberSettings('in',sensor,left,1)
    const updated=await behaviorLink.flush()
    check(updated&&gyroParams(0).stages.flat.dead===5&&gyroParams(2).stages.flat.dead===13,
      'independent gyro tuning')
    check(gyroParams(1).gestures[4].threshold===29&&gyroParams(2).gestures[5].threshold===22,
      'independent pose thresholds')
    check(db.history[2].settings['2|in|'+sensor].motion.stages.flat.dead===8,'editing is not confirmation')
    await confirmRun(true)
    check(db.history[2].settings['2|in|'+sensor].motion.stages.flat.dead===13&&
          db.history[0].settings['0|in|'+sensor].motion.stages.flat.dead===5,'shared history and aim')
    check(Object.isFrozen(window.freeInputMapping.document)||window.freeInputMapping.document==null,'immutable seed')
    // Save a real desktop document, with history, shared operation IDs and
    // a v6 surface, through the normal IPC. Replay this exact shape in SDK tests.
    const board=touchModel.surface()
    const contact=touchModel.zone('补给',0,0,50,100),swipe=touchModel.zone('换弹',50,0,50,100)
    swipe.input=touchModel.splitInput(touchModel.regionInput('swipe'))
    contact.input.gestures['长按'].hold=300
    Object.assign(board,{raw:false,zones:[contact,swipe]})
    profile().controller={kind:'DSE',ports:['A','触摸板','LS',sensor],gyro:true,accel:true,contacts:2}
    for(const [name,source,params,output] of [
      ['跳跃','A',{trigger:'松开',releaseMs:350},'键盘 / Space'],
      ['移动','LS',{},'Xbox / LS'],
      ['补给','触摸板',{touchInput:[touchModel.snapshot(contact,contact.input.gestures['长按'])]},'键盘 / T'],
      ['换弹','触摸板',{touchInput:[touchModel.snapshot(swipe,touchModel.ports(swipe)[1])]},'键盘 / R']
    ]){
      current=actionsView.add(name)
      rememberSettings('in',source,params)
      bind('in',source,true,true)
      bind('out',output,true,true)
    }
    const mixed=await behaviorLink.prepare()
    check(mixed?.inspection?.actions?.length===7&&mixed.inspection.issues.length===0,
      'mixed workspace '+JSON.stringify([mixed?.checks,mixed?.inspection?.issues]))
    await timedRelease(mixed)
    // A second input location for the later board choice is learned
    // from a real binding, not an edit to the history table.
    profile().bindings[8].in.push('A')
    profile().params['8|in|A']={trigger:'按下'}
    await confirmRun()
    profile().bindings[8].in=['触摸板']
    delete profile().params['8|in|A']
    await confirmRun()
    window.mappingMixed=structuredClone((await behaviorLink.flush()).document)
    // Exercise the actual file adapter and portable import with shared gyro
    // slots, independent aiming, touch regions, timed release and stick output.
    const sourceProfile=profile().profileId
    showOverlay('library')
    await profileLibrary.run('export')
    await profileLibrary.run('import')
    check(await behaviorLink.drain()&&profile().profileId!==sourceProfile&&
      profile().touchBoard.zones.length===2&&profile().params['8|in|触摸板'].touchInput[0].op.hold===300&&
      gyroParams(0).stages.flat.dead===5&&gyroParams(1).stages.flat.dead===13&&
      gyroParams(2).gestures[5].threshold===22,'mixed profile import '+overlay.querySelector('.profileFeedback').textContent)
    const restored=await behaviorLink.prepare()
    check(restored.inspection.actions.length===7&&!restored.inspection.issues.length,'imported execution plan')
    await timedRelease(restored)
    overlay.close()
    // A manual edit and a deliberate recall have different sources.
    // Neither is a receipt until the runtime actually accepts the mapping.
    current=8
    profile().bindings[current].in=[]
    delete profile().params['8|in|触摸板']
    const editedArea=profile().touchBoard.zones[0]
    editedArea.input.gestures['长按'].hold=450
    const savedHold=()=>db.history[8].settings['8|in|触摸板'].touchInput[0].op.hold
    const currentHold=()=>profile().touchBoard.zones[0].input.gestures['长按'].hold
    const boundHold=()=>profile().params['8|in|触摸板']?.touchInput[0].op.hold
    rememberSettings('in','触摸板',{touchInput:[touchModel.snapshot(editedArea,editedArea.input.gestures['长按'])]})
    bind('in','触摸板',true,true)
    check(await behaviorLink.drain()&&boundHold()===450&&currentHold()===450&&savedHold()===300,
      'manual touch timing stays independent until runtime acceptance')
    profile().bindings[current].in=[]
    delete profile().params['8|in|触摸板']
    const changed=await behaviorLink.flush()
    const options=changed.pending.find(e=>e.index===current)?.options
    check(options?.length===2&&behaviorLink.choose(),'resolved board choice')
    const rows=document.querySelectorAll('dialog.mappingReview[open] section button:enabled')
    const slot=options.findIndex(e=>e.port==='触摸板')
    check(rows.length===options.length&&slot>=0&&options[slot].settings.touchInput[0].op.hold===300&&
      currentHold()===450,'saved option preview leaves the live board unchanged')
    rows[slot].click()
    check(await behaviorLink.drain()&&boundHold()===300&&currentHold()===300&&savedHold()===300,
      'selected preset restored to both the binding and the board')
    Object.assign(db,prior)
    current=index
    await behaviorLink.flush()
    render()
  }
  // The same native workspace is used before and after device removal.
  // Nothing here presses the chip or asks for a prepared runtime.
  {
    const original=structuredClone(db)
    const device=sourceModel.describe({key:'offline-edge',vendor:1356,product:3570,driver:'ps5-wired-dualsense-edge',
      buttons:17,axes:6,hats:1,contacts:2,gyro:1,accel:1})
    deviceLibrary.select(db.profiles.push(blank('离线检查'))-1)
    deviceBar.syncSources([device],device)
    setComponentName('BackL','左拨片')
    rebuildBoard()
    check(await behaviorLink.drain(),'generic board autosave')
    deviceBar.syncSources([],null)
    const saved=behaviorLink.open().profiles[db.profile]
    check(!saved.controller&&!saved.layout.lastInput.key&&saved.layout.lastInput.ports.includes('BackL')&&
      saved.layout.boards.DSE.labels.BackL==='左拨片','autosaved offline layout without a live identity')
    check(!activeInput&&inputKind()==='DSE'&&displayName('BackL')==='左拨片','offline board is editable')
    const other=sourceModel.describe({key:'offline-other',vendor:1,product:2,driver:'generic-hid',buttons:18,axes:7,hats:1})
    const libraryId=crypto.randomUUID()
    db.profiles.push(...[device,other].map(controller=>({...blank('手柄分组'),libraryId,controller})))
    deviceLibrary.select(db.profiles.length-1)
    check(await behaviorLink.drain()&&hidKeys.length===18&&hidAxes.length===7,'offline HID channel counts')
    deviceLibrary.select(db.profiles.length-2)
    check(await behaviorLink.drain()&&inputKind()==='DSE'&&behaviorLink.open().profile===db.profile,'switch offline variants')
    const sourceId=profile().profileId,amount=db.profiles.length
    showOverlay('library')
    async function renameGroup(name){
      await profileLibrary.run('rename')
      const dialog=document.querySelector('#nameDialog')
      dialog.querySelector('input').value=name
      await dialog.querySelector('form').onsubmit({preventDefault(){}})
      check(await behaviorLink.drain()&&profile().profileId===sourceId&&
        behaviorLink.open().profiles.filter(p=>p.libraryId===libraryId&&p.name===name).length===2,
        'rename must preserve both device versions')
    }
    await renameGroup('测试改名')
    await renameGroup('手柄分组')
    await profileLibrary.run('export')
    check(overlay.querySelector('.profileFeedback').textContent.includes('已导出'),'export active library entry')
    await profileLibrary.run('import')
    check(await behaviorLink.drain()&&db.profiles.length===amount+2&&profile().name==='手柄分组 (2)'&&
      profile().libraryId!==libraryId&&profile().profileId!==sourceId&&inputKind()==='DSE',
      'native profile file round trip '+overlay.querySelector('.profileFeedback').textContent)
    const remove=async all=>{
      const task=profileLibrary.run('delete')
      if(all)document.querySelector('dialog.removeProfile[open] input')?.click()
      document.querySelector('dialog.removeProfile[open] [data-remove]').click()
      await task
      check(await behaviorLink.drain(),'commit profile removal')
    }
    await remove(false)
    check(db.profiles.length===amount+1&&inputKind()==='通用 HID','remove only selected variant')
    await remove(true)
    check(db.profiles.length===amount&&db.profiles.filter(p=>p.libraryId===libraryId).length===2,
      'remove copy without changing original group')
    overlay.close()
    check(!document.querySelector('#finish').hasAttribute('data-powered'),'editing cannot start mapping')
    Object.assign(db,original)
    deviceLibrary.select(original.profile)
    check(await behaviorLink.drain(),'restore after offline checks')
  }
  db.profiles[1].name='连续修改'
  save()
  db.profiles[1].name='关窗前最后一次修改'
  save()
  window.mappingTest=true
})().catch(e=>window.mappingTest=String(e)+' '+e.stack)
