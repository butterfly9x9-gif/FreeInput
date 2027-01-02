// One pointer layer for the scene, modal dialogs and the scaled gyro instrument.
// The renderer knows nothing about mappings or the instrument's parameters.
function pointerHint(selector,resolve,blocked){
  const tip=document.createElement('div')
  tip.id='bindingHint'
  tip.setAttribute('role','tooltip')
  tip.popover='manual'
  document.body.append(tip)
  let target,timer,nativeTitle,custom,x,y
  function close(){
    clearTimeout(timer)
    watch.disconnect()
    if(target&&nativeTitle&&target.getAttribute('title')==='')target.setAttribute('title',nativeTitle)
    target=null
    if(tip.matches(':popover-open'))tip.hidePopover()
  }
  function place(){
    const w=tip.offsetWidth,h=tip.offsetHeight
    const left=x+14+w<=innerWidth-6?x+14:x-w-12
    const top=y+20+h<=innerHeight-6?y+20:y-h-12
    tip.style.left=Math.max(6,Math.min(left,innerWidth-w-6))+'px'
    tip.style.top=Math.max(6,Math.min(top,innerHeight-h-6))+'px'
  }
  // A live readout can change its title while the mouse stands still.
  // Mask only the current owner, retaining the latest caption on leave.
  function maskTitle(){
    watch.disconnect()
    nativeTitle=target.getAttribute('title')
    if(nativeTitle)target.setAttribute('title','')
    watch.observe(target,{attributes:true,attributeFilter:['title','aria-description']})
  }
  function caption(){
    return custom?.text||target.getAttribute('aria-description')||nativeTitle
  }
  function paint(){
    if(!target?.isConnected||!target.matches(':hover'))return close()
    const text=caption()
    if(!text)return close()
    if(tip.matches(':popover-open')&&tip.textContent===text)return
    tip.textContent=text
    if(!tip.matches(':popover-open'))tip.showPopover()
    place()
  }
  const watch=new MutationObserver(changes=>{
    if(changes.some(c=>c.attributeName==='title'))maskTitle()
    if(tip.matches(':popover-open'))paint()
  })
  function move(e){
    if(e.pointerType==='touch'||e.buttons||e.shiftKey||blocked())return close()
    const el=e.target.closest(selector)
    if(!el)return close()
    const frame=el.ownerDocument.defaultView.frameElement
    x=e.clientX;y=e.clientY
    if(frame){
      const r=frame.getBoundingClientRect()
      x=r.left+x*r.width/frame.offsetWidth
      y=r.top+y*r.height/frame.offsetHeight
    }
    if(el===target){
      if(tip.matches(':popover-open'))place()
      return
    }
    close()
    target=el
    custom=resolve(el)
    maskTitle()
    if(!caption())return close()
    timer=setTimeout(paint,custom?.delay??175)
  }
  function attach(doc){
    if(!doc)return
    doc.addEventListener('pointerover',move,true)
    doc.addEventListener('pointermove',move,true)
    doc.addEventListener('pointerout',e=>{
      if(target&&!target.contains(e.relatedTarget))close()
    },true)
    for(const event of ['pointerdown','pointercancel','wheel','scroll','keydown','close'])
      doc.addEventListener(event,close,{capture:true,passive:true})
    doc.defaultView.addEventListener('blur',close)
    doc.defaultView.addEventListener('pagehide',close)
  }
  attach(document)
  window.addEventListener('resize',close)
  return {close,attach}
}

const bindingHint=(()=>{
  function summary(side,id){
    const p=settingsFor(side,id)
    if(side==='in'&&id===gyroId){
      const m=p.motion
      if(m?.mode==='姿态'){
        const list=Object.entries(m.gestures||{})
        if(list.length===1){
          const [k,g]=list[0]
          return poseNames[k]+' '+g.threshold+'° · '+(g.hold?'保持':'点按')
        }
      }
      return gyroDescription(m)||'简单'
    }
    if(side==='in'&&isDigital(id))return buttonDescription(p)
    const domain=side==='in'&&axisDomain(id)
    if(domain)return axisBandText(readBand(p,domain))
    if(side==='in'&&p.stickRanges?.length){
      const specs=p.stickRanges
      if(specs.length>2)return stickSummary(specs)
      return specs.map(s=>stickSummary([s])+' '+axisBandText([s.lo,s.hi])).join('、')
    }
    if(side==='in'&&stickLayout(id)){
      const shape=stickShapeFor(p)
      if(!shape.on)return '整体 · 起点 0%'
      if(shape.form&&shape.form!=='圆形')return '整体 · '+shape.form
      return '整体 · 起点 '+(shape.dead?.[0]??p.threshold)+'%'
    }
    if(side==='in'&&id==='触摸板'){
      return touchModel.describe(side,p)
    }
    return portText(side,id)
  }
  const control='#scene button:is([data-id],[data-port],[data-recall])'
  function binding(b){
    if(b.ownerDocument!==document||!b.matches(control))return
    const d=b.dataset,side=d.end||d.memory||mode,id=d.id||d.port||d.recall
    if(side==='out'&&d.id&&document.querySelector('.directionBar.editing'))return
    const pair=d.id&&padDefaults.hint(side,id)
    if(pair)return {text:pair,delay:165}
    const stickZone=d.id&&b.matches('.stick,.stickPress')
    const record=memory()[side].includes(id)
    if(!stickZone&&!d.chordOwner&&!record)return
    const bound=active()[side].includes(id)
    let verb=bound?'解除':'绑定'
    if(d.end&&bound)verb=d.port&&b.closest('.ports')&&active()[side].length>1?'聚焦':'查看'
    else if(d.id&&mouseRoles()[0]!=='bind')verb=mouseRoles()[0]==='edit'?'控件设置':'调参'
    const zone=stickZone?b.getAttribute('aria-label'):''
    const extra=record?(side==='in'?summary(side,id):outputDescription(settingsFor(side,id))):''
    const description=side==='out'&&keyDirections.isGroup(id)?keyDirections.description(id):zone?zone+(extra&&extra!=='按下'?' · '+extra:''):summary(side,id)
    const linked=side==='out'&&d.chordOwner
    const options=record&&!bound?bindingHistory.records(current,side,id):[]
    const direct=d.id&&options.length>1&&bindingHistory.preferred(options).length===1
    const text=direct?'左键'+verb+' · '+(layers.current()?.name||'基础层')+' · '+description+'\n点击「常用」中的控件可选其他方案':
      options.length>1?partLabel(id)+' · '+options.length+' 种绑定，点击选择':linked?(d.end?'方向组合':b.classList.contains('bound')?'已绑定组合':'常用组合')+' · '+keyDirections.description(linked):
      d.chordOwner?'组合键 · '+portText(side,d.chordOwner):'左键'+verb+' · '+description
    return {text,delay:stickZone?70:175}
  }
  return pointerHint('[aria-description],[title]:not(iframe),'+control,binding,()=>drag||targetSlot)
})()
