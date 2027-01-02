const clampUnit=n=>Math.min(1,Math.max(-1,n))
let liveElements=[]
function shapeTrigger(el){
  const text=document.createElement('span')
  text.textContent=el.textContent
  el.dataset.depth='0'
  const face='M7 26V11L17 1H61L71 11V26Z'
  el.innerHTML='<svg viewBox="0 0 78 36" aria-hidden="true" stroke="currentColor" stroke-width="2">'+
    '<path d="M3 35V31H8V25H70V31H75V35Z" fill="var(--edge)"/>'+
    '<g class="shoe"><path d="'+face+'" fill="var(--key-face)" stroke="none"/>'+
    '<path class="travelOutline" d="'+face+'" fill="none"/>'+
    '<path d="M7 26H71V30H7Z" fill="var(--key-wall)"/></g></svg>'
  el.append(text)
}
function prepareControls(){
  for(const el of document.querySelectorAll('.pad .travel:not(:has(svg))'))shapeTrigger(el)
  liveElements=[...document.querySelectorAll('#equipment .control[data-id],#left .control[data-port]')]
    .filter(el=>!el.dataset.id?.includes(' / '))
  for(const label of document.querySelectorAll('.pad.editable .shoulder:is(.travel,.digital) span')){
    const units=[...label.textContent].reduce((n,c)=>n+(c.charCodeAt(0)>255?1:.62),0)
    if(units>3)label.style.fontSize=Math.max(10,Math.floor(54/units))+'px'
  }
  mountActivity()
  for(const el of document.querySelectorAll('.pad .stick,.pad .touch,.pad .gyro')){
    if(el.querySelector('.mechanism'))continue
    const layer=document.createElement('i')
    layer.className='mechanism'
    if(el.matches('.stick')){
      layer.innerHTML='<i class="stem"></i><i class="cap"></i>'
      const center=el.nextElementSibling
      const cap=layer.lastChild
      cap.textContent=el.textContent
      if(center?.matches('.stickPress')){
        el.pressButton=center
        center.stickBody=el
        const movement=document.createElement('span')
        movement.className='moveLabel'
        movement.textContent=cap.textContent
        const label=document.createElement('span')
        label.className='switchLabel'
        label.textContent=center.textContent
        cap.replaceChildren(movement,label)
        for(const [part,kind] of [[el,'推动'],[center,'按压']]){
          const caption=(part===el?movement.textContent:label.textContent)+' · '+kind
          part.setAttribute('aria-label',caption)
          part.title=caption
        }
      }
      el.replaceChildren(layer)
    }else if(el.matches('.touch')){
      el.append(layer)
    }else{
      layer.innerHTML='<i class="bearing"></i><i class="orbit"></i><i class="shaft"></i>'
      el.append(layer)
    }
  }
  for(const el of liveElements)if(el.matches('.composite')){
    el.sourceGroup=savedGroup(el.dataset.id||el.dataset.port)?.group
  }
  for(const el of document.querySelectorAll('.pad .rail,.pad .gimbal')){
    if(!el.axisRange)initInstrument(el)
  }
}
// Channel order is the decoded physical frame, not offsets into a HID packet.
// The descriptor is also used for the HID labels on detached controls.
const sonyButtons={
  DS4:['A','B','X','Y','LB','RB','View','Menu','L3','R3','M1','触摸板'],
  DualSense:['A','B','X','Y','View','M1','Menu','L3','R3','LB','RB','Mute','触摸板']
}
sonyButtons.DSE=[...sonyButtons.DualSense,'FnL','FnR','BackL','BackR']
const sonyProducts=new Map([[0x0df2,'DSE'],[0x0ce6,'DualSense'],[0x05c4,'DS4'],[0x09cc,'DS4']])
const nativePads=new Map()
function decodeFrame(packet,kind){
  const {buttons,hat,axes,travel}=packet
  const keys={}
  sonyButtons[kind].forEach((id,i)=>keys[id]=!!(buttons&(1<<i)))
  ;['↑','→','↓','←'].forEach((id,i)=>keys[id]=!!(hat&(1<<i)))
  for(const id of triggerIds)keys[id]=travel[id]>=.5
  // The Input module reports angular velocity in radians/s. Full tilt at 300°/s.
  const gyro=packet.gyro.map(v=>clampUnit(v*180/(300*Math.PI)))
  // Keep full-fidelity readings separate from the clamped artwork tilt.
  const motion=packet.gyro.length===3?{
    angular:packet.gyro.map(v=>v*180/Math.PI),
    acceleration:packet.accel?.length===3?packet.accel.map(v=>v/9.80665):null
  }:null
  return {native:true,keys,axes,travel,gyro,motion,transport:packet.transport,touch:packet.touch.filter(pt=>pt[2]>=0)}
}
function receivePad(packet){
  if(packet?.type!=='orbit-pad')return
  if(packet.paused){
    for(const pad of nativePads.values())pad.at=-Infinity
    if(behaviorLink)mappingTrace.observe(null)
    return
  }
  const key='native'+packet.source
  if(packet.removed){
    if(nativePads.delete(key))deviceBar.refreshPads()
    return
  }
  const kind=sonyProducts.get(packet.product)
  if(!kind)return
  const first=!nativePads.has(key)
  nativePads.set(key,{key,kind,product:packet.product,sample:decodeFrame(packet,kind),at:performance.now()})
  if(first)deviceBar.refreshPads()
  if(activeInput?.key===key){
    const sample=nativePads.get(key).sample
    if(behaviorLink)mappingTrace.observe(sample)
    if(sample.motion)detail.sampleMotion?.(sample.motion,sample,{kind})
  }
}
window.chrome?.webview?.addEventListener('message',e=>receivePad(e.data))
const standardChannels=['A','B','X','Y','LB','RB','LT','RT','View','Menu','L3','R3','↑','↓','←','→','M1','触摸板']
function standardSample(pad){
  const keys={}

  pad.buttons.forEach((b,i)=>{
    keys['HidButton'+(i+1)]=b.pressed
    if(pad.mapping==='standard'&&standardChannels[i])keys[standardChannels[i]]=b.pressed
  })
  return {keys,travel:pad.mapping==='standard'?{LT:pad.buttons[6]?.value,RT:pad.buttons[7]?.value}:{},axes:pad.axes,touch:[],gyro:[0,0,0]}
}
function pose(el,x,y,press,contacts=[],roll=0){
  const style=el.style
  const val=(k,v)=>{if(style.getPropertyValue(k)!==v)style.setProperty(k,v)}
  if(el.axisRange){
    ;[x,y]=limitAxes(el.axisRange,x,y)
    press=Math.hypot(x,y)>.02
  }
  el.classList.toggle('live',!!press||contacts.length>0)
  if(el.matches('.stick')){el.stickX=x;el.stickY=y;el.axisMagnitude=Math.hypot(x,y)}
  if(el.matches('.stick')){
    // Project the display only. The 35-unit well must also fit the rim and the click travel.
    const magnitude=Math.hypot(x,y)
    const scale=Math.max(1,magnitude)
    const dx=x/scale,dy=y/scale
    const reach=8
    val('--mx',(dx*reach).toFixed(2)+'px')
    val('--my',(dy*reach).toFixed(2)+'px')
    // A single pivot perpendicular to the input keeps diagonal tilt equal to axial tilt.
    val('--tilt',magnitude ? 'rotate3d('+(-dy).toFixed(4)+','+dx.toFixed(4)+',0,'+(Math.min(1,magnitude)*32).toFixed(2)+'deg)' : 'none')
    if(el.pressButton){
      const hit=el.pressButton.style
      for(const k of ['--mx','--my','--tilt']){
        const v=style.getPropertyValue(k)
        if(hit.getPropertyValue(k)!==v)hit.setProperty(k,v)
      }
    }
  }else if(el.matches('.rail')){
    paintRail(el,x+y,val)
  }else if(el.matches('.gyro')){
    val('--rx',(-y*34).toFixed(1)+'deg')
    val('--ry',(x*34).toFixed(1)+'deg')
    val('--rz',(roll*50).toFixed(1)+'deg')
  }
  if(!el.matches('.touch'))return
  el.classList.toggle('touch-down',!!press)
  const layer=el.querySelector('.mechanism')
  if(!layer)return
  while(layer.childElementCount<contacts.length)layer.append(document.createElement('i'))
  while(layer.childElementCount>contacts.length)layer.lastElementChild.remove()
  contacts.forEach((pt,i)=>{
    const dot=layer.children[i]
    const x=clampUnit(pt[0]*2-1),y=clampUnit(pt[1]*2-1)
    const radius=el.dataset.surface==='circle'?Math.max(1,Math.hypot(x,y)):1
    // Keep a 2px safety gap around the 8px dot, including at the circular rim.
    const position=v=>'calc(50% + (50% - 6px) * '+v/radius+')'
    dot.style.left=position(x)
    dot.style.top=position(y)
  })
}
function setTravel(el,value){
  el.rawTravel=value
  const v=Math.round(Math.max(0,Math.min(1,value))*100)
  if(el.dataset.depth===String(v))return
  el.dataset.depth=v
  el.style.setProperty('--depth',v)
  el.style.setProperty('--drop',v*.04+'px')
}
const stickAxes=axes.slice(2)
// Read the current shape and group, even after renaming or reassigning a key.
function sourceSubtype(el){
  const {id,unit}=el.dataset
  if(el.matches('.travel,.digital'))return '扳机'
  if(el.matches('.shoulder'))return '肩键'
  if(el.matches('.small'))return '菜单键'
  if(el.matches('.paddle'))return '背键'
  if(el.matches('.aux'))return '附加键'
  if(el.matches('.direction'))return '十字键'
  if(el.matches('.compass'))return '分体十字键'
  if(el.matches('.face'))return unit==='face'?'面键':isRawChannel(id,board())?'HID 按键':'圆键'
  if(el.matches('.touch'))return '触摸板'
  if(el.matches('.gyro'))return '陀螺仪'
  if(el.matches('.gimbal'))return '组合轴'
  if(el.matches('.stickPress'))return '摇杆按压'
  if(el.matches('.stick'))return '摇杆'
  if(el.matches('.rail')){
    if(axisSign(id))return axisSign(id)>0?'正向':'负向'
    if(el.matches('.composite'))return '组合轴'
    return 'HID 轴'
  }
  return ''
}
// Only the selected layout populates the control pickers.
function inputSources(exclude){
  const controls=[...document.querySelectorAll('#equipment .control[data-id]')]
  const types=['按键','单向轴','双向轴','双轴组合','传感器','坐标']
  return types.flatMap(type=>controls.filter(el=>el.dataset.id!==exclude&&focusType(el)===type)
    .map(el=>({id:el.dataset.id,name:partLabel(el.dataset.id),type,subtype:sourceSubtype(el),el})))
}
// A saved condition can refer to an axis hidden by the current layout.
// Keep these channels available for monitoring, without duplicating picker rows.
function conditionSources(exclude){
  const channels=inputSources(exclude)
  const shown=new Set(channels.map(item=>item.id))
  const generic=inputKind()==='通用 HID'
  const roots=generic?hidAxes:stickAxes
  const physical=deviceLibrary.source()?.ports
  const ports=[...(generic?[]:sticks),...roots.flatMap(id=>[id,...axisChildren(id)])]
  for(const id of ports){
    if(id===exclude||shown.has(id)||physical&&!physical.includes(parentAxis(id)))continue
    channels.push({id,name:partLabel(id),hidden:true})
  }
  return channels
}
let monitorAxes=[],monitorConditions=null
function axisSample(id,values){
  const sign=axisSign(id),root=sign?id.slice(0,-1):id
  const index=root.startsWith('HidAxis')?Number(root.slice(7))-1:stickAxes.indexOf(root)
  if(index<0)return null
  const v=clampUnit(values[index]||0)
  return sign?Math.max(0,sign*v):v
}
function sourceActive(item){
  if(!item)return false
  const {el,id}=item
  if(item.hidden){
    if(sticks.includes(id)){
      const i=id==='LS'?0:2
      return Math.hypot(monitorAxes[i]||0,monitorAxes[i+1]||0)>=.5
    }
    return Math.abs(axisSample(id,monitorAxes))>=.5
  }
  if(!el)return false
  if(id==='陀螺仪'&&monitorConditions?.gyro!=null)return monitorConditions.gyro
  if(el.matches('.travel')){
    const axis=triggerIds.indexOf(id)
    if(axis>=0&&monitorConditions?.triggers)return !!monitorConditions.triggers[axis]
    return (el.rawTravel??0)>=.5
  }
  if(el.matches('.rail'))return Math.abs(el.railValue||0)>=.5
  if(el.matches('.stick'))return el.axisMagnitude>=.5
  return el.classList.contains('live')
}
function groupSample(g,read){
  const positive=k=>Math.max(0,read(k))
  const diff=(a,b)=>a===b?read(a):positive(b)-positive(a)
  const [a,b,c,d]=g.members
  if(axisSeats(g))return [diff(b,c),diff(a,d)]
  if(g.shape==='pair')return [read(a),read(b)]
  return [diff(a,b),0]
}
function paintSample({keys,axes,touch,gyro,travel={},conditions}){
  monitorConditions=conditions
  monitorAxes=axes
  const read=k=>{
    if(!k)return 0
    if(triggerIds.includes(k))return travel[k]??(keys[k]?1:0)
    return axisSample(k,axes)??Number(!!keys[k])
  }
  for(const el of liveElements){
    if(el.dataset.manual)continue
    const id=el.dataset.id||el.dataset.port
    const g=el.matches('.composite')?el.sourceGroup:null
    if(g?.shape==='trigger'){
      const source=g.members[0]
      // A signed source rests at zero. Its positive half drives trigger travel.
      const depth=Math.max(0,read(source))
      if(el.matches('.travel'))setTravel(el,depth)
      const pressed=el.matches('.digital')?depth>=.5:depth>.02
      pose(el,0,0,pressed)
      continue
    }
    if(el.matches('.digital')&&triggerIds.includes(id)){
      pose(el,0,0,read(id)>=.5)
      continue
    }
    if(el.matches('.travel')){
      const depth=travel[id]??0
      setTravel(el,depth)
      pose(el,0,0,depth>.02||keys[id])
      continue
    }
    let x=0,y=0,z=0
    if(g){
      ;[x,y]=groupSample(g,read)
    }
    else if(sticks.includes(id)){
      const n=id==='LS'?0:2
      x=axes[n]||0;y=axes[n+1]||0
      el.classList.toggle('stick-down',!!keys[stickSwitch[id]])
    }
    else if(el.matches('.rail'))x=(axisSign(id)||1)*read(id)
    else if(triggerIds.includes(id))x=travel[id]??0
    else if(id==='陀螺仪')[y,x,z]=gyro
    pose(el,x,y,keys[id]||Math.max(Math.abs(x),Math.abs(y),Math.abs(z))>.08,id==='触摸板'?touch:[],z)
  }
  keyDirections.sample(axes,read)
  detail.touchSample?.(touch,!!keys['触摸板'])
  detail.sampleGate?.()
}
const idleReport={keys:{},axes:[],touch:[],gyro:[0,0,0],travel:{}}

// Dim only the active device. Keep the existing contrast of enlarged close-ups.
let monitorStages=[]
function mountActivity(){
  const visible=mode==='both'?'.side .world:not(.closeup) .mini.shown':'#equipment .object'
  const nodes=[...document.querySelectorAll(visible)]
  for(const {el} of monitorStages)if(!nodes.includes(el))el.classList.remove('monitoring')
  monitorStages=nodes.map(el=>monitorStages.find(s=>s.el===el)||{el,until:0})
}
function updateActivity(time){
  for(const stage of monitorStages){
    const {el}=stage
    // Bridge brief gaps between successive button presses.
    if(el.querySelector('.control.live,.control.wheel-active'))stage.until=time+130
    el.classList.toggle('monitoring',time<stage.until)
  }
}

// A wheel notch is a short directional pulse, scoped to the pictured mouse.
const wheelKey='.optical .control:is(.mouse3,.mouse4)'
let wheelPulse=null,wheelTimer
function clearWheelPulse(){
  clearTimeout(wheelTimer)
  wheelPulse?.classList.remove('wheel-active')
  wheelPulse=null
}
window.addEventListener('wheel',e=>{
  if(!e.deltaY||e.ctrlKey||document.querySelector('dialog[open]'))return
  const mouse=e.target.closest('#equipment .optical,#right .optical')
  if(!mouse||!['out','both'].includes(mode))return
  const key=mouse.querySelector(e.deltaY<0?'.mouse3':'.mouse4')
  if(!key)return
  e.preventDefault()
  clearWheelPulse()
  wheelPulse=key
  key.classList.add('wheel-active')
  wheelTimer=setTimeout(clearWheelPulse,100)
},{passive:false})
let connected=false
const statusReadout=document.getElementById('monitorText')
function monitor(t){
  requestAnimationFrame(monitor)
  if(mode==='intro')return
  const native=activeInput&&nativePads.get(activeInput.key)
  let sample=native&&native.at!==-Infinity&&(native.driver||t-native.at<250)?native.sample:null
  if(!sample&&activeInput?.index!=null&&navigator.getGamepads){
    let pad
    try{pad=navigator.getGamepads()[activeInput.index]}catch{}
    if(pad)sample=standardSample(pad)
  }
  if(behaviorLink)mappingTrace.observe(sample)
  if(!native?.driver&&activeInput?.index!=null)quickPair.observe(sample)
  if(sample||connected)paintSample(sample||idleReport)
  updateActivity(t)
  const state=!sample?sourceSession.state||'等待手柄输入':native?.driver?[...(sample.motion?[sample.motion.acceleration?'六轴':'陀螺仪']:[]),...(native.contacts?['触点']:[]),'按键','轴'].join(' · '):sample.native?'触点 · 六轴 · 按键':
    sonyBoards.includes(activeInput?.kind)?'标准输入 · 未收到扩展报告':'按键 · 摇杆'
  if(statusReadout.textContent!==state){
    statusReadout.textContent=state
  }
  if(connected!==!!sample){
    connected=!!sample
    statusReadout.classList.toggle('online',connected)
    deviceBar.refreshInput()
  }
}
// The monitor reads mode and deviceBar from scripts that follow this one.
window.addEventListener('DOMContentLoaded',()=>requestAnimationFrame(monitor),{once:true})
function probe(el,press){
  const touch=el.matches('.touch')
  if(touch&&el.dataset.surface==='circle')press.style.clipPath='circle(50%)'
  const contacts=new Map()
  press.setAttribute('aria-label',touch?'滑动测试触点，按住 Ctrl 试压':el.matches('.gyro')?'拖动测试倾转':'拖动测试摇杆')
  function move(e){
    if(!press.hasPointerCapture(e.pointerId))return
    const box=press.getBoundingClientRect()
    const x=clampUnit((e.clientX-box.left)/box.width*2-1),y=clampUnit((e.clientY-box.top)/box.height*2-1)
    contacts.set(e.pointerId,[(x+1)/2,(y+1)/2])
    if(el.matches('.stick'))el.classList.toggle('stick-down',e.ctrlKey)
    pose(el,x,y,!touch||e.ctrlKey,touch?[...contacts.values()]:[],x)
  }
  press.onpointerdown=e=>{el.dataset.manual='1';press.setPointerCapture(e.pointerId);move(e)}
  press.onpointermove=move
  press.onlostpointercapture=e=>{
    contacts.delete(e.pointerId)
    if(!contacts.size){delete el.dataset.manual;el.classList.remove('stick-down')}
    pose(el,0,0,contacts.size&&(!touch||e.ctrlKey),touch?[...contacts.values()]:[])
  }
}
