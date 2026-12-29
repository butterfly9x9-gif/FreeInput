// Illustrative descriptor names. Channel identity stays stable when the cap changes.
function rawLabel(id){
  const keys=deviceLibrary.source()?.order||sonyButtons[inputKind()]||[...standardChannels,...backKeys.slice(0,8)]
  if(keys.includes(id)&&!triggerIds.includes(id)&&!arrows.includes(id))return 'B'+String(keys.indexOf(id)+1).padStart(2,'0')
  if(arrows.includes(id))return 'H1.'+(arrows.indexOf(id)+1)
  if(axes.includes(id))return 'Axis '+([...axes.slice(2),'LT','RT'].indexOf(id)+1)
  return id.replace('HidButton','B').replace('HidAxis','轴 ')
}
function resetChannels(ids){
  const s=board()
  s.raw=[...new Set([...(s.raw||[]),...ids])]
  for(const id of ids){
    delete s.forms?.[id]
    delete s.facing?.[id]
    delete s.labels[id]
    delete s.labels['split:'+id]
    if(!s.bundles?.some(g=>g.members.includes(id))){
      s.digital=s.digital?.filter(k=>k!==id)
      s.single=s.single?.filter(k=>k!==id)
    }
  }
}
function partialCluster(id){
  return clusters[groupFor(id)]?.some(k=>packs().some(g=>g.members.some(m=>parentAxis(m)===k)))
}
const recipe={
  face:{name:'面键',digital:true,slots:['上','左','右','下']},
  dpad:{name:'十字键',digital:true,slots:['上','左','右','下']},
  axis:{name:'组合轴',icon:'XY',slots:['Y−','X−','X+','Y+']},
  stick:{name:'摇杆',icon:'XY',slots:['Y−','X−','X+','Y+']},
  pair:{name:'双轴',icon:'XY',slots:['X','Y']},
  bipolar:{name:'双向轴',icon:'− / +',slots:['−','+']},
  trigger:{name:'扳机',slots:['来源']}
}
let selected=null,targetSlot=null,drag=null
const packs=()=>board().bundles||[]
const pendingPacks=()=>packs().filter(g=>!g.position)
function clampPage(){
  board().page=Math.min(board().page||0,Math.max(0,Math.ceil(pendingPacks().length/5)-1))
}
function revealSockets(groupId,source){
  for(const slot of equipment.querySelectorAll('.instrumentSlot')){
    const g=findPack(slot.dataset.pack)
    slot.classList.toggle('available',g.id===groupId||!!source&&fits(source,g,+slot.dataset.slot))
  }
  // A user-placed axis near the shoulder can expose a slot above the pad.
  const idle=equipment.querySelector('.deviceBar .idle')
  if(idle){
    const r=idle.getBoundingClientRect()
    const covered=[...equipment.querySelectorAll('.instrumentSlot.available')].some(slot=>{
      const a=slot.getBoundingClientRect()
      return a.left<r.right&&a.right>r.left&&a.top<r.bottom&&a.bottom>r.top
    })
    idle.style.visibility=covered?'hidden':''
  }
}
const findPack=id=>packs().find(g=>g.id===id)
const slotsFor=g=>recipe[g.shape].slots
function buildSelect(source){
  return '<select class="buildSelect" aria-label="创建组合"><option value="">创建组合</option>'+
    recipesFor(source).map(id=>'<option value="'+id+'">'+recipe[id].name+(id==='face'||id==='dpad'?'组合':'')+'</option>').join('')+'</select>'
}
// Editing overlays are siblings of the seats. Their bounds never participate
// in placement, hit testing, or collision checks.
const layoutGuides=new WeakMap()
function faceGuide(pad,plate){
  const group=plate.dataset.pack
  const members=[...pad.querySelectorAll('button[data-place]')].filter(b=>
    group?b.dataset.pack===group:!b.dataset.pack&&b.dataset.unit===plate.dataset.base)
  if(!members.length)return
  const origin=plate.transform.baseVal.getItem(0).matrix
  const reach=Math.max(...members.map(b=>Math.max(
    Math.abs(b.offsetLeft-origin.e)+b.offsetWidth/2,
    Math.abs(b.offsetTop-origin.f)+b.offsetHeight/2)))
  const depth=parseFloat(getComputedStyle(pad).getPropertyValue('--key-depth'))
  const r=reach+7.5
  // Three periods per flat, eight per diagonal. Centre each corner in a dash.
  const guide=document.createElementNS('http://www.w3.org/2000/svg','path')
  guide.setAttribute('class','layoutGuide')
  guide.setAttribute('d',faceOutline(r,r/(1+8*Math.SQRT2/3)))
  guide.setAttribute('pathLength','440')
  guide.setAttribute('transform',plate.getAttribute('transform')+' translate(0 '+depth/4+')')
  plate.ownerSVGElement.append(guide)
  layoutGuides.set(plate,guide)
  return guide
}
function showLayoutGuides(focus){
  const pad=focus?.closest('.pad')
  if(!pad||mode!=='in')return
  for(const plate of pad.querySelectorAll('[data-base="face"]')){
    const guide=layoutGuides.get(plate)||faceGuide(pad,plate)
    if(!guide)continue
    const active=plate.dataset.pack?plate.dataset.pack===focus.dataset.pack:
      !focus.dataset.pack&&plate.dataset.base===focus.dataset.unit
    guide.classList.toggle('activeGroup',active)
    guide.classList.add('visible')
  }
}
function hoverLayoutGuides(e){
  for(const guide of equipment.querySelectorAll('.layoutGuide.visible')){
    const point=new DOMPoint(e.clientX,e.clientY).matrixTransform(guide.getScreenCTM().inverse())
    guide.classList.toggle('overGroup',e.type!=='pointerleave'&&guide.isPointInFill(point))
  }
}
equipment.addEventListener('pointermove',hoverLayoutGuides)
equipment.addEventListener('pointerleave',hoverLayoutGuides)
function clearBuild(){
  for(const guide of equipment.querySelectorAll('.layoutGuide.visible')){
    guide.classList.remove('visible','activeGroup','overGroup')
  }
  revealSockets()
  showContext=false
  selected=targetSlot=null
  equipment.querySelector('.buildTools')?.remove()
  equipment.querySelectorAll('.picked,.invalidDrop,.dropHere').forEach(b=>b.classList.remove('picked','invalidDrop','dropHere'))
}
// A channel describes what the source can supply. Behaviour (e.g. a
// threshold on a trigger) is deliberately not a change of channel type.
const clusterTitles={face:'面键组',dpad:'十字键',LS:'左摇杆',RS:'右摇杆'}
function componentState(id){
  const s=board(),group=groupFor(id)
  if(!id||findPack(id)||packs().some(g=>g.members.includes(id)))return {role:'member'}
  if(['触摸板','陀螺仪'].includes(id))return {role:'sensor',title:'传感器'}
  if(group&&!s.open.includes(group)&&!partialCluster(id))
    return {role:'cluster',group,title:clusterTitles[group]}
  const raw=isRawChannel(id,s)
  if(triggerIds.includes(id)&&!raw)return {role:'trigger',title:'扳机'}
  const axis=axisSource(id)
  const source=axis?(isSingleSource(id)?'single':'full'):'button'
  const title=axisSign(id)?(axisSign(id)<0?'负向单向轴':'正向单向轴'):axis?(source==='full'?'双向轴':'单向轴'):'按键'
  return {role:axis?'axis':'button',raw,group,source,title:(raw?'HID ':'')+title}
}
function channel(id){
  return componentState(id).source||null
}
function recipesFor(type){
  if(type==='button')return ['face','dpad','trigger']
  if(type==='single'||type==='full')return ['axis','trigger']
  return []
}
function canRestore(id,unit){
  const s=board(),group=unit.group
  if(group&&partialCluster(id))return false
  const ids=group?[group,...clusters[group]]:[id]
  return s.open.includes(group)||ids.some(k=>s.raw?.includes(k)||s.single?.includes(k)||
    s.digital?.includes(k)||s.forms?.[k]||s.facing?.[k]||s.labels[k]||s.labels['split:'+k]||s.offsets[k]?.some(Boolean))||
    id==='触摸板'&&inputKind()==='通用 HID'&&s.touchShape&&s.touchShape!=='DSE'
}
// Opposite seats of a four-way stick or a signed rail can share one full axis.
function oppositeSlot(g,i){
  return axisSeats(g)?3-i:g.shape==='bipolar'?1-i:null
}
function fits(id,g,i){
  const type=channel(id)
  if(!type||!g||i<0||i>=slotsFor(g).length||g.members[i]===id)return false
  const shape=['stick','pair','bipolar'].includes(g.shape)?'axis':g.shape
  if(!recipesFor(type).includes(shape))return false
  const other=oppositeSlot(g,i)
  return type!=='full'||other===null||!g.members[other]||g.members[other]===g.members[i]
}
function addPack(shape){
  if(!recipesFor(channel(selected?.dataset.id)).includes(shape))return
  board().page=Math.floor(pendingPacks().length/5)
  const g={id:'group-'+Date.now(),shape,members:recipe[shape].slots.map(()=>null)}
  ;(board().bundles??=[]).push(g)
  if(!fits(selected?.dataset.id,g,0))selected=null
  targetSlot=null
  showContext=false
  rebuildBoard()
  if(shape==='axis')layoutNotice('同轴两端组成双向轴，相邻两端组成扇形。双向来源自动占两端')
}
// A cap is a visual choice for one independent button. Its channel stays unchanged.
const buttonCaps={
  round:{name:'圆键',role:'face'},
  compass:{name:'分体十字键',role:'compass'},
  small:{name:'菜单键',role:'small'},
  paddle:{name:'背键',role:'paddle'},
  shoulder:{name:'肩键',role:'shoulder'}
}
function defaultFacing(id){
  return arrows.includes(id)?id:'↑'
}
function facingAngle(id,state){
  const facing=state.facing?.[id]||defaultFacing(id)
  return [0,-90,90,180][arrows.indexOf(facing)]??0
}
function defaultCap(role){
  if(role==='face')return 'round'
  if(role==='aux')return 'aux'
  return Object.hasOwn(buttonCaps,role)?role:null
}
// The label belongs to the closed field. Older WebViews need it in each option.
function propertySelect(tools,label,options,value,apply){
  const select=document.createElement('select')
  select.className='componentProperty'
  select.ariaLabel=label
  const prefix=CSS.supports('appearance:base-select')?'':label+' · '
  for(const [key,name] of Object.entries(options))select.add(new Option(prefix+name,key))
  select.value=value
  select.onchange=()=>apply(select.value)
  const heading=tools.querySelector('.sourceKind')||tools.querySelector('.componentTitle')
  heading.after(select)
}
function controlOptions(tools,button,done){
  const state=board(),{id,baseCap}=button.dataset
  if(baseCap){
    const options=Object.fromEntries(Object.entries(buttonCaps).map(([key,cap])=>[key,cap.name]))
    if(baseCap==='aux')options.aux='功能键'
    const choice=state.forms?.[id]
    if(button.matches('.compass')){
      propertySelect(tools,'朝向',{'↑':'上','←':'左','→':'右','↓':'下'},state.facing?.[id]||defaultFacing(id),next=>{
        if(next===defaultFacing(id))delete state.facing?.[id]
        else (state.facing??={})[id]=next
        done()
      })
    }
    propertySelect(tools,'外形',options,Object.hasOwn(options,choice)?choice:baseCap,next=>{
      if(next===baseCap)delete state.forms?.[id]
      else (state.forms??={})[id]=next
      if(next!=='compass')delete state.facing?.[id]
      done()
    })
  }
}
function responseOption(tools,pack,id,done){
  // Both default and user-built triggers can threshold an analogue input.
  // A physical button has no travel to recover.
  if(pack&&!axisSource(pack.members[0])){
    const fixed=document.createElement('div')
    fixed.className='fixedProperty'
    fixed.textContent='扳机类型 · 按键触发'
    tools.append(fixed)
    return
  }
  const asButton=pack?triggerIsButton(pack,inputKind()):digitalTrigger(id)
  propertySelect(tools,'扳机类型',{travel:'线性行程',button:'按键触发'},asButton?'button':'travel',next=>{
    if(pack)pack.asButton=next==='button'
    else{
      const s=board()
      s.digital=(s.digital||[]).filter(k=>k!==id)
      if(next==='button')s.digital.push(id)
    }
    done()
  })
}
function componentMenu(tools,b,action,done){
  const id=b.dataset.id,unit=componentState(id)
  const {role,group,raw,source}=unit
  if(role==='cluster'){
    const label=sticks.includes(group)?'拆为 X、Y 轴和 '+stickSwitch[group]+' 按键':group==='dpad'?'拆为四个方向键':'拆为四个按键'
    action(label,()=>{
      clearBuild()
      separate(group,()=>toggleGroup(group),b)
    })
  }
  if(role==='trigger')responseOption(tools,null,id,done)
  if(role==='axis'&&!axisSign(id)&&!triggerIds.includes(id)){
    action('拆为正负两根单向轴',()=>splitAxis(id,b))
  }
  if(source){
    controlOptions(tools,b,done)
    tools.insertAdjacentHTML('beforeend',buildSelect(source))
  }
  if(axisSign(id)){
    action('恢复默认布局 · 双向轴',()=>restoreAxis(id),'reset')
    return
  }
  if(!raw&&(source||role==='trigger')){
    const kind=role==='trigger'?'单向轴':role==='axis'?'双向轴':'按键'
    action('还原为 HID '+kind,()=>{resetChannels([id]);done()},'raw')
  }
  if(canRestore(id,unit)){
    const suffix=group?' · '+clusterTitles[group]:triggerIds.includes(id)?' · '+id+' 扳机':''
    action('恢复默认布局'+suffix,()=>{
      clearBuild()
      if(group&&board().open.includes(group))unite(group,clusters[group],()=>restoreDefault(id))
      else restoreDefault(id)
    },'reset')
    tools.lastChild.title=group?'恢复整组的默认位置、名称和形态':'恢复此控件的默认位置、名称和形态'
  }
}
function chooseReplacement(g,i,b){
  clearBuild()
  targetSlot={g,i}
  b.classList.add('picked')
  layoutNotice('点选'+(g.shape==='trigger'?'轴或按键':recipe[g.shape].digital?'独立按键':'独立轴')+'填入'+slotsFor(g)[i]+'，Esc 取消')
}
// The title itself is the editor. Leave the control ID and its bindings intact.
function menuTitle(node,id,type,output=false){
  const editor=document.createElement('input')
  editor.className='componentName'
  editor.ariaLabel='控件名称'
  editor.maxLength=12
  editor.autocomplete='off'
  editor.spellcheck=false
  const state=layout()
  let value=output?state.outputLabels?.[id]||id.slice(id.indexOf(' / ')+3):displayName(id)
  editor.value=value
  editor.title='点击改名 · 回车保存 · Esc 取消'
  const label=document.createElement('label')
  label.append(editor)
  node.className='componentTitle'
  node.append(label)
  if(type&&type!==value){
    const caption=document.createElement('small')
    caption.textContent=type
    node.append(caption)
  }
  editor.onfocus=()=>editor.select()
  editor.onkeydown=e=>{
    e.stopPropagation()
    if(e.isComposing||e.keyCode===229)return
    if(e.key==='Escape'||e.key==='Enter'){
      e.preventDefault()
      if(e.key==='Escape')editor.value=value
      editor.blur()
    }
  }
  editor.onblur=e=>{
    const next=editor.value.trim()||value
    editor.value=next
    editor.scrollLeft=0
    if(next===value)return
    value=next
    if(output)(state.outputLabels??={})[id]=next
    else setComponentName(id,next)
    save()
    // Let the next command in the same menu receive the click before rebuilding.
    if(e.relatedTarget?.closest('.buildTools'))return
    clearBuild()
    rebuildBoard()
  }
}
function paintBuild(){
  equipment.querySelector('.buildTools')?.remove()
  if(selected&&!selected.isConnected){
    const {id,pack}=selected.dataset
    selected=[...equipment.querySelectorAll('[data-id],.packName,.packGrip')].find(k=>id?k.dataset.id===id:k.dataset.pack===pack)
  }
  const id=selected?.dataset.id
  revealSockets(targetSlot?.g.id||selected?.dataset.pack,id)
  equipment.querySelectorAll('.vacant').forEach(b=>{
    const g=findPack(b.dataset.pack),i=+b.dataset.slot
    b.classList.toggle('invalidDrop',!!channel(id)&&!fits(id,g,i))
    b.classList.toggle('dropHere',targetSlot?.g===g&&targetSlot.i===i)
  })
  if(!selected&&!targetSlot)return
  if(selected)selected.classList.add("picked")
  showLayoutGuides(selected||equipment.querySelector('.dropHere'))
  if(!showContext)return
  const tools=document.createElement('div')
  tools.className='buildTools'
  equipment.append(tools)
  const info=document.createElement('b')
  tools.append(info)
  function action(label,run,command='split'){
    const b=document.createElement('button')
    b.textContent=label
    b.dataset.command=command
    b.onclick=e=>{e.stopPropagation();tools.remove();showContext=false;run()}
    tools.append(b)
  }
  function done(){clearBuild();rebuildBoard()}
  if(targetSlot){
    const {g,i}=targetSlot
    menuTitle(info,g.id,'')
    const hint=document.createElement('div')
    hint.className='sourceKind'
    hint.textContent=slotsFor(g)[i]+' · 选择'+(g.shape==='trigger'?'轴或按键':recipe[g.shape].digital?'按键':'轴')+'填入'
    info.after(hint)
    action(g.members.some(Boolean)?'拆开组合':'删除空组合',()=>discardPack(g),g.members.some(Boolean)?'split':'remove')
  }else{
    const b=selected,pack=findPack(b.dataset.pack)
    b.classList.add('picked')
    menuTitle(info,id||pack.id,pack?recipe[pack.shape].name:componentState(id).title)
    if(pack){
      if(b.matches('.composite')&&pack.shape!=='trigger'){
        const sourceMenu=document.createElement('select')
        sourceMenu.ariaLabel='编辑来源'
        sourceMenu.add(new Option('编辑来源',''))
        const assign=document.createElement('optgroup'),release=document.createElement('optgroup')
        assign.label='填入或替换'
        release.label='移出来源'
        slotsFor(pack).forEach((slot,i)=>{
          const source=pack.members[i],other=oppositeSlot(pack,i)
          const shared=source&&other!=null&&source===pack.members[other]
          if(shared&&other<i)return
          const label=(shared?slot.slice(0,-1)+'±':slot)+' · '+(source?displayName(source):'空')
          assign.append(new Option(label,'set'+i))
          if(source)release.append(new Option(label,'del'+i))
        })
        sourceMenu.append(assign)
        if(release.childElementCount)sourceMenu.append(release)
        sourceMenu.onchange=()=>{
          const command=sourceMenu.value
          if(!command)return
          const i=Number(command.slice(3)),source=pack.members[i]
          if(command.startsWith('del')){
            if(!pack.members.some(k=>k&&k!==source)&&packBound(pack)){
              sourceMenu.value=''
              return layoutNotice('请先解除这个组合的行为绑定，再移出最后一个来源')
            }
            pack.members=pack.members.map(k=>k===source?null:k)
            delete pack.asButton
            done()
          }else{
            chooseReplacement(pack,i,b)
          }
        }
        tools.append(sourceMenu)
      }
      if(pack.shape==='trigger'&&pack.members[0]){
        const note=document.createElement('div')
        note.className='sourceKind'
        note.textContent='来源 · '+displayName(pack.members[0])+' / '+(axisSource(pack.members[0])?'轴':'按键')
        info.after(note)
      }
      if(pack.shape==='trigger'){
        responseOption(tools,pack,id,done)
        action('替换来源',()=>chooseReplacement(pack,0,b),'replace')
      }
      if(b.dataset.slot!=null)action('替换此键',()=>chooseReplacement(pack,+b.dataset.slot,b),'replace')
      if(b.dataset.slot!=null)action('移出此键',()=>{
        delete pack.asButton
        pack.members=pack.members.map(k=>k===id?null:k)
        done()
      },'release')
      const sources=[...new Set(pack.members.filter(Boolean))]
      const signed=b.matches('.rail.bidirectional')
      if(signed&&sources.length===1){
        action('拆为正负两根单向轴',()=>discardPack(pack,sources[0]))
      }
      const label=!sources.length?'删除空组合':!signed?'拆开组合':
        sources.length===1?'拆开组合 · 原双向轴':'拆开组合 · 两根单向轴'
      action(label,()=>discardPack(pack),sources.length?'split':'remove')
    }else{
      componentMenu(tools,b,action,done)
    }
  }
  if(inputKind()==='通用 HID'&&id==='触摸板'){
    const shapes={DSE:'矩形 · 16∶9',DS4:'矩形 · DS4',square:'方形',circle:'圆形'}
    propertySelect(tools,'形状',shapes,board().touchShape||'DSE',next=>{board().touchShape=next;done()})
  }
  // Keep the group and its dashed boundary clear of the edit menu.
  positionMenu(tools,equipment.querySelector('.layoutGuide.visible.activeGroup')||selected||equipment.querySelector('.dropHere'))
}
function restoreDefault(id){
  const state=board(),group=groupFor(id)
  if(group&&partialCluster(id))return
  if(id==='触摸板')delete state.touchShape
  const ids=clusters[group]?[group,...clusters[group]]:[id]
  for(const k of [...ids])if(state.halves?.includes(k)){
    state.halves=state.halves.filter(root=>root!==k)
    ids.push(...axisChildren(k))
  }
  state.open=state.open.filter(k=>k!==group)
  state.raw=state.raw?.filter(k=>!ids.includes(k))
  state.digital=state.digital?.filter(k=>!ids.includes(k))
  for(const k of ids){
    delete state.forms?.[k]
    delete state.facing?.[k]
    if(!state.bundles?.some(p=>p.members.includes(k)))state.single=state.single?.filter(v=>v!==k)
    delete state.labels[k];delete state.labels['split:'+k];delete state.offsets[k]
  }
  clearBuild()
  rebuildBoard()
}
function packBound(g){
  return Object.values(profile().bindings).some(v=>v.in.includes(g.id))
}
function discardPack(g,splitSource=null){
  if(packBound(g)){
    layoutNotice('请先解除此组合的行为绑定，再拆开组合')
    return
  }
  const source=equipment.querySelector('.packName[data-pack="'+g.id+'"]')
  clearBuild()
  const change=()=>{
    // Preserve previously learned combinations so they can be recalled later.
    if(Object.values(db.history).some(h=>h.in.includes(g.id)))
      (db.savedGroups??={})[g.id]={kind:inputKind(),group:structuredClone(g)}
    board().bundles=packs().filter(p=>p!==g)
    clampPage()
    delete board().offsets[g.id]
    rebuildBoard()
  }
  if(g.members.every(Boolean)&&recipe[g.shape].digital)separate(g.shape,change,source,g.members)
  else{
    change()
    if(splitSource){
      const returned=equipment.querySelector('[data-id="'+splitSource+'"]')
      if(returned)return splitAxis(splitSource,returned)
    }
    for(const b of equipment.querySelectorAll('[data-id]'))if(g.members.includes(b.dataset.id))popKey(b)
  }
}
function popKey(el){
  if(!matchMedia('(prefers-reduced-motion: reduce)').matches)
    el?.animate([{scale:.6,opacity:.25},{scale:1.1,offset:.7},{scale:1}],{duration:300})
}
function fillSlot(id,g,i){
  if(!fits(id,g,i)){
    const unit=componentState(id)
    const message={cluster:'请先拆分'+unit.title,trigger:'请先把扳机还原为 HID 单向轴',member:'请先从原组合移出这个来源',sensor:'传感器不能放入组合'}
    return layoutNotice(message[unit.role]||(recipe[g.shape].digital?'这里需要独立按键':unit.source==='full'?'双向轴需要同轴两端都可用':'这里需要独立轴'))
  }
  function apply(){
    const source=equipment.querySelector('[data-id="'+id+'"]')?.getBoundingClientRect()
    // Only free sources reach this point. Replacing a signed axis releases
    // both of its seats, without changing any other group or source offsets.
    const group=groupFor(id)
    if(group&&!board().open.includes(group))board().open.push(group)
    const full=channel(id)==='full'
    const displaced=g.members[i]
    if(g.shape==='trigger')delete g.asButton
    if(displaced)g.members=g.members.map(k=>k===displaced?null:k)
    g.members[i]=id
    const other=oppositeSlot(g,i)
    if(full&&other!==null)g.members[other]=id
    clearBuild()
    rebuildBoard()
    if(displaced)popKey([...equipment.querySelectorAll('[data-id]')].find(k=>k.dataset.id===displaced))
    if(!recipe[g.shape].digital){
      popKey(equipment.querySelector('.composite[data-pack="'+g.id+'"]'))
      if(axisSeats(g)&&g.members.includes(null))layoutNotice('中键选择或拖动下一根轴可继续组合')
      return
    }
    const el=equipment.querySelector('[data-pack="'+g.id+'"][data-slot="'+i+'"]')
    if(!el||!source||matchMedia('(prefers-reduced-motion: reduce)').matches)return
    const end=el.getBoundingClientRect(),unit=end.width/el.offsetWidth
    el.animate([{transform:'translate('+(source.x-end.x)/unit+'px,'+(source.y-end.y)/unit+'px)',opacity:.55},{transform:'none',opacity:1}],{duration:365,easing:'cubic-bezier(.2,.7,.25,1)'})
    if(g.members.every(Boolean))popKey(equipment.querySelector('.packName[data-pack="'+g.id+'"]'))
  }
  const {raw,group:native}=componentState(id)
  if(axisSign(id)||raw||native===g.shape||sticks.includes(native)&&axisSeats(g))return apply()
  const role=['LB','RB'].includes(id)?'肩键':native==='dpad'?'方向键':native==='face'?'面键':channel(id)==='button'?'按键':'轴'
  const d=popup('<b>'+escapeText(displayName(id))+'　'+role+' → '+recipe[g.shape].name+'</b><p>此操作只改变布局和输入用途，不会改变硬件能力。通常用于将通用 HID 通道还原为手柄的实际布局。</p><footer><button>取消</button><button class="primary">确认填入</button></footer>')
  d.querySelector('footer button').onclick=()=>d.close()
  d.querySelector('.primary').onclick=()=>{d.close();apply()}
}

equipment.addEventListener('change',e=>{
  if(e.target.matches('.buildSelect')){
    const shape=e.target.value
    e.target.value=''
    addPack(shape)
  }
})
function savedGroup(id){
  for(const p of [profile(),...db.profiles])for(const [kind,s] of Object.entries(p.layout?.boards||{})){
    const group=s.bundles?.find(g=>g.id===id)
    if(group)return {kind,group}
  }
  return db.savedGroups?.[id]
}
function ensureGroup(id){
  if(axisSource(id)&&!axisSign(id)&&groupFor(id)){
    const state=board(kindForPort(id)),group=groupFor(id)
    if(!state.open.includes(group))state.open.push(group)
  }
  if(axisSign(id)){
    const s=board(kindForPort(id)),root=parentAxis(id)
    if(!s.bundles?.some(g=>g.members.includes(root))){
      const anchor=equipment.querySelector('[data-id="'+root+'"]')
      if(s===board()&&anchor&&!s.halves?.includes(root))arrangeHalves(root,anchor)
      enableHalves(root,s)
    }
  }
  if(!id.startsWith('group-'))return true
  const source=savedGroup(id)
  if(!source)return false
  const {kind,group}=source,state=board(kind)
  if(state.bundles?.some(g=>g.id===id))return true
  const copy=structuredClone(group)
  copy.members=copy.members.map(k=>{
    if(!k||state.bundles?.some(g=>g.members.includes(k)||g.members.includes(parentAxis(k))))return null
    if(axisSign(k))enableHalves(parentAxis(k),state)
    else if(state.halves?.includes(k))return null
    return k
  })
  if(copy.shape==='trigger'&&!copy.members[0])delete copy.asButton
  ;(state.bundles??=[]).push(copy)
  state.page=Math.max(0,Math.floor((state.bundles.filter(g=>!g.position).length-1)/5))
  return true
}

const mouseNames=['左键','中键','右键']
const roleNames={bind:'绑定 / 解除',edit:'控件设置',tune:'调参'}
const mouseRoles=()=>db.mouseRoles||['bind','edit','tune']
const mouseHint=()=>[0,2,1].map(i=>mouseNames[i]+'　'+(mouseRoles()[i]==='edit'&&mode==='in'?'控件设置 / 拖动':roleNames[mouseRoles()[i]])).join('　　　')
let showContext=false
function positionMenu(menu,b){
  if(!b)return clearBuild()
  const r=b.getBoundingClientRect(),p=equipment.getBoundingClientRect(),scale=p.width/equipment.offsetWidth
  const w=menu.offsetWidth*scale,h=menu.offsetHeight*scale
  const seats=[...equipment.querySelectorAll('.vacant:not(.invalidDrop)')].filter(k=>k.offsetWidth).map(k=>k.getBoundingClientRect())
  const y=Math.max(8,Math.min(r.top-5*scale,innerHeight-h-10*scale))
  const gap=14*scale
  const options=[r.right+gap,r.left-w-gap,p.left-w-gap,p.right+gap].map(x=>Math.max(6,Math.min(innerWidth-w-9*scale,x)))
  const x=options.find(x=>(x>=r.right||x+w<=r.left)&&!seats.some(s=>s.right>x&&s.left<x+w&&s.top<y+h&&s.bottom>y))??options[0]
  menu.style.left=(x-p.left)/scale+'px'
  menu.style.top=(y-p.top)/scale+'px'
}
function editClick(b){
  const g=findPack(b.dataset.pack),i=b.hasAttribute('data-slot')?+b.dataset.slot:null
  if(targetSlot&&b.dataset.id&&b!==selected)return fillSlot(b.dataset.id,targetSlot.g,targetSlot.i)
  if(channel(selected?.dataset.id)&&b.matches('.vacant'))return fillSlot(selected.dataset.id,g,i)
  const same=selected===b
  clearBuild()
  if(same)return
  showContext=true
  if(b.matches('.vacant'))targetSlot={g,i}
  else selected=b
  paintBuild()
}
function slotAt(x,y){
  return document.elementsFromPoint(x,y).find(b=>equipment.contains(b)&&b.hasAttribute('data-slot')&&!drag.keys.includes(b))
}
function beginMove(){
  clearBuild()
  const b=drag.b,pad=b.closest('.pad')
  showLayoutGuides(b)
  const unit=b.dataset.pack||b.dataset.unit
  const source=channel(b.dataset.id)
  if(source)revealSockets(null,b.dataset.id)
  else if(b.matches('.instrumentSlot'))revealSockets(unit)
  const nodes=[...pad.querySelectorAll('button[data-unit],button[data-pack]')].filter(k=>k.offsetWidth&&!k.matches('.instrumentSlot,.packName,.packGrip'))
  const keys=nodes.filter(k=>(k.dataset.pack||k.dataset.unit)===unit)
  const plate=pad.querySelector(b.dataset.pack?'[data-base][data-pack="'+unit+'"]':'[data-base="'+unit+'"]:not([data-pack])')
  const rect=pad.getBoundingClientRect()
  const scale=rect.width/600
  // Sockets, handles and captions move with the device but aren't solid parts.
  const moving=b.dataset.pack?[...pad.querySelectorAll('button[data-pack="'+unit+'"]')]:keys
  Object.assign(drag,{source,unit,keys,moving,plate,rect,scale,bounds:keys.map(k=>k.getBoundingClientRect()),others:nodes.filter(k=>!keys.includes(k))})
  for(const key of moving)key.classList.add('movingKey')
  if(source)for(const slot of pad.querySelectorAll('[data-slot]')){
    if(!keys.includes(slot))slot.classList.toggle('invalidDrop',!fits(b.dataset.id,findPack(slot.dataset.pack),+slot.dataset.slot))
  }
}
function moveTo(e){
  const {b,rect,plate,bounds,scale}=drag
  const target=drag.source&&slotAt(e.clientX,e.clientY)
  if(drag.target)drag.target.classList.remove('dropHere')
  drag.target=target
  drag.valid=target&&fits(b.dataset.id,findPack(target.dataset.pack),+target.dataset.slot)
  document.body.style.cursor=target?(drag.valid?'copy':'not-allowed'):'grabbing'
  if(drag.valid)target.classList.add('dropHere')
  drag.delta=[e.clientX-drag.x,e.clientY-drag.y].map((n,i)=>{
    const [lo,hi]=i?['top','bottom']:['left','right']
    return Math.round(Math.min(rect[hi]-Math.max(...bounds.map(r=>r[hi])),Math.max(rect[lo]-Math.min(...bounds.map(r=>r[lo])),n))/scale)
  })
  const translate='translate('+drag.delta[0]+'px,'+drag.delta[1]+'px)'
  for(const key of drag.moving)key.style.transform=translate
  if(plate){
    const guide=layoutGuides.get(plate)
    if(guide)guide.style.translate=drag.delta.map(n=>n+'px').join(' ')
    if(!drag.original)drag.original=plate.getAttribute('transform')||' '
    plate.setAttribute('transform',drag.original+' translate('+drag.delta.join(' ')+')')
  }
}
function finishMove(cancel=false){
  const {b,unit,delta,keys,others,scale,plate,target,valid,original}=drag
  const bottomExtent=b.dataset.pack?Math.ceil(Math.max(...drag.bounds.map(r=>(r.bottom-drag.rect.top)/scale))-Number(b.dataset.cy)):0
  // Test the actual keys (and centre of a cross), not the empty corners
  // of the square SVG artboard. Use the same footprint with vacant seats.
  const solid=plate?.dataset.base==='face'?null:plate?.dataset.base==='dpad'?
    drag.moving.find(k=>k.matches('.packGrip')):plate
  const footprint=node=>{
    const r=node.getBoundingClientRect()
    const radius=node.matches('.stick,.face,.faceSlot,.gyro,.face-seat,[data-base="LS"],[data-base="RS"]')?Math.min(r.width,r.height)/2:0
    return {x:r.left+r.width/2,y:r.top+r.height/2,w:r.width/2,h:r.height/2,radius}
  }
  const moving=keys.concat(solid||[]).map(footprint),fixed=others.map(footprint)
  const overlaps=(x,y)=>moving.some(k=>fixed.some(o=>{
    const radius=k.radius+o.radius
    const dx=Math.abs(k.x+x*scale-o.x)-k.w-o.w
    const dy=Math.abs(k.y+y*scale-o.y)-k.h-o.h
    return radius?Math.hypot(Math.max(0,dx+radius),Math.max(0,dy+radius))<radius-2*scale:
      Math.max(dx,dy)<-4*scale
  }))
  const pack=findPack(unit)
  const place=pack&&(pack.position||+b.dataset.cy+delta[1]<360)
  const dy=place?Math.min(0,360-bottomExtent-Number(b.dataset.cy)-delta[1]):0
  let collision=!cancel&&!target&&overlaps(0,dy)
  delta[1]+=dy
  // Near a crowded edge, settle into a close free spot instead of jumping
  // all the way back to the tray. Never move the neighbouring controls.
  if(place&&collision){
    const {rect}=drag
    let best=25*25,shift
    for(let y=-24;y<=24;y+=2)for(let x=-24;x<=24;x+=2){
      const distance=x*x+y*y
      if(distance>=best||moving.some(k=>k.x+x*scale-k.w<rect.left||k.x+x*scale+k.w>rect.right||
        k.y+(y+dy)*scale-k.h<rect.top||k.y+(y+dy)*scale+k.h>rect.top+360*scale))continue
      if(!overlaps(x,y+dy)){shift=[x,y];best=distance}
    }
    if(shift){delta[0]+=shift[0];delta[1]+=shift[1];collision=false}
  }
  for(const key of drag.moving){key.style.transform='';key.classList.remove('movingKey')}
  if(plate){
    plate.setAttribute('transform',original)
    const guide=layoutGuides.get(plate)
    if(guide)guide.style.translate=''
  }
  document.body.style.cursor=''
  drag=null
  clearBuild()
  if(cancel)return
  if(target)return valid?fillSlot(b.dataset.id,findPack(target.dataset.pack),+target.dataset.slot):layoutNotice('此位置与当前控件不兼容')
  if(collision)return layoutNotice('位置重叠，已回到上次摆放的位置')
  const s=board(),from=s.offsets[unit]||s.offsets[groupFor(unit)]||[0,0]
  if(place){
    pack.position=[+b.dataset.cx+delta[0],+b.dataset.cy+delta[1]]
    delete s.offsets[unit]
    clampPage()
    return rebuildBoard()
  }
  s.offsets[unit]=delta.map((v,i)=>v+from[i])
  rebuildBoard()
}
const componentSelector='[data-id],.vacant,.packName,.packGrip'
equipment.addEventListener('mousedown',e=>{
  const b=e.target.closest(componentSelector)
  if(!b||e.button>2||separating)return
  e.preventDefault()
  const role=mouseRoles()[e.button]
  drag={b,role,button:e.button,x:e.clientX,y:e.clientY}
})
window.addEventListener('mousemove',e=>{
  if(!drag||drag.role!=='edit'||mode!=='in')return
  if(!drag.moving){
    if(Math.hypot(e.clientX-drag.x,e.clientY-drag.y)<5)return
    beginMove()
  }
  moveTo(e)
})
window.addEventListener('mouseup',e=>{
  if(!drag||drag.button!==e.button)return
  if(drag.moving)return finishMove()
  const {b,role}=drag
  drag=null
  if(!b.isConnected||e.target.closest(componentSelector)!==b)return
  if(mode==='in'&&(role==='edit'||targetSlot||selected&&b.matches('.vacant')))return editClick(b)
  if(!b.dataset.id){
    if(b.matches('.packGrip'))return editClick(b)
    if(b.matches('.packName')){
      editClick(b)
      return equipment.querySelector('.componentName')?.focus()
    }
    clearBuild();showContext=false;targetSlot={g:findPack(b.dataset.pack),i:+b.dataset.slot};paintBuild();return
  }
  clearBuild()
  if(mode==='out'&&keyDirections.shortcut(b.dataset.id,role==='bind'&&e.shiftKey?'tune':role))return
  if(role==='edit'&&mode==='out'){
    const menu=document.createElement('div')
    menu.className='buildTools'
    const id=b.dataset.id
    menu.innerHTML='<b></b>'
    menuTitle(menu.firstChild,id,id.split(' / ')[0],true)
    if(layout().outputLabels?.[id])menu.insertAdjacentHTML('beforeend','<button data-command="reset">恢复名称</button>')
    equipment.append(menu);positionMenu(menu,b)
    if(!menu.querySelector('button'))return
    menu.lastChild.onclick=()=>{delete layout().outputLabels?.[id];clearBuild();rebuildBoard()}
    return
  }
  if(role==='bind'&&!e.shiftKey)bind(mode,b.dataset.id)
  else inspect(b)
})
equipment.addEventListener('click',e=>{
  const b=e.target.closest('button')
  if(!b)return
  if(b.dataset.page){
    const pages=Math.ceil(pendingPacks().length/5)
    board().page=((board().page||0)+Number(b.dataset.page)+pages)%pages
    clearBuild();rebuildBoard()
  }else if(b.matches(componentSelector)&&e.detail)e.stopPropagation()
},true)
for(const event of ['contextmenu','auxclick'])equipment.addEventListener(event,e=>{
  if(e.target.closest(componentSelector)||drag)e.preventDefault()
})
function cancelGesture(){
  if(drag?.moving)finishMove(true)
  else drag=null
  clearBuild()
}
document.addEventListener('mousedown',e=>{
  if(document.activeElement?.matches('.componentName')&&!e.target.closest('.buildTools'))document.activeElement.blur()
  if(!e.target.closest('.buildTools,.inlineName,#equipment [data-id],#equipment .vacant,#equipment .packName,#equipment .packGrip'))clearBuild()
},true)
document.addEventListener('keydown',e=>{
  if(e.target.matches?.('.componentName'))return
  // The customizable picker dispatches keys from its options. Leave its
  // built-in navigation intact without turning the action dial underneath.
  if(e.target.closest?.('.buildTools')&&(e.key.startsWith('Arrow')||
    (e.key==='Escape'&&CSS.supports('selector(:open)')&&e.target.closest('select')?.matches(':open')))){
    e.stopImmediatePropagation()
    return
  }
  if(e.key==='Escape'&&(selected||targetSlot||drag||equipment.querySelector('.buildTools'))&&!document.querySelector('dialog[open],.inlineName')){
    e.stopImmediatePropagation();cancelGesture()
  }
},true)
window.addEventListener('blur',()=>{if(drag)cancelGesture()})
window.addEventListener('resize',cancelGesture)

