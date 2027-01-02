const turnDemo=new URLSearchParams(location.search).get('v')==='turn-instrument'
const storeKey=turnDemo?'freeinput.orbit.stick-turn-demo-v1':'freeinput.orbit.gyro-space-1218'
const initial=['瞄准','射击','跳跃','移动','换弹','交互','蹲下','冲刺','切换武器','标记','背包','治疗']
const blank=name=>({name,profileId:crypto.randomUUID(),bindings:{},params:{}})
// Only the browser preview reads localStorage. The desktop uses the native
// workspace codec for bindings, inactive profiles and history variants.
function previewSettings(key,value){
  if(key!=='analogOutput'||value?.type!=='mouse'&&value?.paths?.xy?.mode!=='relative')return value
  for(const p of Object.values(value.paths||{})){
    if(p.mode==='relative'){
      const turns=p.spanUnit==='turns'
      p.mode='angle'
      p.counts=turns?p.counts??12000:p.spanCounts??1000
      p.scale=turns?p.turnShare??100:100
      for(const k of ['viewRoute','scaleX','scaleY','verticalPercent'])delete p[k]
    }
    for(const k of ['spanCounts','turnShare','spanUnit'])delete p[k]
  }
  return value
}
const db=(behaviorLink?behaviorLink.open():JSON.parse(localStorage.getItem(storeKey),previewSettings))||{
  names:initial,history:{},
  profiles:[{...blank('默认配置'),bindings:{0:{in:['LT'],out:['鼠标 / 右键']},1:{in:['RT'],out:['鼠标 / 左键']},2:{in:['A'],out:['键盘 / Space']}}}],profile:0
}
const layers=layerModel(db)
function save(){
  layers.collect()
  if(padDefaults.commit())return
  if(behaviorLink)return behaviorLink.save()
  localStorage.setItem(storeKey,JSON.stringify(db))
}
if(db.virtual!=null){
  db.lastViewedPad??=db.virtual
  delete db.virtual
}
db.actionIds??=db.names.map(()=>crypto.randomUUID())
db.names.forEach((name,i)=>{
  if(actionsView.parts(name).length>1)actionsView.rename(i,name,(db.aliases?.[db.actionIds[i]]||[]).join('，'))
})
touchModel.migrateRegions(db)
if(turnDemo&&!localStorage.getItem(storeKey)){
  const i=db.names.push('转向')-1,mouse='鼠标 / 移动'
  const mapping=analogOutput.defaultBinding(mouse)
  mapping.paths.xy.mode='angle'
  const demo=db.profiles[0]
  demo.name='转向体验'
  demo.bindings[i]={in:['RS'],out:[mouse]}
  demo.params[i+'|out|'+mouse]={analogOutput:mapping}
  save()
}
const profile=()=>padDefaults.view()||layers.effective()
const scene=$('#scene'), wheel=$('#wheel'), detail=$('#detail')
const escapeText=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('"','&quot;')

let mode='intro',current=0,family='鼠标'
const sides=['in','out']
function memory(i=current){return bindingHistory.ports(i)}
const active=()=>profile().bindings[current]??={in:[],out:[]}
const other=side=>side==='in'?'out':'in'
function paramKey(side,id,index=current){return index+'|'+side+'|'+id}
function isDigital(id){
  if(id.startsWith('group-')){
    const source=savedGroup(id)
    return source?.group.shape==='trigger'&&triggerIsButton(source.group,source.kind)
  }
  return digitalTrigger(id)||!axisSource(id)&&![...sticks,'触摸板','陀螺仪'].includes(id)&&!id.startsWith('part-')
}
function settingsFor(side,id,index=current){
  const key=paramKey(side,id,index)
  return bindingHistory.defaults(structuredClone(profile().params[key]||bindingHistory.initial(index,side,id)),side,id)
}
function rememberSettings(side,id,p,index=current){
  const key=paramKey(side,id,index)
  if(side==='out'&&!p.analogOutput){
    const output=analogOutput.defaultBinding(id)
    if(output)p={...p,analogOutput:output}
  }
  const domain=side==='in'&&!isDigital(id)&&axisDomain(id)
  if(domain)p={...p,axisBand:readBand(p,domain)}
  if(side==='in'&&behaviorLink)p=operationEditor.input(id,structuredClone(p),index)
  profile().params[key]=structuredClone(p)
  const row=profile().bindings[index]
  if(detail.open&&row?.auto?.[side]===id)delete row.auto
}
function portText(side,id,index=current,p=settingsFor(side,id,index)){
  if(touchModel.isPad(id))return partLabel(id)+' · '+touchModel.describe(side,p)
  if(side==='in'&&id===gyroId&&p.motion)return p.motion.mode==='姿态'&&Object.keys(p.motion.gestures||{}).length?gyroDescription(p.motion):partLabel(id)+' · '+gyroDescription(p.motion)
  if(side==='in'&&p.stickRanges?.length)return partLabel(id)+' · '+stickSummary(p.stickRanges)
  if(side==='in'&&!isDigital(id)&&p.axisBand)return partLabel(id)+' · '+axisBandText(p.axisBand)
  if(side==='out')return [partLabel(id),outputDescription(p)].filter(Boolean).join(' · ')
  return partLabel(id)+(side==='in'&&isDigital(id)?' · '+buttonDescription(p):'')
}
function bindingChip(side,id,overview=false){
  const bound=active()[side].includes(id)
  const attrs=overview?(bound?'data-end':'data-memory')+'="'+side+'" data-port="'+id+'"':'data-recall="'+id+'"'
  const name=escapeText(portText(side,id))
  const hint=bound?(overview?'查看控件':'解除当前绑定'):'绑定'
  const label=bound&&!overview&&side==='in'?axisViewLabel(id):''
  const reveal=label?'<button data-axis-view="'+id+'" title="切换布局显示，保留所有行为的绑定和参数">'+label+'</button>':''
  return '<span class="chip '+(bound?'mapped':'candidate')+'"><button '+attrs+' title="'+hint+'">'+name+'</button>'+reveal+
    '<button class="remove" data-remove="'+side+'" data-key="'+id+'" aria-label="管理 '+name+'" title="解除绑定或移除常用">×</button></span>'
}
function manageBinding(side,id){
  const bound=active()[side].includes(id)
  const dialog=document.createElement('dialog')
  dialog.id='removeBinding'
  dialog.innerHTML='<h3>'+escapeText(portText(side,id))+'　/　'+escapeText(db.names[current])+'</h3>'+
    '<p>移除常用会清除这条记录和保存的参数。其他配置的已有映射不受影响。</p>'+
    '<form method="dialog"><button value="cancel" autofocus>取消</button>'+
    (bound?'<button value="unbind">仅解除当前绑定</button>':'')+
    '<button value="forget">'+(bound?'解除并移除常用':'移除常用')+'</button></form>'
  document.body.append(dialog)
  dialog.onclose=async()=>{
    const choice=dialog.returnValue
    dialog.remove()
    if(choice==='forget'){
      if(behaviorLink){
        if(!memory()[side].includes(id)){
          if(bound)bind(side,id)
          return
        }
        const action=db.actionIds[current]
        if(!await behaviorLink.execute({op:'forget',action,side,port:id,layer:layers.id()}))return
        if(db.actionIds[current]!==action)return
        if(bound)bind(side,id)
        return
      }
      if(side==='out'&&db.libraryOutputs?.[db.actionIds[current]])
        db.libraryOutputs[db.actionIds[current]]=db.libraryOutputs[db.actionIds[current]].filter(k=>k!==id)
      const key=paramKey(side,id)
      if(db.history[current])db.history[current][side]=db.history[current][side].filter(k=>k!==id)
      delete db.history[current]?.settings?.[key]
      delete db.history[current]?.variants?.[side+'|'+id]
      delete db.history[current]?.layerSources?.[side+'|'+id]
      if(id===gyroId&&db.history[current])delete db.history[current].poses
      delete profile().params[key]
    }else if(choice!=='unbind')return
    if(bound)bind(side,id)
    else {save();render()}
  }
  dialog.showModal()
}
function bind(side,id,confirmed=false,chosen=false){
  if(side==='out'&&behaviorLink?.blocked(id)&&!active().out.includes(id)){
    layoutNotice('当前输出协议不支持 '+id)
    return
  }
  if(!chosen&&!detail.open&&!active()[side].includes(id)&&bindingHistory.choose(side,id))return
  const device=deviceLibrary.source()
  if(side==='in'&&device&&!device.ports.includes(parentAxis(id))&&!/^(group-|part-)/.test(id)&&!active().in.includes(id)){
    layoutNotice('当前手柄没有这个控件，可在配置库中适配')
    return
  }
  const set=active(),history=memory(),opposite=other(side)
  if(set[side].includes(id))set[side]=set[side].filter(v=>v!==id)
  else{
    if(side==='in'&&!ensureGroup(id))return
    if(side==='out'&&!keyDirections.prepare(id,confirmed))return
    if(touchModel.isPad(id)&&!touchModel.prepare(side,id,chosen)){
      const control=$('#equipment .control.touch')
      if(control&&!detail.open)inspect(control)
      return
    }
    let settings=settingsFor(side,id)
    if(side==='in'&&mode==='in'&&!chosen&&!detail.open){
      settings=operationEditor.directInput(id,settings,set.out)
      if(!settings)return
    }
    set[side].push(id)
    rememberSettings(side,id,settings)
    if(!behaviorLink&&!set[opposite].length&&history[opposite].length===1&&!set['cleared'+opposite]){
      const paired=history[opposite][0]
      if((opposite!=='in'||ensureGroup(paired))&&(!touchModel.isPad(paired)||touchModel.prepare(opposite,paired,true))){
        set[opposite]=[paired]
        rememberSettings(opposite,paired,settingsFor(opposite,paired))
      }
    }
  }
  delete set.auto?.[side]
  delete set.deferOut
  set['cleared'+side]=!set[side].length
  save()
  render()
}
function scale(){
  const ratio=Math.min(innerWidth/1400,innerHeight/850)
  const room=Math.max(0,Math.min(108,(innerHeight/ratio-850)/2))
  const css=document.body.style
  css.setProperty('--scale',ratio)
  css.setProperty('--head',Math.max(55/ratio-room,48-room*.62)+'px')
  css.setProperty('--spread',room+'px')
  css.setProperty('--padZoom',Math.min(1.56,1.41+room*.0018))
  css.setProperty('--dialZoom',Math.min(.84,.785+room*.0006))
}
onresize=scale
scale()
let switching
function changeMode(next){
  quickPair.suspend()
  deviceBar.closeMenu()
  clearTimeout(switching)
  const direct=next!==mode&&sides.includes(next)&&sides.includes(mode)
  const reduced=matchMedia('(prefers-reduced-motion: reduce)').matches
  const animate=!reduced&&mode!==next&&mode!=='intro'&&next!=='intro'
  scene.classList.toggle('direct',direct||reduced||mode==='intro')
  scene.classList.toggle('fold',animate&&!direct)
  scene.classList.remove('outgoing')
  if(!animate){
    showMode(next)
    scene.getBoundingClientRect()
    scene.classList.remove('direct')
    return
  }
  scene.classList.add('outgoing')
  for(const b of document.querySelectorAll('#views button'))b.ariaPressed=b.dataset.mode===next
  switching=setTimeout(()=>{
    scene.classList.add('placing')
    showMode(next)
    scene.getBoundingClientRect()
    scene.classList.remove('placing','outgoing')
    quickPair.resume()
    switching=setTimeout(()=>scene.classList.remove('fold','direct'),510)
  },125)
}
function showMode(next){
  clearBuild()

  mode=next
  scene.dataset.mode=mode
  $('#studio').inert=mode==='intro'
  $('#welcome').inert=mode!=='intro'
  render()
  quickPair.resume()
}
const result=$('#finishResult')
const mappingChip=installMappingChip($('#finish'),result,behaviorLink)
function render(){
  mappingChip.dismiss()
  actionsView.paint()
  quickPair.paint()
  tableImport.paintEntry()
  layerUI.paint()
  const empty=!actionsView.list().length
  scene.classList.toggle('emptyLayer',empty)
  if(empty){
    if(detail.open){drawStrip();actionManager.add(true)}
    return
  }
  if(detail.open){detail.refreshAction();return}
  deviceBar.paintProfile()
  drawGhost()
  for(const b of document.querySelectorAll('#views button'))b.ariaPressed=b.dataset.mode===mode
  if(mode==='intro')return
  const type=mode==='in'?'输入':family
  const state=active(), remembered=memory()
  function key(n,kind,pos){
    const id=mode==='in'?n:type+' / '+n
    const status=state[mode].includes(id)?'bound':remembered[mode].includes(id)?'known':''
    const style=pos?'left:'+pos[0]+'px;top:'+pos[1]+'px':''
    return '<button class="control '+kind+' '+status+'" style="'+style+'" data-id="'+id+'" title="'+n+'">'+escapeText(mode==='out'?layout().outputLabels?.[id]||n:n)+'</button>'
  }
  const panel=$('#equipment')
  panel.inert=mode==='both'
  if(mode!=='both'){
    // Binding and action changes must leave the device and live controls mounted.
    const inputStamp=()=>JSON.stringify([db.profile,inputKind(),deviceLibrary.page,deviceLibrary.source()?.signature,board(),parts()])
    const stamp=mode==='in'?inputStamp():type
    const rebuild=panel.dataset.type!==type||panel.dataset.stamp!==stamp
    const suggestions=[...new Set([...state[mode],...remembered[mode]])]

    if(rebuild){
      panel.dataset.type=type
      panel.dataset.stamp=stamp
      panel.innerHTML='<div class="devices deviceBar"></div><div class="object">'+(mode==='in'?inputBoard(key):device(type,key))+'</div><div class="bindingHints"><div class="recall"></div><div class="gesture"></div></div>'
      if(mode==='in'&&placeStickParts(panel.querySelector('.pad'))){
        panel.querySelector('.object').innerHTML=inputBoard(key)
        panel.dataset.stamp=inputStamp()
        save()
      }
    }
    refreshKeys(panel,mode)
    const update=(selector,markup)=>{
      const el=panel.querySelector(selector)
      if(el.innerHTML!==markup)el.innerHTML=markup
    }
    if(rebuild)deviceBar.mount(panel.querySelector('.devices'))
    padDefaults.paint(panel)
    panel.classList.toggle('has-map',state[mode].length>0)
    update('.recall',suggestions.length?'<b>常用</b><div>'+suggestions.map(id=>bindingChip(mode,id)).join('')+'</div>':'')
    update('.gesture',behaviorLink?.hint()||'<span>'+mouseHint()+'</span>')
    if(mode==='in')paintBuild()
  }

  for(const side of sides)focusSide(side)
  keyDirections.mount(panel)
  prepareControls()
  drawWheel()
}
installWheel()
function spin(n){
  actionsView.move(n)
}
scene.onclick=e=>{
  const b=e.target.closest('button')
  if(!b)return
  const d=b.dataset
  if(d.padDefaults)return padDefaults.toggle(d.padDefaults)
  if(d.resolve!=null){behaviorLink.choose();return}
  if(b.id==='start'){$('#equipment').dataset.type='';changeMode('in')}
  if(b.id==='logo')changeMode('intro')
  if(d.mode)changeMode(d.mode)
  if(b.id==='actionTitle'||d.action!=null&&+d.action===current)return editAction(b)
  if(d.action!=null){
    actionsView.go(+d.action)
  }
  if(d.family&&families.includes(d.family)){
    family=d.family
    if(families.indexOf(family)>=2)db.lastViewedPad=family
    render()
  }
  if(d.end&&d.port&&b.classList.contains('known')){
    bind(d.end,d.chordOwner||d.port)
    return
  }
  if(d.end&&d.port&&b.closest('.ports')&&active()[d.end].length>1){
    if(previewPort[d.end]?.id===d.port)delete previewPort[d.end]
    else previewPort[d.end]={action:current,id:d.port,profile:db.profile}
    focusSide(d.end)
    if(d.end==='in')prepareControls()
    return
  }
  if(d.end){
    if(d.end==='in'&&d.port){
      if(!activeInput&&!deviceLibrary.offline())layout().device=kindForPort(d.port)
      const packIndex=pendingPacks().findIndex(g=>g.id===d.port||g.members.includes(d.port))
      if(packIndex>=0)board().page=Math.floor(packIndex/5)
    }
    if(d.end==='out'&&d.port)family=d.port.split(' / ')[0];changeMode(d.end)}
  if(d.axisView){showAxisPort(d.axisView);return}
  if(d.remove){manageBinding(d.remove,d.key);return}
  if(d.id&&e.detail===0&&!keyDirections.shortcut(d.id))bind(mode,d.id)
  if(d.memory||d.recall){
    const side=d.memory||mode,id=d.recall||d.port
    if(d.recall&&side==='out')family=id.split(' / ')[0]
    if(active()[side].includes(id)||!bindingHistory.choose(side,id,true))bind(side,id,false,true)
  }
  if(b.id==='add'||b.closest('.layerBlank'))nameEntry(true)
  if(b.id==='library'||b.id==='settings')showOverlay(b.id)

}
function nameEntry(action,target=null){
  if(action)return actionManager.add()
  const dialog=$('#nameDialog'),input=$('#newName'),extra=dialog.querySelector('.aliasFields')
  extra.hidden=true
  const group=target?deviceLibrary.variants(target):[]
  dialog.querySelector('label').textContent=target?(group.length>1?'配置改名 · 全部手柄版本':'配置改名'):'新建配置'
  dialog.querySelector('form button').textContent=target?'保存':'创建'
  input.maxLength=target?Math.max(16,target.name.length):16
  input.placeholder='配置名称'
  input.setCustomValidity('')
  input.value=target?.name||''
  input.oninput=()=>input.setCustomValidity('')
  $('form').onsubmit=e=>{
    e.preventDefault()
    const name=input.value.trim()
    if(!name||db.profiles.some(p=>!group.includes(p)&&p.name.toLowerCase()===name.toLowerCase())){
      input.setCustomValidity('请填写不重复的名称');input.reportValidity();return
    }
    dialog.close()
    if(target){if(target.name!==name)return profileLibrary.rename(target,name);return}
    deviceLibrary.select(db.profiles.push(deviceLibrary.create(blank(name)))-1)
    if(overlay.open)paintLibrary()
  }
  $('form button[type=button]').onclick=()=>dialog.close()
  dialog.showModal()
  input.focus();input.select()
}
function inspect(b,cluster=null){
  const id=b.dataset.id
  const touch=b.matches('.touch')
  const gyro=mode==='in'&&id==='陀螺仪'
  const digital=mode==='in'&&isDigital(id)
  const analog=mode==='in'&&!digital&&b.matches('.rail,.travel')
  const stick=mode==='in'&&b.matches('.stick')
  const channel=mode==='out'&&!cluster&&analogOutput.kind(b)
  const port=mode==='out'&&(channel||isOutputKey(b))
  const focusedKey=digital||analog||stick||port||touch
  let p
  const object=b.closest('.object')
  const frame=object.getBoundingClientRect()
  const rocker=(digital||port)&&focusRocker(b)
  // L3/R3 are hit zones on a stick. Keep the switch as the binding target
  // but frame, animate and test the same mechanism as the movement axis.
  const body=b.stickBody||b
  const mouseCap=port&&b.closest('.optical')
  const rect=cluster?cluster.bounds():(rocker||body).getBoundingClientRect()
  const unit=frame.width/object.offsetWidth
  const x=(rect.left+rect.width/2-frame.left-frame.width/2)/unit
  const y=(rect.top+rect.height/2-frame.top-frame.height/2)/unit
  const rigScale=Math.min(innerWidth/1680,innerHeight/960)
  const zoom=cluster?Math.min(3.2,350*rigScale/rect.width,208*rigScale/rect.height):stick?(b.matches('.gimbal')?209:149)*rigScale/rect.height:rocker?217*unit/rect.width:mouseCap?(b.matches('.mouse3,.mouse4')?164:232)*rigScale/rect.height:Math.min(6,244*unit/rect.width,184*unit/rect.height)
  const tx=(innerWidth/2-frame.left-frame.width/2)/unit-zoom*x
  const ty=(innerHeight/2-frame.top-frame.height/2)/unit-zoom*y
  const name=escapeText(partLabel(id))
  if(!cluster)padDefaults.inspect(mode,id)
  if(touch)touchFocus.setup(b)
  else if(gyro){detail.setAttribute('aria-label',partLabel(id));setupGyroFocus(b)}
  else if(digital) setupButtonFocus(b)
  else if(analog) setupAxisFocus(b)
  else if(stick)setupStickFocus(b)
  else if(cluster)keyDirections.setup(cluster)
  else if(channel)analogOutput.setup(b,channel)
  else if(port) setupPortFocus(b)
  else detail.innerHTML='<article><small>'+escapeText(db.names[current])+' / '+(mode==='in'?'输入':'输出')+'</small><h2>'+name+'</h2><label>触发阈值 <output></output><input type="range" min="0" max="99"></label><label>响应倍率 <output></output><input type="range" min="10" max="200"></label><button id="bind">'+(active()[mode].includes(id)?'解除绑定':'绑定到「'+escapeText(db.names[current])+'」')+'</button></article><div class="magnify"><button id="press" aria-label="按住试压"></button><span>按住试压</span><button id="back">返回　Esc</button></div><article class="glass">响应预览<canvas width="300" height="200"></canvas><small>模拟输入 → 输出</small></article>'
  detail.insertAdjacentHTML('beforeend','<div id="strip"><span class="fiScopeNav" hidden></span><div></div><button id="newAction">＋ 添加行为</button></div>')
  const binary=!focusedKey&&b.matches('.binary,.shoulder.digital')
  if(binary&&!digital){
    detail.querySelectorAll('article > label').forEach(el=>el.remove())
    $('#detail h2').insertAdjacentHTML('afterend','<p>数字按键 · 松开 0 / 按下 1</p>')
    $('#detail .glass small').textContent='按键状态'
    $('#press').setAttribute('aria-label','按住测试')
  }
  detail.showModal()
  layerUI.attach()
  actionsView.paint()
  const press=$('#press')
  if(body.pressButton)press.classList.add('stickHit')
  if(b.pressButton)press.classList.add('movement')
  const group=b.dataset.pack||partialCluster(id)?null:groupFor(id)
  const splitId=group&&!board().open.includes(group)?group:null
  detail.oncontextmenu=e=>{
    e.preventDefault()
    if(mode!=='in'||!splitId||closing)return
    // The right-click that opens a detail can also dispatch contextmenu
    // to the newly opened dialog before the camera has arrived.
    if(cameras[0].playState!=='finished'||(focusedKey&&e.target!==press))return
    const menu=$('#splitMenu')
    menu.hidden=!menu.hidden
    if(!menu.hidden)menu.focus()
  }
  if(mode==='in'&&splitId){
    const label={face:'面键',dpad:'十字键',LS:'左摇杆',RS:'右摇杆'}[splitId]||'组合控件'
    const menu=document.createElement('button')
    menu.id='splitMenu'
    menu.textContent='拆分'+label
    menu.hidden=true
    menu.onclick=()=>{menu.hidden=true;exit('split')}
    const host=focusedKey?detail.querySelector('.gyroDesk'):detail.querySelector('.magnify')
    host.append(menu)
    detail.onpointerdown=e=>{
      if(e.button===0&&e.target!==menu)menu.hidden=true
    }
  }else detail.onpointerdown=null
  press.style.width=(rect.width*zoom)+'px'
  press.style.height=(rect.height*zoom)+'px'
  const timing={duration:matchMedia('(prefers-reduced-motion: reduce)').matches?1:gyro?540:860,fill:'both'}
  // The lettering and device have different layout origins. Give them a
  // shared pivot in scene units, including the output device's offset.
  const plane=$('#ghostPlane'),bounds=plane.getBoundingClientRect()
  plane.style.transformOrigin=((frame.left+frame.width/2-bounds.left)/unit)+'px '+((frame.top+frame.height/2-bounds.top)/unit)+'px'
  scene.classList.add('focusing')
  body.classList.add('focused')
  if(cluster)for(const cap of cluster.caps)cap.classList.add('focused')
  if(b.stickBody)body.classList.add('clickFocus')
  if(mouseCap)b.classList.add('mouseFocus')
  const viewFrames=[
    {transform:'translate(0,0) scale(1)',easing:'cubic-bezier(.36,.02,.16,1)'},
    {transform:'translate('+tx+'px,'+ty+'px) scale('+zoom+')',offset:.84},
    {transform:'translate('+tx+'px,'+ty+'px) scale('+zoom+')'}
  ]
  // The IMU rack appears as soon as it is rendered. End its pan at the
  // same point as the zoom, leaving the other inspectors' timing alone.
  if(gyro)scene.style.setProperty('--imu-pan',timing.duration*viewFrames[1].offset+'ms')
  const cameras=[object,plane].map(target=>target.animate(viewFrames,timing))
  const instrument=mouseCap||body.matches(".stick,.gyro,.touch,.rail")
  // Pad keys retain their shared CSS depth, including while held for testing.
  const resting={transform:'none',offset:.68,easing:'ease-in-out'}
  const lifted={transform:instrument?'none':'perspective(280px) rotateX(19deg)'}
  if(!mouseCap&&!b.closest('.pad')){
    resting.boxShadow=getComputedStyle(b).boxShadow
    lifted.boxShadow='inset 0 2px 0 #ffffff88,0 4px var(--ink), 2px 6px var(--ink)'
  }
  const animations=mouseCap||cluster?cameras:[...cameras,body.animate([resting,lifted],timing)]
  function clearFocus(){
    for(const animation of animations)animation.cancel()
    plane.style.removeProperty('transform-origin')
    if(gyro)scene.style.removeProperty('--imu-pan')
    if(rocker)releaseRocker(b)
    body.classList.remove('focused','clickFocus','mouseFocus')
    if(cluster)for(const cap of cluster.caps)cap.classList.remove('focused','live')
    b.classList.remove('pressing')
    scene.classList.remove('focusing')
    padDefaults.leave()
    detail.close()
  }
  let closing=false
  function exit(commit=false){
    if(closing)return
    closing=true
    if(commit==='split'){
      separate(splitId,()=>{
        clearFocus()
        toggleGroup(group)
      },b)
      return
    }
    detail.classList.add('leaving')
    const saved=Promise.resolve(gyro?detail.flushGyro():true).then(ok=>ok&&padDefaults.pending())
    if(focusedKey||gyro)scene.classList.add('returning')
    for(const animation of animations){
      animation.reverse()
      animation.updatePlaybackRate(-1.45)
    }
    Promise.all([cameras[0].finished,saved]).then(([,ok])=>{
      if(!ok){
        closing=false
        detail.classList.remove('leaving')
        scene.classList.remove('returning')
        for(const animation of animations)animation.reverse()
        mappingChip.notice('参数尚未保存，请检查绑定后重试')
        return
      }
      clearFocus()
      window.scrollTo(0,0)
      detail.classList.remove('leaving')
      if(commit)bind(mode,id)
      else render()
    })
  }
  detail.oncancel=e=>{e.preventDefault();const menu=$('#splitMenu');if(menu&&!menu.hidden)menu.hidden=true;else exit()}
  if(gyro){
    connectGyro(b,press,exit)
    return
  }
  if(focusedKey){
    // The pad scales with window aspect ratio. Keep the same socket centered
    // when the user maximizes or restores an already open detail.
    const initialScale=+getComputedStyle(b).getPropertyValue('--padZoom')
    const fitKey=camera=>{
      if(closing||!mouseCap&&!b.closest('.pad.editable:not(.hid)'))return
      const k=mouseCap?camera/rigScale*unit/(scene.getBoundingClientRect().width/scene.offsetWidth)
        :initialScale/Number(getComputedStyle(b).getPropertyValue('--padZoom'))
      const frames=cameras[0].effect.getKeyframes()
      for(const key of frames.slice(1))key.transform='translate('+tx+'px,'+ty+'px) scale('+zoom*k+')'
      for(const camera of cameras)camera.effect.setKeyframes(frames)
    }
    if(touch)touchFocus.connect(b,press,exit,fitKey)
    else if(analog)connectAxisFocus(b,press,exit,fitKey)
    else if(stick)connectStickFocus(b,press,exit,fitKey)
    else if(cluster)keyDirections.connect(cluster,press,exit)
    else if(channel)analogOutput.connect(b,channel,press,exit,fitKey)
    else if(port)connectPortFocus(b,press,exit,fitKey)
    else connectButtonFocus(b,press,exit,fitKey)
    return
  }
  const resize=()=>exit()
  window.addEventListener('resize',resize,{once:true})
  detail.onclose=()=>window.removeEventListener('resize',resize)
  function draw(){
    const c=$('#detail canvas').getContext('2d')
    const response=getComputedStyle(detail).getPropertyValue('--signal').trim()
    c.clearRect(0,0,300,200)
    c.fillStyle='#736f91';c.font='10px monospace'
    for(let x=0;x<=300;x+=15)for(let y=0;y<=200;y+=15)c.fillText('+',x,y)
    if(binary){
      const pressed=b.classList.contains('pressing')
      c.fillStyle=pressed?response:'#e4e1ee'
      c.font='bold 52px Consolas, monospace'
      c.fillText(pressed?'1':'0',135,94)
      for(let i=0;i<2;i++){
        const x=40+120*i
        if(i===Number(pressed))c.fillRect(x,128,100,12)
        else {c.strokeStyle='#736f91';c.strokeRect(x,128,100,12)}
      }
      return
    }
    c.beginPath()
    for(let i=0;i<=100;i++)c.lineTo(i*3,196-192*Math.max(0,Math.min(1,(i-p.threshold)/(100-p.threshold)*p.gain/100)))
    c.strokeStyle=response;c.lineWidth=3;c.stroke()
  }
  detail.refreshAction=()=>{
    p=settingsFor(mode,id)
    const bound=active()[mode].includes(id)
    detail.setAttribute('aria-label',(mode==='in'?'输入':'输出')+' · '+partLabel(id))
    $('#bind').setAttribute('aria-pressed',String(bound))
    $('#bind').textContent=(bound?'解除绑定':'绑定到')+'「'+db.names[current]+'」'
    b.classList.toggle('bound',bound)
    b.classList.toggle('known',!bound&&memory()[mode].includes(id))
    if(binary)draw()
    else for(const [i,k] of ['threshold','gain'].entries()){
      const input=detail.querySelectorAll('article > label input')[i]
      input.value=p[k]
      const refresh=()=>{input.previousElementSibling.textContent=i?(p[k]/100).toFixed(2)+'×':p[k]+'%';draw()}
      input.oninput=()=>{p[k]=+input.value;rememberSettings(mode,id,p);refresh();save()}
      refresh()
    }
    drawStrip()
  }
  detail.refreshAction()
  setupStrip()
  press.onlostpointercapture=()=>{
    b.classList.remove("pressing","wheel-active")
    if(b.dataset.manual){b.classList.remove("live");delete b.dataset.manual}
    if(binary)draw()
  }
  press.onpointerdown=e=>{
    b.classList.add("pressing")
    if(b.matches(wheelKey))b.classList.add('wheel-active')
    if(mode==='in'){b.dataset.manual='1';b.classList.add('live')}
    press.setPointerCapture(e.pointerId)
    if(binary){draw();return}
    const context=$('#detail canvas').getContext('2d')
    const started=performance.now()
    function sample(t){
      draw()
      if(!press.hasPointerCapture(e.pointerId))return
      const x=Math.min(1,(t-started)/900)
      const y=Math.max(0,Math.min(1,(100*x-p.threshold)/(100-p.threshold)*p.gain/100))
      context.fillStyle=getComputedStyle(document.body).getPropertyValue('--signal')
      context.font='bold 15px monospace';context.fillText('@',290*x,198-188*y)
      requestAnimationFrame(sample)
    }
    requestAnimationFrame(sample)
  }
  if(b.matches('.rail,.gimbal'))probeAxis(b,press,draw,()=>p)
  else if(instrument)probe(b,press)
  if(b.matches('.travel')){
    const paintTravel=value=>{
      setTravel(b,value)
      pose(b,0,0,value>0)
      draw()
      if(!value)return
      const context=$('#detail canvas').getContext('2d')
      const y=Math.max(0,Math.min(1,(100*value-p.threshold)/(100-p.threshold)*p.gain/100))
      context.fillStyle=getComputedStyle(document.body).getPropertyValue('--housing')
      context.fillRect(292*value,192-192*y,8,8)
    }
    press.onpointermove=e=>{
      if(!press.hasPointerCapture(e.pointerId))return
      const box=press.getBoundingClientRect()
      paintTravel(Math.max(0,Math.min(1,(e.clientY-box.top)/box.height)))
    }
    press.onpointerdown=e=>{
      b.dataset.manual='1'
      press.setPointerCapture(e.pointerId)
      press.onpointermove(e)
    }
    press.onlostpointercapture=()=>{delete b.dataset.manual;paintTravel(0)}
  }
  $('.magnify span').textContent=focusType(b)
  for(const event of ['onpointerdown','onpointermove']){
    const handler=press[event]
    if(handler)press[event]=e=>{if(e.buttons&1)handler(e)}
  }
  $('#bind').onclick=()=>exit(true)
  $('#back').onclick=()=>exit()
}
document.onkeydown=e=>{
  if(document.querySelector(".inlineName,dialog.fiLayers[open]"))return
  if(separating||document.querySelector('dialog.studioDialog[open]'))return
  if(detail.open&&!$('#nameDialog').open&&e.key.startsWith('Arrow')&&!e.target.matches('input')){e.preventDefault();spin(['ArrowUp','ArrowLeft'].includes(e.key)?-1:1);return}
  if(document.querySelector('dialog[open]')||e.target.matches('select'))return
  if(mode!=='intro'&&e.key.startsWith('Arrow')){e.preventDefault();spin(['ArrowUp','ArrowLeft'].includes(e.key)?-1:1)}
  if(e.key==='Escape')changeMode('intro')
}
deviceLibrary.attach(null)
deviceBar.refreshPads()
sourceSession.start()
db.palette='berry'
changeMode('intro')
if(behaviorLink)save()
