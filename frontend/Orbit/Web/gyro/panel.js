// Layout comparison is local to this inspector and does not touch a binding.
document.body.classList.add('paired','flow','standard')
let partName='陀螺仪'
// Comparison restores the original hierarchy, leaving the selected action intact.
const useRack = true
let depthView = true
function compareFocus(){
  if(depthView&&rigState().focus==='custom')rigState().focus='filter'
  depthView=!depthView
  send('compare',{depth:depthView})
  rack.compare()
}
window.addEventListener('keydown',e=>{
  if(e.key==='F7'&&!e.repeat){e.preventDefault();compareFocus()}
})
let monitorExpanded=false
function setupMonitor(scope){
  const more=document.createElement('button')
  more.type='button'
  more.className='monitorToggle'
  more.title='信号波形、六轴读数、样本回放和静止校准'
  const trace=scope.querySelector('.trace-header')
  trace.append(more)
  const update=()=>{
    scope.classList.toggle('monitorOpen',monitorExpanded)
    more.setAttribute('aria-expanded',String(monitorExpanded))
    more.textContent=monitorExpanded?'收起工具 −':'监看工具 ＋'
    resizeRigCanvas()
  }
  more.onclick=()=>{monitorExpanded=!monitorExpanded;update()}
  update()
}
// The four-stage processor is a preview. It never emits a device report.
const defaults=structuredClone(rigState())
const send=(task,data={})=>{if(parent!==window)parent.postMessage({task,...data},'*')}
let action=null,historyBack=[],historyForward=[],saveTimer,lastSaved=''
let gravityWarning='',pendingQuaternion=null
function requestQuaternion(apply){
  if(!gravityWarning)return apply()
  if(gravityWarning==='missing'||pendingQuaternion)return
  pendingQuaternion=apply
  send('confirmQuaternion',{action})
}
function gravityHint(){
  if(rigState().selected!=='project')return ''
  if(gravityWarning==='missing')return '缺少加速度计，四元数不可用。推荐使用简单模式。'
  if(!gravityWarning)return ''
  const reason=gravityWarning==='unconfirmed'?'加速度计未通过验证':'加速度计异常'
  return reason+'，推荐使用简单模式。四元数结果可能有误。'
}
function paintGravity(){
  const hint=gravityHint()
  for(const b of document.querySelectorAll('.mode-card49 .mode-stop52,.mode-card49 .mode-choices51 button')){
    if(b.textContent!=='四元数')continue
    b.classList.toggle('gravityWarning',!!hint)
    b.title=hint
  }
  rack.gravity(hint)
}
let packet=null,sampling=null,prevSource='',tilt=null,showingPose=false
const live=()=>packet&&performance.now()-packet.at<300
const userFields=['activation','stages','plane','algorithm','mode','gameSpace','selected','focus','camera',
  'horizontalAxis18','verticalAxis18','verticalSign18','horizontalSign18','horizontalQuatSign46','verticalQuatSign46','bias']
function settings(){
  const r=rigState()
  return Object.fromEntries(userFields.filter(k=>r[k]!==undefined).map(k=>[k,r[k]]))
}
function flush(){
  clearTimeout(saveTimer)
  if(action===null)return
  const motion=settings(),key=JSON.stringify(motion)
  if(key!==lastSaved){send('save',{action,motion});lastSaved=key}
}
function saveLab(){
  clearTimeout(saveTimer)
  saveTimer=setTimeout(flush,120)
}
function checkpoint(){
  const state=structuredClone(settings())
  if(JSON.stringify(historyBack.at(-1))!==JSON.stringify(state)){
    historyBack.push(state)
    if(historyBack.length>30)historyBack.shift()
  }
  historyForward=[]
}
function loadParams(params){
  lab.rig=structuredClone(defaults)
  if(params)for(const k of userFields)if(Object.hasOwn(params,k))lab.rig[k]=params[k]
  if(!Object.hasOwn(pathNames,lab.rig.selected))lab.rig.selected='space'
  motionGate.reset()
  sampling=tilt=null
  quat18=[1,0,0,0]
  rigFrame=null
  rigFilter3.fill(0);rigFilter2.fill(0)
  rigSamples=[];motionHistory=[]
  transition6=null
  resetVolumeMotion()
  renderGyro()
}
function historyStep(redo){
  const stack=redo?historyForward:historyBack
  if(!stack.length)return
  ;(redo?historyBack:historyForward).push(structuredClone(settings()))
  loadParams(stack.pop())
  flush()
}
function sample(data){
  const vector=a=>Array.isArray(a)&&a.length===3&&a.every(Number.isFinite)
  if(!vector(data?.angular))return
  packet={...data,acceleration:vector(data.acceleration)?data.acceleration:null,at:performance.now()}
  if(!tilt&&!rigState().playing)instrumentPreview.observe(packet)
  if(!sampling||rigState().mode==='穿透')return
  if(Math.hypot(...packet.angular)>5){
    sampling=null;toast('检测到移动，请放稳后重试');return
  }
  sampling.points.push(packet.angular)
  if(packet.at-sampling.start>=1200&&sampling.points.length>=12){
    checkpoint()
    const points=sampling.points
    lab.rig.bias=packet.angular.map((_,i)=>points.reduce((a,p)=>a+p[i],0)/points.length)
    sampling=null
    quat18=[1,0,0,0]
    saveLab();toast('已保存此行为的静止零偏')
  }
}
// Modes with no route editor show the actual axis readings in its place.
let refreshChannels
function mountChannels(body,r){
  refreshChannels=null
  if(r.selected!=='project'||r.mode!=='穿透')return
  const meter=document.createElement('section')
  meter.className='channelMeter'
  const columns=['三轴角速度','处理前 °/s','处理后 °/s']
  meter.innerHTML='<h3>'+columns[0]+'</h3><div><b>轴</b><span>'+columns[1]+'</span><span>'+columns[2]+'</span></div>'+
    ['X','Y','Z'].map(axis=>'<div><b>'+axis+'</b><output></output><output></output></div>').join('')
  body.append(meter)
  const cells=meter.querySelectorAll('output')
  refreshChannels=()=>{
    if(!rigFrame)return
    cells.forEach((cell,i)=>{
      const axis=i>>1
      const num=(i%2?rigFrame.space[axis]:rigFrame.raw[axis])*180
      const value=(num||0).toFixed(2)
      if(cell.value!==value)cell.value=value
    })
  }
}
function readSignal(){
  const r=rigState()
  const hardware=live()
  const pass=r.mode==='穿透'
  if(pass||!hardware||r.playing||tilt)sampling=null
  if(tilt){
    r.raw=tilt
    r.manualAccel6=[0,0,1]
  }else if(!r.playing){
    r.raw=hardware?packet.angular.map((v,i)=>(pass?v:v-(r.bias?.[i]||0))/180):[0,0,0]
    r.manualAccel6=hardware?(packet.acceleration??[0,0,0]):[0,0,1]
  }
  if(r.playing||showingPose){
    send('pose',{raw:r.playing?r.raw:null})
    showingPose=r.playing
  }
  const source=tilt?'拖动测试':r.playing?'样本回放':hardware?'设备输入':'等待手柄输入'
  const key=source+r.selected+r.mode+gyroAccel.channel(r)
  if(prevSource!==key){rigSamples=[];motionHistory=[];prevSource=key}
  const signal=rigSamples.at(-1)
  if(signal)$$('.trace-header output').forEach((n,i)=>{
    const value=(signal[i]*180).toFixed(2)
    if(n.value!==value)n.value=value
  })
  const label=$('#calibration-state'),cal=$('#rig-calibrate')
  if(!label||!cal)return
  const noAccel=hardware&&!tilt&&!r.playing&&!packet.acceleration
  const state=noAccel&&r.mode==='四元数'?'缺少加速度计 · 四元数不可用':
    source+(motionGate.enabled()?'':' · 已暂停')+(pass?(noAccel?' · 仅角速度':' · 原始六轴'):hardware&&!r.playing?(r.bias?' · 已校准':' · 未校准'):'')
  if(label.textContent!==state)label.textContent=state
  cal.disabled=pass||!!tilt||!!sampling||!hardware||r.playing
  const title=sampling?'请保持静止…':'静止校准'
  if(cal.textContent!==title)cal.textContent=title
  refreshChannels?.()
  if(useRack)rack.update()
}
let showMatrix=false
const renderInstrument=renderGyro
renderGyro=function(){
  rack.release()
  const previous=$('.controlbody9'),y=previous?.scrollTop||0
  const previousNode=previous?.querySelector('.node-tabs49 [aria-pressed=true]')?.textContent
  const r=rigState()
  if(r.focus==='custom'&&!r.stages[r.selected]?.customFilters?.length)r.focus='dead'
  const key=r.selected+'/'+r.focus
  const same=previous?.dataset.panel===key
  renderInstrument()
  paintGravity()
  const icon=d=>'<svg aria-hidden="true" viewBox="0 0 16 16"><path d="'+d+'"/></svg>'
  const scope=$('.scope-title span')
  scope.textContent='信号监看'
  scope.insertAdjacentHTML('beforebegin',icon('M0 7h3V3h2V1h2v4h1v4h1v3h1V8h1V5h2v2h3v2h-4v3h-1v3H8v-3H7V9H6V5H5v4H0z'))
  $('.platehead9').insertAdjacentHTML('afterbegin',icon('M0 3h3V1h4v2h9v2H7v1H3V5H0z M0 8h9V6h4v2h3v2h-3v1H9v-1H0z M0 13h4v-2h4v2h8v2H8v1H4v-1H0z'))
  for(const el of $$('.threshold-layout31 section>header,.selector-title27,.panel-card49>header')){
    if(el.childElementCount===0)el.textContent=el.textContent.replace(/^\d+\s*\/\s*/,'')
  }
  for(const el of $$('[data-stage]'))el.title=el.innerText.trim().split('\n').at(-1)
  $('.scope-screen').after($('#readouts18'))
  const body=$('.controlbody9')
  body.dataset.panel=key
  if(same)body.scrollTop=y
  const play=$('#rig-play'),scenario=$('#rig-scenario'),cal=$('#rig-calibrate')
  const foot=$('.scope-foot')
  foot.insertBefore(scenario,cal)
  foot.insertBefore(play,cal)
  scenario.hidden=play.hidden=false
  const updatePlay=()=>{
    play.textContent=r.playing?'停止回放':'回放样本'
    play.setAttribute('aria-pressed',r.playing)
    readSignal()
  }
  play.onclick=()=>{
    r.playing=!r.playing;r.sample=0;delete r.manualAccel6
    updatePlay()
  }
  scenario.onchange=()=>{r.scenario=scenario.value;r.playing=false;play.click()}
  cal.onclick=()=>{if(r.mode!=='穿透'&&live()&&!r.playing)sampling={start:performance.now(),points:[]}}
  $('.trace-header').innerHTML='<span><i></i>处理前 <output></output><i></i>处理后 <output></output></span><span class="unit">°/s</span><span>最近 4 秒</span>'
  for(const button of $$('.plate-tabs9 [data-focus]')){
    button.insertAdjacentHTML('afterbegin',instrumentGlyph(button.dataset.focus))
  }
  const chain={
    raw:'M0 5h2v2H0zM3 2h2v8H3zM6 0h2v12H6zM9 4h2v4H9z',
    space:'M3 0h9v9H9v3H0V3h3z M5 2v1h4v4h1V2z M2 5v5h5V5z',
    project:'M0 0h5v2H2v3H0zM7 0h5v5h-2V2H7zM0 7h2v3h3v2H0zM10 7h2v5H7v-2h3zM4 4h4v4H4z',
    flat:'M0 1h2v8h10v2H0zM4 6h2v2H4zM6 4h2v2H6zM8 2h3v2H8z'
  }
  for(const button of $$('.path-slot [data-stage]')){
    const path=chain[button.dataset.stage]
    if(path)button.insertAdjacentHTML('afterbegin','<svg class="modulePixel" aria-hidden="true" viewBox="0 0 12 12"><path fill-rule="evenodd" d="'+path+'"/></svg>')
  }
  const scopeBox=$('.scope-bezel')
  scopeBox.querySelector('.scope-title span').textContent='响应预览'
  const details=document.createElement('button')
  details.type='button'
  details.className='matrix-toggle'
  details.textContent='六轴读数'
  const updateDetails=()=>{
    scopeBox.classList.toggle('telemetry',showMatrix)
    details.setAttribute('aria-expanded',String(showMatrix))
    $('#readouts18').setAttribute('aria-hidden',String(!showMatrix))
  }
  details.onclick=()=>{showMatrix=!showMatrix;updateDetails()}
  $('.trace-header').lastElementChild.replaceWith(details)
  updateDetails()
  setupMonitor(scopeBox)
  mountMotionScripts(body,r)
  drawParts()
  mountHardware(body)
  if(same)body.scrollTop=y
  const node=body.querySelector(".node-tabs49 [aria-pressed=true]")
  if(node&&node.textContent!==previousNode){
    body.scrollTop=node===node.parentElement.firstElementChild?0:body.scrollHeight
    node.parentElement.scrollLeft=Math.max(0,node.offsetLeft-node.parentElement.clientWidth/2)
  }
  const shape=$('.threshold-layout31')
  if(shape)shape.classList.toggle('perAxis',!radial21(r.stages[r.selected]))
  const stage=r.stages[r.selected]
  const module=stage?r.focus:r.selected
  document.body.dataset.module=module
  applyHierarchy()
  mountChannels(body,r)
  motionGate.mount(body)
  if(module==='accel' && depthView){
    const row=body.querySelector('.enable-row49')
    if(row)gyroAccel.mount(row,r.selected,!stage.on||stageDisabled(r.selected))
  }
  updatePlay()
  if(useRack)rack.attach()
  gesturePanel.mount(body)
  resizeRigCanvas()
  saveLab()
}
window.addEventListener('message',event=>{
  if(event.source!==parent)return
  const m=event.data
  switch(m?.task){
    case 'filterWarning':toast(m.text);break
    case 'gravity':
      if(m.action===action){gravityWarning=m.warning;paintGravity()}
      break
    case 'quaternionDecision':
      if(m.action===action){
        const apply=pendingQuaternion
        pendingQuaternion=null
        if(m.accepted&&gravityWarning!=='missing')apply?.()
      }
      break
    case 'gateKeys':motionGate.sample(m.held);instrumentPreview.keys(m.held);break
    case 'observed':instrumentPreview.receive(m);break
    case 'load':
      motionGate.configure(m.keys||[])
      flush()
      gravityWarning=m.warning||'';pendingQuaternion=null
      action=m.action;instrumentPreview.load(m.native);historyBack=[];historyForward=[]
      currentPage='gyro';zooms41.clear()
      loadParams(m.params)
      lastSaved=JSON.stringify(settings())
      break
    case 'directions':gesturePanel.update(m);break
    case 'apply':flush();gesturePanel.apply();break
    case 'scale':document.body.style.setProperty('--fi-local',String(m.camera));break
    case 'part':partName=m.name;applyHierarchy();break
    case 'finish':compareFocus();break
    case 'art':switchArt();break
    case 'sample':sample(m.data);break
    case 'tilt':
      tilt=m.raw
      if(tilt&&rigState().playing){
        rigState().playing=false
        $('#rig-play').textContent='回放样本'
        $('#rig-play').setAttribute('aria-pressed',false)
      }
      readSignal()
      break
    case 'flush':flush();send('flushed',{token:m.token});break
  }
})
document.addEventListener('keydown',e=>{
  if(e.defaultPrevented||e.isComposing)return
  if(e.key==='Escape'&&!document.querySelector('dialog[open]')){
    // Let Escape close the open dropdown even after a category jump.
    if(e.target.closest?.('option,.memberJumps'))return
    e.preventDefault()
    if(e.target.matches('input[type=number],select'))e.target.blur()
    else send('back')
  }
  if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='z'&&!e.target.matches('input')){
    e.preventDefault();historyStep(e.shiftKey)
  }
})
for(const event of ['pointerup','change','keyup'])document.addEventListener(event,saveLab,true)
if(window!==parent)dismissOnBlank(document,()=>{flush();send('back')})
if(window===parent){currentPage='gyro';loadParams()}
else send('ready')
// Reuse the stage switch and native numeric fields in both layouts.
function applyHierarchy(){
  const heading=$('.platehead9 h2')
  if(!heading)return
  const flow=document.body.classList.contains('flow')
  const r=rigState(),m=r.stages[r.selected]
  function label(el,value){
    if(!el)return
    if(!el.hasAttribute('data-original'))el.dataset.original=el.textContent
    el.textContent=flow?value:el.dataset.original
  }
  for(const [i,b] of $$('.telemetry10 header b').entries()){
    label(b,['角速度','加速度'][i])
  }
  label(heading,partName)
  heading.title=partName
  label($('.plate-power9 span'),r.selected==='space'?'三维处理':'二维处理')
  label($('.selector-title27'),'形状')
  if($('.threshold-layout31')&&m){
    const cut=r.focus==='dead'
    label($('.master-section31>header'),cut?'死区半径':'缩减终点')
    label($('.axes-section31>header'),cut?'分轴死区':'分轴缩减终点')
    const tip=$('.instrument-help')
    if(tip){
      const names={球形:'各方向共用一个半径',圆形:'各方向共用一个半径',椭圆:'横向和纵向分别设置半径',椭球:'三个轴分别设置半径',逐轴:'各轴独立判断'}
      label(tip,cut?names[m.shape]+'，死区内无输出。':'终点需高于死区，设为 0 可关闭缩减。')
    }
    for(const input of $$('.threshold-layout31 input[type=number]'))input.title='点击输入数值，或拖动上方旋钮'
    syncDisplay()
  }
}
// The LCD is the original numeric field. Formatting only affects its idle display.
function syncDisplay(){
  for(const input of $$('.threshold-layout31 input[data-rig]')){
    const raw=Number(readRig(input.dataset.rig))
    if(!Number.isFinite(raw))continue
    const value=raw.toFixed(2)
    if(input.parentElement.dataset.reading!==value){
      input.parentElement.dataset.reading=value
      input.parentElement.toggleAttribute('data-long',value.length>=7)
    }
  }
}
const priorSync=sync31
sync31=function(){priorSync();syncDisplay()}
