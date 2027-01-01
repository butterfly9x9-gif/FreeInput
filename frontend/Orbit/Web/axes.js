// The raw channel stays intact when a trigger is displayed as a button.
function triggerIsButton(group,kind){
  const source=group.members[0]
  return !!source&&(!axisSource(source)||(group.asButton??digitalTrigger(source,kind)))
}
// Four physical seats describe the reach of a combined control. Older
// two-slot layouts retain their original channel order and binding IDs.
function axisSeats(g){
  return g.shape==='axis'||g.shape==='stick'
}
function axisLine(g){
  if(!axisSeats(g))return ''
  const [up,left,right,down]=g.members
  const x=left||right,y=up||down
  return x&&!y?'X':y&&!x?'Y':''
}
// Stable child IDs keep the two directions independently bindable, including
// when one side belongs to a trigger and the other to a different group.
function axisSign(id){
  if(!id||!['−','+'].includes(id.at(-1)))return 0
  const root=id.slice(0,-1)
  if(!hidAxes.includes(root)&&!axes.slice(2).includes(root))return 0
  return id.endsWith('+')?1:-1
}
const parentAxis=id=>axisSign(id)?id.slice(0,-1):id
const axisChildren=id=>[id+'−',id+'+']
// The board has one persistent presentation per device. A behavior close-up
// may need a different projection, but must never write to the board.
function axisPresentation(state,ports){
  const open=new Set(state.open),halves=new Set(state.halves)
  // The focused binding wins if several forms of the same control coexist.
  for(const id of [...ports].reverse()){
    if(sticks.includes(id)){open.delete(id);continue}
    const root=parentAxis(id)
    if(axes.slice(2).includes(root))open.add(groupFor(root))
    else if(!hidAxes.includes(root))continue
    if(axisSign(id))halves.add(root)
    else halves.delete(root)
  }
  return {...state,open:[...open],halves:[...halves]}
}
function axisViewLabel(id){
  const state=board(),device=deviceLibrary.source(),root=parentAxis(id)
  if(device&&!device.ports.includes(root))return ''
  const stick=groupFor(root)
  if(sticks.includes(id))return state.open.includes(id)&&!partialCluster(id)?'显示摇杆':''
  if(!axisSource(id)||triggerIds.includes(root)||hidAxes.includes(root)!==(inputKind()==='通用 HID'))return ''
  if(packs().some(g=>g.members.some(k=>parentAxis(k)===root)))return ''
  if(!!state.halves?.includes(root)!==!!axisSign(id))return axisSign(id)?'显示单向轴':'显示双向轴'
  return stick&&!state.open.includes(stick)?'显示分轴':''
}
function showAxisPort(id){
  if(!axisViewLabel(id))return
  clearBuild()
  deviceLibrary.showAxis(id)
  const state=board(),view=axisPresentation(state,[id])
  state.open=view.open
  state.halves=view.halves
  rebuildBoard()
}
function enableHalves(id,state){
  if(!state.halves?.includes(id))(state.halves??=[]).push(id)
  state.single=state.single?.filter(k=>k!==id)
  const group=groupFor(id)
  if(group&&!state.open.includes(group))state.open.push(group)
}
// The two 62px rails normally flank the former centre. Find a nearby free
// pair, including stacked positions on a densely populated stick.
function arrangeHalves(id,anchor,other=null){
  const pad=anchor.closest('.pad'),rect=pad.getBoundingClientRect(),scale=rect.width/600
  const s=board(),group=groupFor(id),cap=stickSwitch[group]
  // The stick switch can be placed after its rails, unless manually moved.
  const movable=b=>cap&&b.dataset.id===cap&&!b.dataset.pack&&!s.offsets[cap]
  const taken=[...pad.querySelectorAll('.control,.vacant')].filter(b=>b!==anchor&&b!==other&&b.offsetWidth&&!movable(b)).map(b=>{
    const box=b.getBoundingClientRect()
    return [b.offsetLeft,b.offsetTop,box.width/scale/2+33,box.height/scale/2+(b.matches('.direction')?20:16)]
  })
  const x=other?(anchor.offsetLeft+other.offsetLeft)/2:anchor.offsetLeft,y=anchor.offsetTop
  const free=([a,b])=>a>=32&&a<=568&&b>=16&&b<=340&&
    taken.every(([cx,cy,w,h])=>Math.abs(cx-a)>=w||Math.abs(cy-b)>=h)
  let best=Infinity,pair
  const preferStack=hidAxes.includes(id)
  for(const [dx,dy,penalty] of [[34,0,preferStack?1800:0],[0,18,preferStack?0:250]]){
    for(let j=-156;j<=156;j+=6)for(let i=-156;i<=156;i+=6){
      const outsideGrip=Math.abs(x+i-300)<163+dx
      const edge=y<=237&&((outsideGrip&&y+j+dy>237)||y+j+dy>279)?32000:0
      const cost=i*i+j*j+penalty+edge
      if(cost>=best)continue
      const points=[[x+i-dx,y+j-dy],[x+i+dx,y+j+dy]]
      if(points.every(free)){best=cost;pair=points}
    }
  }
  if(!pair)return false
  const origin=(!other&&s.offsets[id])||s.offsets[group]||[0,0]
  axisChildren(id).forEach((k,i)=>{
    s.offsets[k]=[pair[i][0]-x+origin[0],pair[i][1]-y+origin[1]]
    if(other){
      const el=i?other:anchor
      el.style.left=pair[i][0]+'px'
      el.style.top=pair[i][1]+'px'
    }
  })
  return true
}
function splitAxis(id,b){
  clearBuild()
  if(!arrangeHalves(id,b))return layoutNotice('附近没有两根单向轴的空位，请先移动这根轴')
  enableHalves(id,board())
  rebuildBoard()
  for(const k of axisChildren(id))popKey(equipment.querySelector('[data-id="'+k+'"]'))
}
function restoreAxis(id){
  const s=board(),root=parentAxis(id)
  if(packs().some(g=>g.members.some(k=>parentAxis(k)===root))){
    clearBuild()
    return layoutNotice('请先从组合移出这根轴的两个方向')
  }
  s.halves=s.halves.filter(k=>k!==root)
  for(const child of axisChildren(root)){
    delete s.offsets[child]
    delete s.labels[child]
  }
  clearBuild()
  rebuildBoard()
}
function isSingleSource(id,kind=inputKind()){
  return !!axisSign(id)||triggerIds.includes(id)||board(kind).single?.includes(id)
}
function groupRole(g,kind){
  if(g.shape==='trigger')return 'composite '+shoulderRole(0,triggerIsButton(g,kind))
  const line=axisLine(g)
  if(line)return 'composite rail'+(line==='Y'?' alongY':'')
  if(axisSeats(g)||g.shape==='pair')return 'composite stick gimbal'
  return 'rail composite'
}

// Positive Y follows the device coordinates, down the screen.
// Signs belong to the occupied seats, not to the device or its label.
function axisRange(g,id,kind){
  if(!g&&axisSign(id)<0)return [-1,0,0,0]
  if(!g)return isSingleSource(id,kind)?[0,1,0,0]:[-1,1,0,0]
  const [a,b,c,d]=g.members
  const neg=k=>k&&!isSingleSource(k,kind)?-1:0
  if(g.shape==='pair')return [neg(a),+!!a,neg(b),+!!b]
  if(axisSeats(g))return [b?-1:0,+!!c,a?-1:0,+!!d]
  return [a?-1:0,+!!b,0,0]
}
function limitAxes(range,x,y){
  const [left,right,up,down]=range
  x=Math.max(left,Math.min(right,x))
  y=Math.max(up,Math.min(down,y))
  const length=Math.max(1,Math.hypot(x,y))
  return [x/length,y/length]
}
function initInstrument(el){
  const id=el.dataset.id||el.dataset.port
  const entry=el.classList.contains('composite')?savedGroup(id):null
  const g=entry?.group
  el.axisRange=axisRange(g,id,entry?.kind||el.dataset.axisKind||inputKind())
  const [l,r,u,d]=el.axisRange
  if(el.matches('.rail')){
    const label=document.createElement('span')
    label.textContent=el.textContent
    el.replaceChildren(label)
    el.insertAdjacentHTML('beforeend','<i class="track"><i class="thumb"></i></i>')
    const [start,end]=el.matches('.alongY')?[u,d]:[l,r]
    const home=start&&!end?100:!start&&end?0:50
    el.classList.toggle('bidirectional',start<0&&end>0)
    el.railHome=home
    el.style.setProperty('--home',home+'%')
    el.classList.toggle('emptyLine',!start&&!end)
    return
  }

  // Keep the pivot and outside radius identical to the physical stick.
  // Shade the blocked arc behind the cap. The open arc retains the socket colour.
  const count=(r-l)*(d-u)
  el.dataset.sectors=count
  el.gate={x:40,y:40,radius:36}
  const group=document.createElementNS('http://www.w3.org/2000/svg','svg')
  group.setAttribute('viewBox','0 0 80 80')
  group.setAttribute('aria-hidden','true')
  const valid=[r&&d,l&&d,l&&u,r&&u]
  const firstBlocked=valid.findIndex((v,i)=>!v&&valid[(i+3)%4])
  const blockedArc=radius=>count===1
    ? 'M'+radius+' 0A'+radius+' '+radius+' 0 1 1 0 -'+radius
    : 'M'+radius+' 0A'+radius+' '+radius+' 0 0 1 -'+radius+' 0'
  // Five evenly spaced dashes per quadrant with equal clearance at both ends.
  const mask=firstBlocked<0?'':'<g transform="rotate('+90*firstBlocked+')">'+
    '<path d="'+blockedArc(35)+'L0 0Z" fill="var(--gate-light)" fill-opacity=".8"/>'+
    '<path d="'+blockedArc(31.5)+'" stroke="var(--ink)" stroke-opacity=".56" stroke-width="1.8" '+
    'pathLength="'+50*(4-count)+'" stroke-dasharray="5 5" stroke-dashoffset="-2.5"/></g>'
  group.innerHTML='<g transform="translate(40 40)" fill="none" stroke-width="2">'+
    '<circle r="36" fill="var(--socket)" stroke="var(--ink)"/>'+
    '<circle r="32" stroke="var(--housing)" stroke-width="2.5"/>'+
    '<path d="M-24 24A34 34 0 0 0 24 24" stroke="white" stroke-opacity=".36"/>'+
    mask+'</g>'
  el.prepend(group)
  const hint=count===4?'整圆':count===2?'半圆':count===1?'四分之一圆':'等待补齐方向'
  el.title+=' · '+hint
}

function paintRail(el,x,val){
  el.railValue=x
  const home=el.railHome
  const point=home+x*(home===50?50:100)
  val('--position',point.toFixed(2)+'%')
}

// Use the same signed travel and circular gate for manual testing and live samples.
function axisAtPoint(el,fx,fy){
  const gate=el.gate
  if(gate)return limitAxes(el.axisRange,(fx*80-gate.x)/gate.radius,(fy*80-gate.y)/gate.radius)
  const vertical=el.matches('.alongY')
  const fraction=vertical?fy:fx
  const value=el.railHome===50?fraction*2-1:fraction-el.railHome/100
  return limitAxes(el.axisRange,vertical?0:value,vertical?value:0)
}
function probeAxis(el,press,draw,params){
  const gate=el.gate
  const vertical=el.matches('.alongY')
  const hint=gate?'拖动摇杆测试方向':vertical?'上下拖动测试轴向':'左右拖动测试轴向'
  press.setAttribute('aria-label',hint)
  const caption=$('#detail .glass small')
  const signed=v=>(v>0?'+':'')+v.toFixed(2)
  function move(e){
    if(!press.hasPointerCapture(e.pointerId))return
    const rect=press.getBoundingClientRect()
    const fx=(e.clientX-rect.left)/rect.width,fy=(e.clientY-rect.top)/rect.height
    const [x,y]=axisAtPoint(el,fx,fy)
    pose(el,x,y,Math.hypot(x,y)>.01)
    draw()
    const p=params(),mag=Math.hypot(x,y)
    const level=Math.max(0,Math.min(1,(100*mag-p.threshold)/(100-p.threshold)*p.gain/100))
    const ctx=$('#detail canvas').getContext('2d')
    ctx.fillStyle=getComputedStyle(el).getPropertyValue('--housing')
    ctx.fillRect(292*mag,192-192*level,8,8)
    caption.textContent=(gate?'X '+signed(x)+'   Y '+signed(y):signed(x+y))+' → '+(gate?level.toFixed(2):signed(Math.sign(x+y)*level))
  }
  press.onpointerdown=e=>{el.dataset.manual='1';press.setPointerCapture(e.pointerId);move(e)}
  press.onpointermove=move
  press.onlostpointercapture=()=>{
    delete el.dataset.manual
    pose(el,0,0,false)
    caption.textContent='模拟输入 → 输出'
    draw()
  }
}