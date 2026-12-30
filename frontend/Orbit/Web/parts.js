const sticks=['LS','RS']
const axes=['LT','RT','LS X','LS Y','RS X','RS Y']
const faces=['Y','X','B','A'], arrows=['↑','←','→','↓']
const parts=()=>db.parts??=[]
const layout=()=>db.profiles[db.profile].layout??={open:[]}
function partLabel(id){
  if(keyDirections.isGroup(id))return '键盘 / '+keyDirections.name(id)
  return layout().outputLabels?.[id]||parts().find(item=>item.id===id)?.name||displayName(id)
}
// Expand only the drawn controls. A chord still has one binding and one chip.
function visibleSources(side,ids){
  const sources=new Map(ids.map(id=>[id,id]))
  if(side==='in')for(const id of ids){
    const p=settingsFor(side,id)
    if(p.trigger==='组合键')for(const member of p.members||[]){
      if(!sources.has(member))sources.set(member,id)
    }
  }
  if(side==='out')for(const id of ids){
    for(const key of keyDirections.ports(id))if(!sources.has(key))sources.set(key,id)
  }
  return sources
}
function sourcePainter(side){
  const bound=visibleSources(side,active()[side])
  const known=visibleSources(side,memory()[side].filter(id=>!active()[side].includes(id)))
  return (b,id)=>{
    const selected=bound.has(id),candidate=!selected&&known.has(id)
    const owner=selected?bound.get(id):known.get(id)
    if(owner&&owner!==id)b.dataset.chordOwner=owner
    else delete b.dataset.chordOwner
    if(side==='out'&&behaviorLink?.blocked(id)){
      b.disabled=!selected
      b.title=selected?'当前协议不支持 · 可解除绑定':'当前输出协议不支持'
    }
    b.classList.toggle('bound',selected)
    b.classList.toggle('known',candidate)
    return {selected,known:candidate,owner:owner||id}
  }
}
function refreshKeys(panel,side){
  const paint=sourcePainter(side)
  for(const b of panel.querySelectorAll('[data-id]'))paint(b,b.dataset.id)
}
const previewPort={}
// Fit by projected area. Wide keys can extend past the preview mask
// so the entire keyboard stays at one scale, including the space bar.
function singlePreviewZoom(key,width,height){
  if(key.closest('.keyboard'))return Math.min(4.6,Math.sqrt(29000/(width*height)))
  if(key.closest('.mouse'))return Math.min(6,264/width,248/height,Math.sqrt(35000/(width*height)))
  return Math.min(4.2,220/(width+5),182/(height+8))
}
function focusSide(side){
  const el=$(side==='in'?'#left':'#right')
  const ids=active()[side]
  if(!el.children.length)el.innerHTML='<small>'+(side==='in'?'输入':'输出')+'</small><div class="viewport"><div class="world"></div></div><div class="ports"></div>'
  const world=el.querySelector('.world')
  el.querySelector('.viewport').onclick=e=>{
    if(!e.target.closest('button'))changeMode(side)
  }
  const types=side==='in'?['输入']:families
  const chosen=previewPort[side]
  const solo=chosen?.action===current&&chosen.profile===db.profile&&ids.length>1&&ids.includes(chosen.id)?chosen.id:null
  if(!solo)delete previewPort[side]
  const preferred=solo||ids[0]||memory()[side][0]
  const source=kindForPort(preferred)
  const stamp=side==='in'?JSON.stringify([parts().length,source,board(source),db.profile,(sticks.includes(preferred)&&board(source).open.includes(preferred)||board(source).halves?.includes(preferred))?preferred:'',board(source).bundles?.length>5?preferred:'']):JSON.stringify([parts().length,layout().outputLabels])
  if(world.dataset.stamp!==String(stamp)){
    world.dataset.stamp=stamp
    world.innerHTML=types.map((type,i)=>{
      const makeKey=(name,kind,pos)=>{
        const id=side==='in'?name:type+' / '+name
        return '<button class="control '+kind+'" data-end="'+side+'" data-port="'+id+'" style="'+(pos?'left:'+pos[0]+'px;top:'+pos[1]+'px':'')+'">'+escapeText(side==='out'?layout().outputLabels?.[id]||name:name)+'</button>'
      }
      const html=side==='in'?inputBoard(makeKey,source,preferred):device(type,makeKey)
      return '<div class="mini" style="left:'+i*880+'px">'+html+'</div>'
    }).join('')
    if(side==='in')world.insertAdjacentHTML('beforeend','<div class="extras">'+[...axes.slice(2),...parts().filter(g=>g.kind!=='面键').map(g=>g.id)].map(id=>'<button class="control" data-end="in" data-port="'+id+'">'+escapeText(partLabel(id))+'</button>').join('')+'</div>')
  }
  const deviceName=side==='in'?'输入':preferred?.split(' / ')[0]||family
  const index=Math.max(0,types.indexOf(deviceName))
  const featuredKeys=[]
  const targetPort=side==='out'?keyDirections.ports(preferred)[0]||preferred:preferred
  const visiblePort=[...world.querySelectorAll('.mini [data-port]')].find(b=>b.dataset.port===targetPort)
  const focus=ids.length>0&&(visiblePort||[...world.querySelectorAll('.extras [data-port]')].find(b=>b.dataset.port===preferred))
  world.classList.toggle('closeup',!!focus)
  const paint=sourcePainter(side)
  for(const b of world.querySelectorAll('[data-port]')){
    const {selected,known,owner}=paint(b,b.dataset.port)
    b.title=portText(side,owner)
    b.tabIndex=known?0:-1
    const featured=b===focus||((!solo||owner===solo)&&selected&&focus&&b.closest('.mini,.extras')===focus.closest('.mini,.extras'))
    if(b.classList.contains('featured')&&!featured&&mode==='both'&&!matchMedia('(prefers-reduced-motion: reduce)').matches){
      b.animate([{filter:'blur(0)',scale:1},{filter:'blur(2px)',scale:.6}],{duration:215})
    }
    b.classList.toggle('featured',!!featured)
    b.classList.toggle('focused',!!featured)
    if(featured)featuredKeys.push(b)
  }
  // A single binding selected from a group uses the same close-up.
  const single=featuredKeys.length===1
  world.classList.toggle('single',single)
  const points=featuredKeys.map(b=>{
    let x=0,y=0
    for(let parent=b;parent!==world;parent=parent.offsetParent){x+=parent.offsetLeft;y+=parent.offsetTop}
    const centered=!!b.closest('.pad')
    return [x+(centered?0:b.offsetWidth/2),y+(centered?0:b.offsetHeight/2),b.offsetWidth,b.offsetHeight]
  })
  if(!points.length)points.push([index*880+420,225,620,360])
  const [x,y]=[0,1].map(i=>{
    const lo=Math.min(...points.map(p=>p[i]-p[i+2]/2)), hi=Math.max(...points.map(p=>p[i]+p[i+2]/2))
    return {center:(lo+hi)/2,size:hi-lo}
  })
  const custom=!!focus&&!visiblePort
  world.querySelectorAll('.mini').forEach((m,i)=>m.classList.toggle('shown',!custom&&i===index))
  world.querySelector('.extras')?.classList.toggle('shown',!!custom)
  const w=side==='in'?610:deviceName==='键盘'?810:deviceName==='鼠标'?267:600
  const h=world.querySelector('.pad.shelf')?465:deviceName==='鼠标'?398:360
  const groupZoom=Math.min(3.1,300/(x.size+10),326/(y.size+22),
    ...points.map(p=>Math.min(194/(p[2]+5),160/(p[3]+8))))
  const zoom=!focus?Math.min(340/w,248/h):single?singlePreviewZoom(focus,x.size,y.size):groupZoom
  if(!focus){
    const clamp=(v,r)=>Math.max(-r,Math.min(v,r))
    const cx=index*880+420
    x.center=cx+clamp(x.center-cx,182/zoom-w/2)
    y.center=225+clamp(y.center-225,138/zoom-h/2)
  }
  const target='translate('+(-x.center*zoom)+'px,'+(-y.center*zoom)+'px) scale('+zoom+')'
  const changedDevice=world.dataset.device!==deviceName
  world.dataset.device=deviceName
  const from=getComputedStyle(world).transform
  world.getAnimations().forEach(a=>a.cancel())
  world.style.transform=target
  if(from!=='none'&&mode==='both'&&!matchMedia('(prefers-reduced-motion: reduce)').matches){
    const start=new DOMMatrix(from)
    if(changedDevice){
      start.a=zoom*.65
      start.e=-x.center*start.a
      start.f=-y.center*start.a
    }
    const travel=Math.hypot(start.e/start.a+x.center,start.f/start.a+y.center)
    const middle=Math.min(start.a,zoom,340/Math.max(1,travel))*.82
    const mx=(start.e/start.a-x.center)*middle/2,my=(start.f/start.a-y.center)*middle/2
    const transform=(x,y,s)=>'translate('+x+'px,'+y+'px) scale('+s+')'
    if(Math.abs(start.e+x.center*zoom)>1||Math.abs(start.f+y.center*zoom)>1||Math.abs(start.a-zoom)>.01){
      world.animate([{transform:transform(start.e,start.f,start.a)},{transform:transform(mx,my,middle),offset:.4},{transform:target}],{duration:510,easing:'cubic-bezier(.32,0,.18,1)'})
    }
  }
  el.classList.toggle('empty',!ids.length&&!memory()[side].length)
  el.querySelector('small').textContent=side==='in'?'输入控件':'输出控件'
  el.classList.toggle('has-map',ids.length>0)
  el.querySelector('.ports').innerHTML=(ids.length?'':behaviorLink?.hint(side)||'<button data-end="'+side+'">＋ 选择'+(side==='in'?'输入':'输出')+'</button>')+
    [...new Set([...ids,...memory()[side]])].map(id=>bindingChip(side,id,true)).join('')
  for(const chip of el.querySelectorAll('.ports .mapped [data-port]')){
    chip.ariaPressed=chip.dataset.port===solo
    if(ids.length>1)chip.title=chip.dataset.port===solo?'查看全部已绑定控件':'单独聚焦此控件'
  }
  if(side==='in'){
    const candidates=new Set([...ids,...memory().in])
    const ports=el.querySelector('.ports')
    for(const [i,name] of db.names.entries()){
      if(i===current)continue
      const shared=db.history[i]?.in.filter(id=>candidates.has(id)&&isDigital(id))||[]
      for(const id of shared){
        const target=profile().bindings[i]?.out
        const output=target?.length?target:db.history[i].out
        const summary=portText('in',id,i)+' → '+name+(output.length?' · '+output.map(id=>partLabel(id)).join('、'):'')
        ports.insertAdjacentHTML('beforeend','<button class="related" data-action="'+i+'">'+escapeText(summary)+'</button>')
      }
    }
  }
}
