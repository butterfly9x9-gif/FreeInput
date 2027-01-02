// Keep the application's camera, real control, action track and binding model.
// Only the scope and instrument rack need the isolated motion stylesheet.
function setupGyroFocus(b){
  detail.classList.add('depthFocus','rackFocus','gyroFocus','flowFocus','edgeFocus')
  detail.innerHTML=`
    <div class="gyroDesk">
      <iframe title="信号终端、陀螺仪参数与处理阶段"></iframe>
      <div class="gyroTitle" data-default="${partLabel(b.dataset.id)==='陀螺仪'}">${escapeText(partLabel(b.dataset.id))}</div>
      <span class="inputBadge"><svg aria-hidden="true" viewBox="0 0 16 12"><path fill-rule="evenodd" d="M3 1h10v1h1v2h1v3h1v4h-3v-1h-1V9H4v1H3v1H0V7h1V4h1V2h1zM4 3v1H3v2h1v1h2V6h1V4H6V3zM10 5v2h2V5zM12 3v2h2V3z"/></svg></span>
      <button id="bind"></button>
      <div class="gyroActions">
        <span>${focusType(b)}</span><button id="back">返回　Esc</button>

      </div>
    </div>
    <button id="press" aria-label="拖动测试倾转"></button>`
}
function connectGyro(button,press,exit){
  const id=button.dataset.id
  const frame=detail.querySelector('iframe'),link=$('#bind')
  const send=(task,data={})=>frame.contentWindow?.postMessage({task,...data},'*')
  // Pin the owner before any async iframe events. An old document may still
  // flush after an action change, but never into another profile or action.
  const sessions=[]
  const bridge=window.freeInputMapping&&window.chrome?.webview
  const type='freeinput-instrument',probe=bridge?crypto.randomUUID():null
  function observed({data}){
    if(data?.type===type&&data.session===probe)send('observed',data)
  }
  if(bridge)bridge.addEventListener('message',observed)
  // save and flushed use the same ordered postMessage channel. Never tear
  // down the iframe, or acknowledge host shutdown, before its last edit.
  const drains=new Map()
  let request=0
  function flushGyro(){
    if(!ready)return Promise.resolve(true)
    const token=++request
    return new Promise(resolve=>{
      const timer=setTimeout(()=>{drains.delete(token);resolve(false)},3000)
      drains.set(token,()=>{clearTimeout(timer);drains.delete(token);resolve(true)})
      send('flush',{token})
    })
  }
  const gateKeys=conditionSources()
  const keys=gateKeys.map(({id,name,type,subtype,hidden})=>({id,name,type,subtype,hidden}))
  let lastKeys=''
  detail.sampleGate=()=>{
    if(!ready)return
    const held=gateKeys.filter(sourceActive).map(k=>k.id)
    const fingerprint=held.join('|')
    if(fingerprint!==lastKeys){lastKeys=fingerprint;send('gateKeys',{held})}
  }
  const gestures=gestureSession(send,link)
  let ready=false,session=-1,closeWarning=null
  function sensorChanged(){
    if(ready)send('gravity',{action:session,warning:gyroSafety.warning})
  }
  window.addEventListener('gyro-safety',sensorChanged)
  detail.refreshAction=()=>{
    drawStrip()
    const bound=active().in.includes(id)
    link.textContent=(bound?'解除绑定':'绑定到')+'「'+db.names[current]+'」'
    link.classList.toggle('linked',bound)
    link.setAttribute('aria-pressed',String(bound))
    link.title=link.textContent
    padDefaults.link(link)
    button.classList.toggle('bound',bound)
    button.classList.toggle('known',!bound&&memory().in.includes(id))
    if(!ready)return
    const target=sessions[session]
    if(target?.action===db.actionIds[current]&&target.profile===profile()){gestures.refresh();return}
    session=sessions.push({action:db.actionIds[current],profile:profile()})-1
    closeWarning?.()
    closeWarning=null
    send('load',{native:!!bridge,action:session,warning:gyroSafety.warning,keys,params:gestures.editingParams()})
  }
  function commit(token,motion){
    if(!Number.isInteger(token)||!sessions[token])return
    const target=sessions[token]
    const index=db.actionIds.indexOf(target.action)
    if(index<0||target.profile!==profile())return
    // Browsing another mode is a preview. Only explicit binding replaces it.
    const prior=gyroParams(index)
    if((usesGyro(index)||memory(index).in.includes(id))&&gyroMode(index)!==motion.mode)return
    if(motion.mode==='姿态'){
      // An unassigned direction must never turn into a blank quick binding.
      if(!Object.keys(prior?.gestures||{}).length)return
      motion.gestures=structuredClone(prior.gestures)
    }
    rememberSettings('in',id,{...settingsFor('in',id,index),motion},index)
    save()
  }
  function receive(e){
    if(e.source!==frame.contentWindow||!e.data)return
    const m=e.data
    if(m.task==='ready'){ready=true;fit();send('part',{name:partLabel(id)});detail.refreshAction()}
    if(m.task==='mounted')frame.parentElement.dataset.mounted='true'
    if(m.task==='compare'){detail.classList.toggle('depthFocus',m.depth);fit()}
    if(m.task==='edge')detail.classList.toggle('edgeFocus',m.enabled)
    if(m.task==='save'&&m.motion)commit(m.action,m.motion)
    if(m.task==='flushed')drains.get(m.token)?.()
    if(m.action===session){
      if(m.task==='confirmQuaternion'&&!closeWarning){
        const reply=accepted=>{
          closeWarning=null
          if(session===m.action)send('quaternionDecision',{action:session,accepted})
        }
        if(!gyroSafety.warning||gyroSafety.warning==='missing')reply(!gyroSafety.warning)
        else closeWarning=quaternionReview(gyroSafety.warning,false,reply)
      }
      if(m.task==='calibrate')deviceMaintenance.calibrate()
      if(m.task==='observe'&&bridge)bridge.postMessage({type,session:probe,seq:m.seq,observe:m.observe,frame:m.frame})
      if(m.task==='state')gestures.sync(m.motion)
      if(m.task==='plotAdjust')gestures.plotEdit(m.k,m.key,m.value)
      if(m.task==='pick')gestures.select(m.k)
      if(m.task==='adjust')gestures.edit(m.k,m.params)
      if(m.task==='apply')gestures.toggle(m.motion,m.params)
    }
    if(m.task==='back')exit()
    if(m.task==='pose'&&!press.matches(':active')){
      if(m.raw){
        button.dataset.manual='1'
        pose(button,clampUnit(m.raw[1]),clampUnit(m.raw[0]),true,[],clampUnit(m.raw[2]))
      }else{
        delete button.dataset.manual
        pose(button,0,0,false)
      }
    }
  }
  function tilt(e){
    if(!press.hasPointerCapture(e.pointerId))return
    const box=press.getBoundingClientRect()
    const x=clampUnit(2*(e.clientX-box.left)/box.width-1)
    const y=clampUnit(2*(e.clientY-box.top)/box.height-1)
    button.dataset.manual='1'
    pose(button,x,y,true,[],x)
    send('tilt',{raw:[y,x,x*.5]})
  }
  press.onpointerdown=e=>{
    if(e.button!==0)return
    press.setPointerCapture(e.pointerId)
    tilt(e)
  }
  press.onpointermove=tilt
  press.onlostpointercapture=()=>{
    send('tilt',{raw:null})
    delete button.dataset.manual
    pose(button,0,0,false)
  }
  link.onclick=()=>send('apply')
  $('#back').onclick=()=>exit()
  if(document.activeElement===link)link.blur()
  const artKey=e=>{
    if(e.key==='F7'&&!e.repeat){e.preventDefault();send('finish')}
    if(e.key==='F8'&&!e.repeat){e.preventDefault();send('art')}
  }
  window.addEventListener('keydown',artKey)
  const detachDismiss=dismissOnBlank(detail,()=>exit())
  setupStrip()
  // Keep switching local to the two stable targets. The plot owns its zoom.
  function switchAction(event){
    if(!event.buttons&&!event.ctrlKey&&!event.metaKey)wheel.onwheel(event)
  }
  press.onwheel=link.onwheel=switchAction
  detail.refreshAction()
  window.addEventListener('message',receive)
  detail.sampleMotion=(motion,sample,device)=>{
    if(ready)send('sample',{data:{...motion,controls:scriptControls(sample,device)}})
  }
  detail.flushGyro=flushGyro
  const {detachFocus,fit}=positionFocus(button,press,172,camera=>{if(ready)send('scale',{camera})})
  detail.onclose=()=>{
    if(bridge){
      bridge.removeEventListener('message',observed)
      bridge.postMessage({type,session:probe,close:true})
    }
    closeWarning?.()
    window.removeEventListener('gyro-safety',sensorChanged)
    window.removeEventListener('keydown',artKey)
    detachDismiss()
    detachFocus()
    delete detail.sampleGate
    delete detail.flushGyro
    delete detail.refreshAction
    window.removeEventListener('message',receive)
    delete detail.sampleMotion
    delete button.dataset.manual
    pose(button,0,0,false)
    frame.remove()
    detail.classList.remove('depthFocus','rackFocus','gyroFocus','flowFocus','edgeFocus')
    detail.replaceChildren()
  }
  frame.addEventListener('load',()=>bindingHint.attach(frame.contentDocument))
  frame.src='gyro/index.html'
}

function positionFocus(button,press,origin,onScale){
  // Measure the original part after zoom. A window resize can also change pad scale.
  const syncHit=()=>{
    if(!press.isConnected || detail.classList.contains('leaving'))return
    const bounds=button.getBoundingClientRect(),host=detail.getBoundingClientRect()
    Object.assign(press.style,{left:(bounds.left-host.left)+'px',top:(bounds.top-host.top)+'px',
      width:bounds.width+'px',height:bounds.height+'px',transform:'none'})
  }
  const pad=button.closest('.object')
  detail.style.setProperty('--origin',origin+'px')
  const align=()=>requestAnimationFrame(syncHit)
  pad.addEventListener('transitionend',align)
  scene.classList.add('motionPan')
  let settled=false
  const fit=()=>{
    const camera=Math.min(innerWidth/1680,innerHeight/960)
    detail.style.setProperty('--rig-scale',camera)
    // Use the same target scale as #scene. Its measured width can still
    // belong to the previous window during a reduced-motion transition.
    const dx=detail.classList.contains('depthFocus')?origin-825:0
    scene.style.setProperty('--pan','calc('+dx*camera+'px / var(--scale))')
    onScale?.(camera)
    if(settled)requestAnimationFrame(syncHit)
  }
  fit()
  const zoom=button.closest('.object').getAnimations().filter(a=>a.effect.getKeyframes().some(k=>k.transform))
  Promise.allSettled(zoom.map(a=>a.finished)).then(()=>{settled=true;syncHit()})
  window.addEventListener('resize',fit)
  const detachFocus=()=>{
    window.removeEventListener('resize',fit)
    pad.removeEventListener('transitionend',align)
    scene.classList.remove('motionPan','returning')
    scene.style.removeProperty('--pan')
    detail.style.removeProperty('--origin')
    detail.style.removeProperty('--rig-scale')
  }
  return {detachFocus,fit}
}
