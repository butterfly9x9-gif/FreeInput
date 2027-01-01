// Display roles never replace the channel IDs used in bindings.

const inputKinds=['扩展 9 键','DSE 示例','Xbox','通用 HID']
const backKeys=['P1','P2','P3','P4','P5','P6','P7','P8','M1']
const hidKeys=Array.from({length:12},(_,i)=>'HidButton'+(i+1))
const hidAxes=['HidAxis1','HidAxis2','HidAxis3','HidAxis4']
// Keep the existing movement IDs. Only native sticks have a separate switch.
const stickSwitch={LS:'L3',RS:'R3'}
const clusters={face:faces,dpad:arrows,LS:['LS X','LS Y',stickSwitch.LS],RS:['RS X','RS Y',stickSwitch.RS]}
// Only live reports populate activeInput. Offline boards are editable views.
let activeInput=null
const inputKind=()=>activeInput?.kind||deviceLibrary.offline()?.kind||layout().device||inputKinds[0]
const sonyLabels={A:'×',B:'○',X:'□',Y:'△',LT:'L2',RT:'R2',LB:'L1',RB:'R1',
  View:'创建',Menu:'选项',M1:'PS',Mute:'静音',FnL:'Fn左',FnR:'Fn右',BackL:'背左',BackR:'背右'}
const sonyBoards=['DSE','DualSense','DS4']
function nativeLabel(id,kind){
  if(kind.startsWith('Switch'))return ({A:'B',B:'A',X:'Y',Y:'X',LT:'ZL',RT:'ZR',LB:'L',RB:'R',Menu:'+',View:'−',Capture:'截图',M1:'主页',BackL:'GL',BackR:'GR'})[id]||id
  if(id==='Share')return '分享'
  if(sonyBoards.includes(kind))return kind==='DS4'&&id==='View'?'分享':sonyLabels[id]||id
  return kind==='Xbox'&&id==='M1'?'主页':id
}
function board(kind=inputKind()){
  const state=(layout().boards??={})[kind]??={offsets:{},labels:{},open:[]}
  if(!state.dpadRadius){
    // Only individually dragged keys have offsets relative to the old 33-unit radius.
    const seats=clusterOffsets('dpad'),radius=seats[2][0]
    arrows.forEach((id,i)=>{
      const offset=state.offsets[id]
      if(offset)state.offsets[id]=offset.map((v,j)=>v+Math.sign(seats[i][j])*(33-radius))
    })
    state.dpadRadius=radius
  }
  return state
}
function groupFor(id){
  id=parentAxis(id)
  return Object.keys(clusters).find(k=>k===id||clusters[k].includes(id))
}
// A stick exposes its native axes directly, including in inherited layouts.
// Only controls with a separate presentation (e.g. a trigger) need a raw flag.
function isRawChannel(id,state){
  const root=parentAxis(id)
  return axes.slice(2).includes(root)||hidKeys.includes(root)||hidAxes.includes(root)||
    !!state.raw?.includes(root)
}
// The mock board uses stable local numbers, never inferred HID usage IDs.
function displayName(id,kind=id.startsWith('Hid')?'通用 HID':inputKind()){
  const state=board(kind)
  const pack=id.startsWith('group-')?savedGroup(id)?.group:null
  if(pack)return pack.name||recipe[pack.shape].name
  if(axisSign(id))return state.labels[id]||displayName(parentAxis(id),kind)+id.at(-1)
  if(isRawChannel(id,state))return state.labels[id]||rawLabel(id)
  if(arrows.includes(id)&&state.open.includes('dpad')&&state.labels['split:'+id])
    return state.labels['split:'+id]
  return state.labels[id]||nativeLabel(id,kind)
}
function toolsForInput(){
  const name=activeInput?.name||deviceLibrary.offline()?.name||inputKind()
  return '<div class="deviceReadout" id="source">'+escapeText(name)+(activeInput?'':' · 离线')+'</div>'
}
const triggerIds=['LT','RT']
function axisSource(id){
  return axes.includes(parentAxis(id))||hidAxes.includes(parentAxis(id))
}
function digitalTrigger(id,kind=inputKind()){
  if(kind.startsWith('Switch')&&triggerIds.includes(id))return true
  const s=board(kind)
  return triggerIds.includes(id)&&!s.raw?.includes(id)&&s.digital?.includes(id)
}
function inputBoard(key,kind=inputKind(),preview='',settings=board(kind)){
  const source=deviceLibrary.source()
  const physical=source?.kind===kind?source:null
  const sony=sonyBoards.includes(kind)
  const generic=kind==='通用 HID',extra=sony||kind==='DSE 示例'||kind==='扩展 9 键'
  const bundles=settings.bundles||[]
  const owner=id=>bundles.find(g=>g.members.includes(id))
  const open=id=>settings.open.includes(id)||id!==preview&&clusters[id]?.some(owner)
  const pending=bundles.filter(g=>!g.position)
  const shelf=pending.length>0

  const position=(id,x,y)=>{
    const [a,b]=settings.offsets[id]||settings.offsets[groupFor(id)]||[0,0]
    return [x+a,y+b]
  }
  function item(id,role,x,y,group=id){
    if(physical&&!physical.ports.includes(parentAxis(id))&&!id.startsWith('group-'))return ''
    if(role==='rail'&&settings.halves?.includes(id)&&!owner(id)){
      return axisChildren(id).map((child,i)=>{
        // Older profiles and inherited halves may not have individual offsets yet.
        const fallback=(settings.offsets[child]?0:i?34:-34)
        return item(child,'rail',x+fallback,y)
      }).join('')
    }
    const pack=owner(id)
    if(pack&&group!==pack.id)return ''
    const linked=role==='paddle'
    if(!pack&&settings.raw?.includes(id)&&!generic&&group===id)role=axisSource(id)?'rail':'face'
    const baseCap=!pack&&group===id?defaultCap(role):null
    const form=settings.forms?.[id]
    if(baseCap&&form!==baseCap)role=buttonCaps[form]?.role||role
    const center=position(group,x,y)
    if(linked)svg.push(paddleLink(...center,y,x>300,role==='face'?16:undefined))
    const label=displayName(id,kind)
    let capAttr=baseCap?'data-base-cap="'+baseCap+'" ':''
    if(role==='face'){
      // Grouped keys already have these seats on their common plate.
      if(group===id)svg.push(faceSeat(...center,id))
      const length=[...label].length
      capAttr+='data-label-size="'+Math.min(length,4)+'" '
    }
    const title=escapeText((label===id||arrows.includes(id)?label:label+' · '+id)+(pack?' · '+recipe[pack.shape].slots[pack.members.indexOf(id)]:'')+ (' · '+mouseHint()))
    const symbol=sony&&!settings.labels[id]&&!settings.raw?.includes(id)&&
      (faces.includes(id)?label:({M1:'主页',Mute:'静音',View:'Share',Menu:'Options'})[id])
    const face=role==='compass'?directionCap(facingAngle(id,settings)):
      role==='gyro'?gyroArt:role==='touch'?touchArt:symbol?padSymbol(symbol):'<span>'+escapeText(label)+'</span>'
    const axisKind=role.includes('rail')?'data-axis-kind="'+kind+'" ':''
    const html=key(id,role,center).replace('<button ','<button '+capAttr+axisKind+'data-unit="'+group+'" aria-label="'+title+'" ').replace('>'+id+'</button>','>'+face+'</button>').replace('title="'+id+'"','title="'+title+'"')
    if(role!=='touch')return html
    const surface=generic?touchSurfaces[settings.touchShape]:touchSurfaces[kind]
    return touchControl(html,surface||touchSurfaces.DSE)
  }
  const svg=[]
  let html=''
  function plate(id,x,y){
    if(open(id))return
    const [cx,cy]=position(id,x,y)
    if(id==='dpad'||id==='face'){
      svg.push(clusterPlate(id,cx,cy))
      return
    }
    svg.push(stickBase(id,cx,cy))
  }
  const preferred=pending.findIndex(g=>g.id===preview||g.members.includes(preview))
  const page=preferred>=0?Math.floor(preferred/5):settings.page||0
  const row=pending.slice(page*5,page*5+5)
  const visible=[...row,...bundles.filter(g=>g.position)]
  visible.forEach((g,i)=>{
    const spec=recipe[g.shape], filled=g.members.some(Boolean)
    const [x,y]=g.position||[300+(i-(row.length-1)/2)*Math.min(140,640/row.length),373]
    const [cx,cy]=position(g.id,x,y)
    const attr='data-pack="'+g.id+'" data-cx="'+cx+'" data-cy="'+cy+'"'
    const at=(a,b)=>'style="left:'+a+'px;top:'+b+'px"'
    if(spec.digital||(!filled&&spec.slots.length>1)){
      html+='<button class="packGrip" '+attr+' '+at(cx,cy)+' aria-label="移动'+spec.name+'" title="按住'+mouseNames[mouseRoles().indexOf('edit')]+'拖动组合"></button>'
    }
    if(!g.position&&spec.digital)html+='<button class="packName" '+attr+' '+at(cx,cy+76)+' title="点击改名 · 控件设置中可拆开组合">'+escapeText(displayName(g.id,kind))+'</button>'
    if(spec.digital)svg.push(clusterPlate(g.shape,cx,cy).replace('<g ','<g '+attr+' '))
    else {
      const role=groupRole(g,kind)
      const brief=g.name&&(g.shape==='trigger'||[...g.name].length<=3)?g.name:''
      const icon=brief||axisLine(g)||(g.shape==='trigger'?'T':spec.icon)
      if(filled)html+=key(g.id,role,[cx,cy]).replace('<button ','<button '+attr+' data-unit="'+g.id+'" aria-label="'+escapeText(displayName(g.id,kind))+'" ').replace('>'+g.id+'</button>','><span>'+escapeText(icon)+'</span></button>').replace('title="'+g.id+'"','title="'+escapeText(displayName(g.id,kind))+'"')
    }
    spec.slots.forEach((slot,j)=>{
      const id=g.members[j],d=g.shape==='face'?31:g.shape==='dpad'?25:filled?52:34
      // Physical channels drive one instrument. Only unoccupied sockets are editing aids.
      if(!spec.digital&&id)return
      const [a,b]=g.shape==='trigger'?[0,0]:spec.slots.length===4?
        [[0,-d],[-d,0],[d,0],[0,d]][j]:[j?26:-26,filled?55:0]
      const props=attr+' data-slot="'+j+'" data-place="'+j+'" '
      if(!id){
        html+='<button class="vacant '+g.shape+'Slot'+(!spec.digital&&filled?' instrumentSlot':'')+'" '+props+at(cx+a,cy+b)+' title="填入'+slot+'">'+slot+'</button>'
      }else{
        const role=g.shape==='face'?'face':'direction'
        html+=item(id,role,x+a,y+b,g.id).replace('data-unit="'+g.id+'"',props+'data-unit="'+g.shape+'"')
          .replace('style="','style="--arrow:'+([0,-90,90,180][j])+'deg;')
      }
    })
  })
  if(pending.length>5&&!preview){
    for(const dir of [-1,1])html+='<button class="packPage" data-page="'+dir+'" style="left:'+(300+dir*349)+'px">'+(dir<0?'‹':'›')+'</button>'
  }
  if(generic){
    const sensors=physical?.sensors||settings.sensors||[]
    if(sensors.includes('触摸板'))html+=item('触摸板','touch',300,120)
    if(sensors.includes('陀螺仪'))html+=item('陀螺仪','gyro',300,184)
    const keys=physical?physical.ports.filter(k=>k.startsWith('HidButton')||arrows.includes(k)||k.startsWith('帽')):hidKeys
    const channels=physical?physical.ports.filter(k=>k.startsWith('HidAxis')):hidAxes
    const pages=Math.max(Math.ceil(keys.length/12),Math.ceil(channels.length/4))
    const index=preview?channels.indexOf(parentAxis(preview)):-1
    const page=index>=0?Math.floor(index/4):pages>1?Math.min(deviceLibrary.page,pages-1):0
    keys.slice(page*12,page*12+12).forEach((id,i)=>{
      const col=i%6,x=sensors.length?[126,171,216,384,429,474][col]:142+col*63
      html+=item(id,'face',x,116+Math.floor(i/6)*48)
    })
    channels.slice(page*4,page*4+4).forEach((id,i)=>html+=item(id,'rail',151.5+i*99,sensors.includes('陀螺仪')?232:211))
    if(pages>1&&!preview)html+='<button class="hidPage" data-hid-page="'+((page+1)%pages)+'">控件 '+(page+1)+' / '+pages+' →</button>'
  }else{
  const shoulders=shoulderSlots()
  for(const [i,id] of ['LT','RT','LB','RB'].entries())html+=item(id,shoulderRole(i,digitalTrigger(id,kind)),...shoulders[i])
  for(const [id,x,y] of [['LS',extra?230:151,extra?205:153],['RS',extra?370:364,extra?205:198]]){
    if(open(id)){
      html+=item(id+' X','rail',x,y-18)+item(id+' Y','rail',x,y+18)
      // Leave the lower shell seam clear. The high Xbox stick has room below it.
      const high=!extra&&id==='LS'
      html+=item(stickSwitch[id],'face',high?x:x+(id==='LS'?-72:72),high?y+54:231)
    }else{
      plate(id,x,y)
      html+=item(id,'stick',x,y)+item(stickSwitch[id],'stickPress',x,y,id)
    }
  }
  for(const [id,x,y] of [['face',447,155],['dpad',extra?153:234,extra?155:198]]){
    const offsets=clusterOffsets(id,open(id))
    plate(id,x,y)
    clusters[id].forEach((name,i)=>{
      const [a,b]=offsets[i]
      const role=id==='face'?'face':open(id)?'compass':'direction'
      html+=item(name,role,x+a,y+b,open(id)?name:id).replace('style="','data-place="'+i+'" style="--arrow:'+([0,-90,90,180][i])+'deg;')
    })
  }
  html+=item('View','small',extra?213:267,extra?111:126)+item('Menu','small',extra?387:333,extra?111:126)
  if(sony){
    html+=item('触摸板','touch',300,120)+item('陀螺仪','gyro',300,184)
    if(kind==='DS4')html+=item('M1','aux',300,231)
    else html+=item('M1','aux',282,231)+item('Mute','aux',318,231)
    if(kind==='DSE'){
      html+=item('FnL','aux',158,226)+item('FnR','aux',442,226)
      html+=item('BackL','paddle',40,188)+item('BackR','paddle',560,188)
    }
  }else if(extra){
    html+=item('触摸板','touch',300,120)+item('陀螺仪','gyro',300,184)+item('M1','aux',300,233)
    const full=kind===inputKinds[0]
    const positions=full?[[32,110],[32,156],[32,202],[32,248]]:[[49,155],[34,231]]
    for(const [i,id] of backKeys.slice(0,full?8:4).entries()){
      if(owner(id))continue
      const [x,y]=positions[Math.floor(i/2)]
      html+=item(id,'paddle',i%2?600-x:x,y)
    }
  }else if(kind==='Xbox'||kind.startsWith('Switch')){
    html+=item('M1','aux',300,164)
    if(physical?.ports.includes('Share'))html+=item('Share','aux',300,203)
    if(physical){
      html+=item('Capture','aux',253,163)+item('C','aux',347,163)+item('陀螺仪','gyro',300,206)
      const extras=kind==='Xbox'?physical.ports.filter(k=>/^P\d+$/.test(k)):
        physical.driver==='joycon-pair'?['SL1','SL2','SR1','SR2']:['BackL','BackR']
      for(const [i,id] of extras.entries())
        html+=item(id,'paddle',i%2?560:40,150+Math.floor(i/2)*52)
    }
  }
  }
  svg.push('<path d="M254 63H346V77H340V84H260V77H254Z" fill="currentColor"/><text x="300" y="77" text-anchor="middle" fill="var(--face)" font-size="9" font-weight="bold" letter-spacing="1.2">FREEINPUT</text>')
  return '<div class="pad editable'+(shelf?' shelf':'')+(sony?' sonyInput':'')+'">'+padCasing('input',svg.join(''))+html+'</div>'
}
// A moved stick can fit even when its wider split footprint cannot. Resolve
// collisions in pad coordinates, before the cut animation reads its targets.
function placeStickParts(pad){
  if(!pad)return false
  const state=board()
  let changed=false
  // Revealing a remembered half for the first time must use the same
  // collision-free pair placement as splitting a visible rail by hand.
  for(const root of state.halves||[]){
    const ids=axisChildren(root)
    if(ids.some(id=>state.offsets[id]))continue
    const pair=ids.map(id=>pad.querySelector('.rail[data-id="'+id+'"]'))
    if(pair.every(Boolean)&&arrangeHalves(root,...pair))changed=true
  }
  if(!sticks.some(id=>state.open.includes(id)))return changed
  const boxes=[...pad.querySelectorAll('.control,.vacant')].filter(k=>k.offsetWidth).map(k=>{
    const id=k.dataset.id
    const rail=k.matches('.rail')&&axes.slice(2).includes(id)&&!isSingleSource(id)
    const group=groupFor(id)
    return {id,x:k.offsetLeft,y:k.offsetTop,w:rail?47:k.offsetWidth/2,h:k.offsetHeight/2,
      child:!k.dataset.pack&&k.dataset.unit===id&&sticks.includes(group)&&id!==group&&!axisSign(id)}
  })
  const taken=boxes.filter(b=>!b.child)
  for(const part of boxes.filter(b=>b.child)){
    const {id,x,y,w,h}=part
    const free=(cx,cy,gap=0)=>cx>=w&&cx<=600-w&&cy>=h&&cy<=360-h&&
      taken.every(q=>Math.abs(q.x-cx)>=q.w+w+gap||Math.abs(q.y-cy)>=q.h+h+gap)
    if(!free(x,y)){
      let cost=Infinity
      for(let cy=44;cy<=330;cy+=4)for(let cx=24;cx<=576;cx+=4){
        const outside=cx-w<75||cx+w>525||cy-h<65||cy+h>254
        const d=(cx-x)**2+(cy-y)**2+(outside?100000:0)
        if(d>=cost||!free(cx,cy,4))continue
        cost=d;part.x=cx;part.y=cy
      }
      if(Number.isFinite(cost)){
        const [dx,dy]=state.offsets[id]||state.offsets[groupFor(id)]||[0,0]
        state.offsets[id]=[dx+part.x-x,dy+part.y-y]
        changed=true
      }
    }
    taken.push(part)
  }
  return changed
}
function rebuildBoard(){
  $('#equipment').dataset.type=''
  save()
  render()
}
function toggleGroup(group){
  const state=board()
  if(state.open.includes(group))state.open=state.open.filter(k=>k!==group)
  else state.open.push(group)
  rebuildBoard()
}
function setComponentName(id,next){
  const state=board(),pack=findPack(id)
  if(pack)pack.name=next
  else{
    const split=arrows.includes(id)&&state.open.includes('dpad')&&!state.raw?.includes(id)
    state.labels[split?'split:'+id:id]=next
  }
}
const equipment=document.querySelector('#equipment')
const gyroArt=`<svg viewBox="0 0 64 64" aria-hidden="true"><g fill="none" stroke="currentColor" stroke-width="2.8" transform="rotate(26 32 32)">
<path d="M32 5V59M10 32a22 18 0 0 0 44 0"/>
<ellipse cx="32" cy="32" rx="25" ry="9" fill="var(--key-face)"/>
<ellipse cx="32" cy="32" rx="13" ry="21"/>
<circle cx="32" cy="32" r="5" fill="currentColor"/>
<path d="M27 6h10M27 58h10"/></g></svg>`
const touchArt=`<svg viewBox="0 0 98 40" aria-hidden="true"><g fill="none" stroke="currentColor" stroke-width="2">
<path d="M8 13V6h8m66 0h8v7M8 27v7h8m66 0h8v-7"/>
<path d="M28 27Q36 26 43 19T68 13" stroke-dasharray="3 3"/>
<circle cx="28" cy="27" r="3" fill="currentColor"/><circle cx="68" cy="13" r="5" fill="currentColor"/></g></svg>`
equipment.addEventListener('pointermove',e=>{
  const gyro=e.target.closest('.gyro')
  if(!gyro)return
  const box=gyro.getBoundingClientRect()
  gyro.style.setProperty('--pitch',(0.5-(e.clientY-box.top)/box.height)*56+'deg')
  gyro.style.setProperty('--yaw',((e.clientX-box.left)/box.width-.5)*56+'deg')
})

function layoutNotice(text){
  const gesture=$('.gesture')
  if(!gesture)return
  gesture.dataset.content??=gesture.innerHTML
  gesture.textContent=text
  setTimeout(()=>{if(gesture.isConnected&&gesture.textContent===text)gesture.innerHTML=gesture.dataset.content},1400)
}
function kindForPort(id){
  if(!id)return inputKind()
  if(activeInput)return inputKind()
  if(['FnL','FnR','BackL','BackR','Mute'].includes(id))return 'DSE'
  const custom=id.startsWith('group-')&&savedGroup(id)?.kind
  if(custom)return custom
  if(id.startsWith('Hid')||inputKind()==='通用 HID'&&board().sensors?.includes(id))return '通用 HID'
  if(['P5','P6','P7','P8'].includes(id))return inputKinds[0]
  if([...backKeys,'触摸板','陀螺仪'].includes(id)&&inputKind()==='Xbox'||inputKind()==='通用 HID')return inputKinds[0]
  return inputKind()
}
