function setupStickFocus(b){
  const name=partLabel(b.dataset.id)
  detail.classList.add('depthFocus','gyroFocus','buttonFocus','axisFocus','stickFocus')
  detail.setAttribute('aria-label','输入 · '+name)
  const dial='<canvas tabindex="0" role="slider" title="上下拖动或滚轮调节，Shift 精调"></canvas>'
  const field=(label,unit)=>'<div class="poseParam">'+(unit==='°'?dial:'')+'<span>'+label+'</span><label><input type="number" aria-label="'+label+'">'+unit+'</label></div>'
  const grip=label=>'<div class="grip47" role="slider" tabindex="0" aria-label="'+label+'推子"><svg aria-hidden="true" viewBox="-25 -18 32 39">'+rangeGripArt+'</svg></div>'
  detail.innerHTML=`
  <div class="gyroDesk">
    <div class="gyroTitle" data-default="${name===b.dataset.id||name===b.textContent.trim()}">${escapeText(name)}</div>
    <button id="bind"></button>
    <div class="gyroActions"><span>双轴组合</span><button id="back">返回　Esc</button></div>
    <nav class="stickFlow chain" aria-label="双轴信号流程">
      <div class="stage"><button data-view="raw"><svg viewBox="0 0 16 16" fill="currentColor"><path d="M0 6h2v4H0zm4-5h2v14H4zm4 2h2v10H8zm4 3h2v4h-2z"/></svg>原始双轴</button></div>
      <div class="stage shapeStage"><button data-view="shape">${stickIcon('whole')}二维整形</button><button class="bypass shapeSwitch" aria-label="二维整形总开关"><i></i></button></div>
      <div class="stage"><button data-view="region">${stickIcon('sector')}区域划分</button></div>
    </nav>
    <section class="buttonRig" aria-label="双轴调节">
      <div class="keyScope">
        <div class="stickMeters">
          <svg viewBox="0 0 20 20" width="22" height="22" fill="none" stroke="var(--signal)" stroke-width="2"><path d="M0 10h5V6h2V3h2v9h2v5h2v-7h2V7h2v3h3"/></svg>
          <div>行程<output></output></div><div>角度<output></output></div><div>方向<output></output></div>
          <button class="keyPlay">演示</button>
        </div>
        <div class="stickScreen">
          <svg class="stickPlot" viewBox="-200 -200 400 400" aria-label="拖动方块调节行程和角度">
            <g class="stickGrid"></g><defs>
              <pattern id="stickStripes" width="7" height="7" patternTransform="rotate(45)" patternUnits="userSpaceOnUse"><path d="M0 0V7" stroke="var(--memory)" stroke-width="2"/></pattern>
              <clipPath id="stickSelection"><path/></clipPath>
            </defs>
            <g class="stickOverlay" clip-path="url(#stickActive)" pointer-events="none"></g><g class="stickGhost"></g><g class="stickArt"></g><path class="stickOverlap" clip-path="url(#stickSelection)" fill="url(#stickStripes)" pointer-events="none"/>
            <path class="stickLit" pointer-events="none"/>
            <circle class="processedDot" r="5" pointer-events="none"/><polyline class="stickTrail" pointer-events="none"/><g class="stickPoint" pointer-events="none"><line/><circle r="6"/></g>
          </svg>
          <div class="stickExtent"></div>
          <div class="stickStrength"></div><div class="stickLegend" hidden></div>
        </div>
        <p class="stickGuide"></p>
        <div class="keyFoot"><span role="status"></span><button class="stickReset">复位角度</button><span class="stickName"></span></div>
      </div>
      ${stickShapeMarkup(`
        <section class="axisRotate"><h3>整体偏移</h3>${field('整体偏移角','°')}</section>
        <section class="axisFlip">${axisPolarity.pair('data-correction')}</section>
        <div class="calTools directionTools"><div><button data-correction="swap">交换 XY</button><button class="directionReset">复位方向</button></div></div>`)}
      <div class="rawRack">
        <div class="keyListTitle"><b>双轴监看</b><button class="clearTrail">清除轨迹</button></div>
        <section><h3>实时位置</h3><div class="stickXY rawXY">${['X','Y'].map(k=>'<div><b>'+k+'</b><i></i><output>0%</output></div>').join('')}</div></section>
        <section><h3>最大行程</h3><div class="peaks">${['上','右','下','左'].map(k=>'<div><b>'+k+'</b><i></i><output>0%</output></div>').join('')}</div></section>
        <div class="calTools">
          <div><button class="calStart"></button><button class="calReset">恢复默认</button></div>
          <p class="calNote" role="status"></p>
        </div>
      </div>
      <div class="stickRack">
        <div class="keyTrace">
          <div class="keyListTitle"><b>映射范围</b>
        <div class="stickAdd"><button class="addBand" aria-expanded="false">＋ 添加区域</button>
          <div class="stickChoices" hidden>${['whole','inner','outer','four','eight','sector'].map(k=>'<button data-add="'+k+'">'+stickIcon(k)+stickNames[k]+(k==='eight'?' · 方向重叠':'')+'</button>').join('')}</div>
        </div>
          </div>
          <div class="bandList"></div>
        </div>
        <div class="keyControls">
          <div class="bandFields">${field('起点','%')}${field('终点','%')}</div>
          <div class="travelScale">
            <div class="range49"><div class="faderTrack"><i></i></div>${grip('起点')}${grip('终点')}</div>
            <div class="scaleTicks" aria-hidden="true"><span>0</span><span>25</span><span>50</span><span>75</span><span>100</span></div>
          </div>
          <div class="keyOption"><b>快速选取</b><div class="keyGroup"></div></div>
          <div class="stickAngles">${field('起始角','°')}${field('终止角','°')}</div>
          <div class="angleScale" hidden>
            <div class="range49"><div class="faderTrack"><i></i></div>${grip('起始角')}${grip('终止角')}</div>
            <div class="bearings scaleTicks"><span>0°</span><span>90°</span><span>180°</span><span>270°</span><span>360°</span></div>
          </div>
          <div class="stickXY mappedXY" hidden>${['X','Y'].map(k=>'<div><b>'+k+'</b><i></i><output>0%</output></div>').join('')}</div>
        </div>
      </div>
    </section>
  </div><button id="press" class="stickHit movement" aria-label="拖动测试 ${escapeText(name)}"></button>`
}
function stickIcon(kind){
  if(kind==='inner'||kind==='outer')kind='ring'
  const lines={whole:'M10 2v5m0 6v5M2 10h5m6 0h5',ring:'M6 10a4 4 0 1 0 8 0a4 4 0 1 0-8 0',sector:'M4 4l6 6 6-6',four:'M4 4l12 12M16 4L4 16',eight:'M4 4l12 12M16 4L4 16M10 2v16M2 10h16'}
  return '<svg viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true"><circle cx="10" cy="10" r="8"/><path d="'+lines[kind]+'"/></svg>'
}
// One geometry for full sticks and both types of incomplete travel.
function stickXY(angle,r){
  const a=angle*Math.PI/180
  return [Math.sin(a)*r,-Math.cos(a)*r]
}
function stickArc(a,w,r,reverse=false){
  if(!r)return 'L0 0'
  const step=reverse?-1:1
  const arc=end=>'A'+r+' '+r+' 0 0 '+(+!reverse)+' '+stickXY(end,r)
  return arc(a+step*w/2)+arc(a+step*w)
}
function stickArea(a,w,l,h){
  return 'M'+stickXY(a,h)+stickArc(a,w,h)+'L'+stickXY(a+w,l)+stickArc(a+w,w,l,true)+'Z'
}
// Build only the reachable arc. Keep the SVG coordinate system in device
// units, so pointer conversion, shaping and the live trace share one origin.
function stickGrid(plot,{start,span}){
  const full=span===360
  const xs=[0],ys=[0]
  let grid='',axes='',ticks='',labels=''
  for(let i=1;i<=4;i++){
    const r=i*40
    grid+='<path d="M'+stickXY(start,r)+stickArc(start,span,r)+'"/>'
  }
  for(let n=0;n<=(full?span-5:span);n+=5){
    const a=start+n
    ticks+='<path transform="rotate('+a+')" d="M0 -165v-'+(a%45===0?10:a%15===0?6:3)+'" class="'+(a%45?'':'major')+'"/>'
    if(a%90)continue
    const [x,y]=stickXY(a,188)
    xs.push(Math.round(x));ys.push(Math.round(y))
    axes+='<path d="M0 0L'+stickXY(a,160)+'" class="'+(!full&&(n===0||n===span)?'edge':'')+'"/>'
    labels+='<text x="'+x+'" y="'+(y+6)+'">'+stickDirections[stickTurn(a)/45]+'</text>'
  }
  const cx=(Math.max(...xs)+Math.min(...xs))/2,cy=(Math.max(...ys)+Math.min(...ys))/2
  const size=span===90?242:400
  const wide=span===180&&cy!==0,height=wide?300:size
  plot.setAttribute('viewBox',[cx-size/2,cy-height/2,size,height].join(' '))
  plot.dataset.span=span
  plot.classList.toggle('wide',wide)
  plot.querySelector('.stickGrid').innerHTML='<defs><clipPath id="stickActive"><path d="'+stickArea(start,span,0,160)+'"/></clipPath></defs>'+grid+axes+ticks+labels
}
function stickArt(row,domain,projection,group,index){
  const {spec:s,outline}=row
  const l=s.lo,h=s.hi,a=s.start??domain.start,w=s.width??domain.span
  const {ray,grip:handle}=projection
  const arc=r=>projection.arc(a,w,r)
  const path=(d,key)=>scopeArt.edge(d)+'<path class="grabLine" data-drag="'+key+'" d="'+d+'"/>'
  const square=(angle,r,key,cls='')=>'<g transform="translate('+handle(angle,r).join(' ')+')" data-drag="'+key+'" class="stickHandle '+cls+'"><rect x="-13" y="-13" width="26" height="26" fill="transparent"/>'+scopeArt.grip(!cls)+'</g>'
  let art='<g clip-path="url(#stickActive)"><path class="activeZone" data-drag="'+(s.width?'rotate':'band')+'" d="'+outline+'"/>'
  if(projection.split&&h===100){
    // The effective 100% contour can lie beyond the hardware. Draw only
    // the part of the physical rim covered by this region.
    const clip='stickRim'+index
    art+='<defs><clipPath id="'+clip+'"><path d="'+outline+'"/></clipPath></defs>'+
      '<g clip-path="url(#'+clip+')">'+scopeArt.ring(0,0,160,160)+'<circle r="160" class="grabLine" data-drag="hi"/></g>'
  }else art+=path(arc(h),'hi')
  if(l||projection.hasDead)art+=path(arc(l),'lo')
  let handles=''
  if(s.width&&!group){
    for(const [angle,k] of [[a,'end'],[a+w,'start']]){
      art+=path(ray(angle,l,h),k)
      handles+=square(angle,w<18||w>342?(k==='start'?100:78):Math.max(h,48),k,'angle')
    }
  }
  if(group)art+=path(ray(a,l,h),'end')+path(ray(a+w,l,h),'start')
  const axis=s.width?a+w/2:domain.span===360?90:domain.start+w/2
  const [x,y]=handle(axis,l),[u,v]=handle(axis,h)
  const innerAxis=Math.hypot(x-u,y-v)<22&&w>40?axis-20:axis
  return art+'</g>'+handles+square(axis,h,'hi')+square(innerAxis,l,'lo')
}

function connectStickFocus(button,press,exit,fitKey){
  const id=button.dataset.id,range=button.axisRange||[-1,1,-1,1],domain=stickDomain(range)
  const draftKey=JSON.stringify([inputKind(),id,range])
  const q=s=>detail.querySelector(s)
  const link=q('#bind'),plot=q('.stickPlot'),list=q('.bandList'),play=q('.keyPlay'),fader=q('.range49')
  const motion=stickMotion(plot)
  // Direct adjustments always take priority over the transition.
  const interrupt=e=>{
    if(!e.target.closest('[data-view],[data-param],[data-form],.rotary-handle27'))motion.stop()
  }
  for(const type of ['pointerdown','keydown','wheel','input'])detail.addEventListener(type,interrupt,true)
  const add=q('.addBand'),choices=q('.stickChoices'),foot=q('.keyFoot span')
  const fields=[...detail.querySelectorAll('.stickRack .poseParam input')],handles=[...fader.querySelectorAll('.grip47')]
  let scaleStart=0
  const degrees=q('.angleScale .range49'),pointers=[...degrees.querySelectorAll('.grip47')]
  const meters=[...detail.querySelectorAll('.stickMeters output')]
  const point=q('.stickPoint'),line=point.querySelector('line'),dot=point.querySelector('circle')
  const lit=q('.stickLit'),strength=q('.stickStrength')
  let rows=stickExpand(structuredClone(profile().stickDrafts?.[draftKey]||[]),domain).map(spec=>({spec}))
  const viewButtons=[...detail.querySelectorAll('.stickFlow [data-view]')]
  const rawRack=q('.rawRack'),rack=q('.stickRack'),controls=q('.keyControls')
  const trail=q('.stickTrail'),points=[],peaks=[0,0,0,0]
  const isWhole=row=>row.spec.kind==='whole'
  let projection
  const collapsed=new Set(),headers=new Map()
  let groupMode=false,orienting=false
  const isDirection=()=>stage==='shape'&&orienting
  let stage='region',selected,drag,frame,demo=null,last='',shape
  const calibration=stickCalibration(q,button,draftKey,range,()=>{
    last=''
    updateDomain()
    if(isDirection())drawDirection()
  })
  // A partial stick can change quadrants. Keep every displayed endpoint
  // relative to the reachable arc, including the two sides of a shared seam.
  function updateDomain(){
    const on=stage==='region'?rowShape(selected).on:shape.on
    Object.assign(domain,stickDomain(calibration.bounds(true,on)))
    if(domain.span===360)return
    const reflected=on&&calibration.mirrored()
    for(const {spec:s} of rows){
      if(!s.width)continue
      const previous=s.arcOrigin??domain.start
      const flip=previous!==domain.start&&s.arcReflected!=null&&s.arcReflected!==reflected
      s.width=Math.min(s.width,domain.span)
      const offset=stickClamp(stickTurn(s.start-previous),0,domain.span-s.width)
      s.start=domain.start+(flip?domain.span-offset-s.width:offset)
      if(s.direction!=null&&previous!==domain.start){
        const d=stickTurn(s.direction*45-previous)
        s.direction=stickTurn(domain.start+(flip?domain.span-d:d))/45
      }
      s.arcOrigin=domain.start
      s.arcReflected=reflected
    }
  }
  const shapes=new Map()
  const rowShape=row=>shapes.get(row?.owner)||shape
  const shapeRack=q('.shapeRack')
  const showShape=stickShaper(q,plot,domain,value=>{
    const p=settingsFor('in',id)
    p.stickShape=value
    rememberSettings('in',id,p)
    save();last=''
    if(stage==='region'||stage==='shape')build()
  },on=>{orienting=on;build()},motion)
  const indexOf=r=>r.owner?db.names.findIndex((_,i)=>profile().bindings[i]===r.owner):-1
  const bound=()=>profile().bindings[current]?.in.includes(id)
  function sync(){
    shape=stickShapeFor(settingsFor('in',id))
    Object.assign(domain,stickDomain(calibration.bounds(true,shape.on)))
    shapes.clear()
    rows=rows.filter(r=>!r.owner||indexOf(r)>=0&&r.owner.in.includes(id))
    db.names.forEach((_,i)=>{
      const owner=profile().bindings[i]
      if(!owner?.in.includes(id))return
      shapes.set(owner,i===current?shape:stickShapeFor(settingsFor('in',id,i)))
      if(rows.some(r=>r.owner===owner))return
      const p=settingsFor('in',id,i)
      const specs=p.stickRanges?.length?p.stickRanges:[stickSpec('whole',domain,p.threshold)]
      // Rendering another orientation must not edit a stored binding.
      for(const spec of stickExpand(structuredClone(specs),domain))rows.push({owner,spec})
    })
    // Only seed a new layout. An explicitly empty list is a saved choice.
    if(!rows.length&&!profile().stickDrafts?.[draftKey])rows.push({spec:stickSpec('whole',domain)})
    // Reassemble batch order even when different actions own its sectors.
    const order=new Map()
    for(const r of rows)if(r.spec.batch&&!order.has(r.spec.batch))order.set(r.spec.batch,order.size)
    const rank=r=>r.spec.kind==='whole'?-1:order.get(r.spec.batch)??order.size
    rows.sort((a,b)=>rank(a)-rank(b)||(a.spec.direction??0)-(b.spec.direction??0))
    if(!rows.includes(selected)){
      groupMode=false
      selected=rows.find(r=>indexOf(r)===current)||rows[0]

    }
  }
  function writeOwner(i){
    const specs=rows.filter(r=>r.owner===profile().bindings[i]).map(r=>r.spec)
    if(!specs.length)return
    const p=settingsFor('in',id,i)
    p.stickRanges=structuredClone(specs)
    p.stickShape=i===current?shape:shapes.get(profile().bindings[i])||stickShapeFor(p)
    rememberSettings('in',id,p,i)
  }
  function saveDrafts(){
    const drafts=profile().stickDrafts??={}
    drafts[draftKey]=structuredClone(rows.filter(r=>!r.owner).map(r=>r.spec))
    save()
  }
  function commit(){
    const changed=selected.spec.linked?siblings():[selected]
    for(const i of new Set(changed.filter(r=>r.owner).map(indexOf)))writeOwner(i)
    saveDrafts()
  }
  function drawDirection(){
    const partial=domain.span<360
    const angle=partial?domain.start+domain.span/2:calibration.angle()
    stickGrid(plot,domain)
    q('.stickArt').innerHTML='<g transform="rotate('+angle+')"><path d="M0 0V-143M-10 -133L0 -143L10 -133"/><g class="stickHandle"><rect x="-17" y="-172" width="34" height="34" fill="transparent"/><g transform="translate(0 -156)">'+scopeArt.grip()+'</g></g></g>'
    q('.stickName').textContent='方向校正'
    q('.stickGuide').textContent=shape.on?(partial?'拖动粉色方块，每次旋转 90°':'拖动粉色方块调整偏移　·　白点为方向校正前位置'):'二维整形已关闭　·　方向校正已绕过'
    last=''
  }
  function openStage(next){
    if(stage===next)return
    motion.change(()=>{
      stage=next
      reset();menu(false);build()
      monitor(button.stickX||0,button.stickY||0)
    })
  }
  const flow=q('.stickFlow')
  flow.addEventListener('keydown',e=>navigateInstrumentStages(e,flow))
  for(const item of viewButtons)item.onclick=()=>openStage(item.dataset.view)
  q('.clearTrail').onclick=()=>{points.length=0;peaks.fill(0);last=''}
  function menu(on){
    choices.querySelector('[data-add=whole]').hidden=rows.some(isWhole)
    choices.hidden=!on
    add.setAttribute('aria-expanded',String(on))
  }
  add.onclick=()=>menu(choices.hidden)
  q('.buttonRig').addEventListener('pointerdown',e=>{if(!e.target.closest('.stickAdd'))menu(false)})
  choices.onclick=e=>{
    const kind=e.target.closest('[data-add]')?.dataset.add
    if(!kind)return
    const frame=domain.span<360?{arcOrigin:domain.start,arcReflected:shape.on&&calibration.mirrored()}:{}
    groupMode=false
    if(kind==='four'||kind==='eight'){
      const added=stickPreset(kind,domain).map(spec=>({spec:{...spec,...frame}}))
      if(!added.length)return
      rows.push(...added)
      selected=added[0];groupMode=true
      menu(false);saveDrafts();build()
      return
    }
    selected={spec:{...stickSpec(kind,domain),...frame}}
    if(kind==='sector'){
      const s=selected.spec
      for(let i=0;i<domain.span/s.width;i++){
        if(!rows.some(r=>r.spec.width&&stickTurn(r.spec.start)===stickTurn(s.start)))break
        const next=s.start+s.width
        s.start=domain.span===360?stickTurn(next):next+s.width<=domain.start+domain.span?next:domain.start
      }
    }
    if(kind==='whole')rows.unshift(selected)
    else rows.push(selected)
    menu(false);saveDrafts();build()
  }
  const siblings=()=>rows.filter(r=>selected.spec.batch&&r.spec.batch===selected.spec.batch)
  // A stage change can resize the list again after the dial rack is mounted.
  // Keep an expanded group in view without moving the surrounding dialog.
  function fitDirectionGroup(){
    if(stage!=='region'||!selected?.spec.linked||!selected.el?.isConnected||selected.el.hidden)return false
    const first=selected.header.offsetTop,last=siblings().at(-1).el
    const bottom=last.offsetTop+last.offsetHeight+4
    if(bottom-first>list.clientHeight)return false
    list.scrollTop=Math.min(first,Math.max(list.scrollTop,bottom-list.clientHeight))
    return true
  }
  const listResize=new ResizeObserver(fitDirectionGroup)
  listResize.observe(list)
  const groupSpecs=()=>siblings().map(r=>r.spec)
  const previewRows=()=>groupMode?siblings():[selected]
  function dropOwner(owner,i){
    if(rows.some(r=>r.owner===owner))writeOwner(i)
    else{
      owner.in=owner.in.filter(v=>v!==id)
      owner.clearedin=!owner.in.length
    }
  }
  function bindDirections(){
    const wasBound=bound(),items=previewRows(),free=items.filter(r=>!r.owner)
    if(groupMode&&free.length){
      for(const r of free)r.owner=active()
    }else if(items.every(r=>indexOf(r)===current)){
      for(const r of items)delete r.owner
    }else if(!groupMode){
      const old=selected.owner,i=indexOf(selected)
      selected.owner=active()
      if(old)dropOwner(old,i)
    }else return
    const remains=rows.some(r=>indexOf(r)===current)
    if(remains)writeOwner(current)
    saveDrafts()
    if(!!wasBound!==remains)bind('in',id)
    else render()
  }
  link.onclick=()=>{
    if(selected.spec.linked)return bindDirections()
    const remove=indexOf(selected)===current,wasBound=bound()
    if(remove)delete selected.owner
    else{
      const spec=selected.spec
      const old=rows.find(r=>indexOf(r)===current&&spec.kind==='whole'&&r.spec.kind==='whole')
      if(old)delete old.owner
      if(selected.owner){
        selected={spec:structuredClone(spec)}
        if(spec.batch)selected.spec.batch=crypto.randomUUID()
        rows.push(selected)
      }
      selected.owner=active()
    }
    const remains=rows.some(r=>indexOf(r)===current)
    if(remains)writeOwner(current)
    saveDrafts()
    if(!!wasBound!==remains)bind('in',id)
    else render()
  }
  function removeRegion(row){
    const i=indexOf(row),at=rows.indexOf(row)
    rows.splice(at,1)
    if(selected===row)selected=rows[Math.min(at,rows.length-1)]
    if(row.owner)dropOwner(row.owner,i)
    saveDrafts()
    if(row.owner)render()
    else build()
  }
  function groupHeading(items){
    const item=items[0],s=item.spec
    const owner=item.owner&&items.every(r=>r.owner===item.owner)?item.owner:null
    const count=items.filter(r=>r.owner).length
    const lane=document.createElement('div')
    const folded=collapsed.has(s.batch)
    const chosen=(groupMode||folded)&&s.batch===selected.spec.batch
    headers.set(s.batch,lane)
    lane.className='keyLane groupHeader'+(chosen?' editing':'')+(owner?' assigned':'')
    lane.innerHTML='<button class="laneName" aria-current="'+chosen+'"><b>'+stickIcon(s.preset)+stickNames[s.preset]+'</b><span></span></button>'
    if(folded&&chosen&&!groupMode)lane.querySelector('b').append(' · '+stickDirections[selected.spec.direction]+'区')
    lane.querySelector('span').textContent=owner?db.names[indexOf(item)]:count?count+' / '+items.length+' 已绑定':'未绑定'
    lane.firstChild.onclick=()=>{selected=item;groupMode=true;build()}
    if(!count){
      const remove=document.createElement('button')
      remove.className='removeBand'
      remove.textContent='×'
      remove.setAttribute('aria-label','删除'+stickNames[s.preset]+'区域')
      remove.onclick=()=>{
        rows=rows.filter(r=>r.spec.batch!==s.batch)
        if(items.includes(selected)){selected=rows[0];groupMode=false}
        saveDrafts();build()
      }
      lane.append(remove)
    }
    const fold=document.createElement('button')
    fold.className='foldDirections'
    fold.ariaExpanded=String(!folded)
    fold.setAttribute('aria-label',(folded?'展开':'折叠')+stickNames[s.preset])
    fold.onclick=()=>{
      const top=list.scrollTop
      if(folded)collapsed.delete(s.batch)
      else collapsed.add(s.batch)
      build()
      list.scrollTop=top
      headers.get(s.batch).querySelector('.foldDirections').focus({preventScroll:true})
    }
    lane.prepend(fold)
    list.append(lane)
    for(const r of items)r.header=lane
  }
  function build(){
    const raw=stage==='raw',preview=stage!=='region'
    updateDomain()
    const bounds=raw?stickDomain(range):domain
    stickGrid(plot,bounds)
    q('.stickExtent').textContent=bounds.span+'°'
    for(const b of viewButtons)b.ariaPressed=String(b.dataset.view===stage)
    rawRack.hidden=!raw;shapeRack.hidden=stage!=='shape';rack.hidden=preview;link.hidden=preview
    q('.buttonRig').dataset.stage=isDirection()?'direction':stage
    menu(false)
    q('.stickOverlay').replaceChildren()
    q('.stickLegend').hidden=true
    controls.hidden=!selected
    if(preview||!selected){
      q('.stickReset').hidden=true
      q('.stickName').textContent=raw?'原始双轴':'二维整形'
      q('.stickGuide').textContent='拖动左侧摇杆，或操作手柄查看轨迹'
      for(const k of ['.stickArt','.stickGhost'])q(k).replaceChildren()
      q('.stickOverlap').removeAttribute('d')
      last=''
    }
    showShape(shape)
    if(isDirection())drawDirection()
    if(preview)return
    link.hidden=!selected
    if(!selected?.spec.linked)groupMode=false
    if(!selected){
      list.replaceChildren()
      q('.stickName').textContent=''
      q('.stickGuide').textContent='添加区域后，可在图上调整范围。'
      return
    }
    const offset=list.scrollTop
    list.replaceChildren()
    headers.clear()
    for(const row of rows){
      if(row.spec.linked&&!headers.has(row.spec.batch)){
        groupHeading(rows.filter(r=>r.spec.batch===row.spec.batch))
      }
      const lane=document.createElement('div')
      row.el=lane
      lane.className='keyLane'+(row.owner?' assigned':'')+(!groupMode&&row===selected?' editing':'')+(row.spec.linked?' directionChild':'')
      const spec=row.spec
      if(spec.batch)lane.dataset.direction=spec.direction
      lane.hidden=collapsed.has(spec.batch)
      const deletable=!spec.linked&&(!row.owner||isWhole(row))
      lane.innerHTML='<button class="laneName" aria-current="'+(!groupMode&&row===selected)+'"><b>'+stickIcon(spec.kind)+'<em></em></b><span></span></button>'+
        (deletable?'<button class="removeBand" aria-label="删除区域">×</button>':'')
      lane.querySelector('span').textContent=row.owner?db.names[indexOf(row)]:'未绑定'
      lane.querySelector('.laneName').onclick=()=>{selected=row;groupMode=false;build()}
      if(deletable){
        const remove=lane.lastChild
        remove.title=row.owner?'删除整体并解除该区域与「'+db.names[indexOf(row)]+'」的绑定':'删除'+stickNames[spec.kind]
        remove.setAttribute('aria-label',remove.title)
        remove.onclick=()=>removeRegion(row)
      }
      list.append(lane)
      label(row)
    }
    list.scrollTop=offset
    const viewShape=rowShape(selected)
    projection=stickProjection(viewShape,domain)
    q('.stickOverlay').innerHTML=stickOverlay(viewShape)
    const legend=q('.stickLegend')
    const format=pair=>viewShape.form==='圆形'?pair[0]+'%':'<b>X '+pair[0]+'%</b><b>Y '+pair[1]+'%</b>'
    const active=(pair,lower=[0,0])=>viewShape.on&&pair.some((v,i)=>(!i||viewShape.form!=='圆形')&&v>lower[i])
    const core=active(viewShape.dead),soft=active(viewShape.end,viewShape.dead)
    legend.hidden=!core&&!soft
    legend.innerHTML=(core?'<span>死区 '+format(viewShape.dead)+'</span>':'')+
      (soft?'<span class="soft">缩减至 '+format(viewShape.end)+'</span>':'')
    const target=groupMode||selected.el.hidden?selected.header:selected.el
    const s=selected.spec,items=previewRows(),same=items.every(r=>indexOf(r)===current)
    link.ariaPressed=String(same)
    link.hidden=groupMode&&!same&&items.every(r=>r.owner)
    const replace=!same&&rows.some(r=>indexOf(r)===current&&s.kind==='whole'&&r.spec.kind==='whole')
    link.textContent=(same?'解除绑定':replace?'替换范围':s.linked&&selected.owner&&!groupMode?'改绑到':groupMode&&items.some(r=>r.owner)?'其余绑定到':'绑定到')+'「'+db.names[current]+'」'
    const title=stickNames
    q('.stickName').textContent=groupMode?title[s.preset]:s.batch?stickDirections[s.direction]+'区':title[s.kind]
    q('.stickGuide').textContent=groupMode?(s.preset==='eight'?'斜纹区同时触发两个方向　·　点选下级方向可单独调整':'相邻方向共用分界线　·　点选下级方向可单独调整'):
      s.linked?(s.preset==='eight'?'上方 0°，逆时针　·　先缩小重叠，贴合后相邻方向补位':'上方 0°，逆时针　·　拖动白点调节相邻方向的分界线'):s.batch?'点选区域　·　拖动旋转　·　白点调角度，粉点调行程　·　斜纹表示重叠':
      s.width?'拖动区域旋转　·　白色方块调角度　·　粉色方块调行程':
      s.kind==='whole'?'拖动粉色方块调节有效行程':'拖动圆环移动范围　·　与其他区域重叠时可同时触发'
    const angles=!!s.width
    q('.keyOption').hidden=angles||isWhole(selected)
    q('.stickAngles').hidden=!angles
    q('.stickAngles').classList.toggle('angleFields',!groupMode)
    q('.angleScale').hidden=groupMode||!angles
    q('.stickReset').hidden=!angles
    q('.stickReset').textContent=s.linked?'复位方向组':'复位角度'
    fields[2].closest('.poseParam').hidden=groupMode&&domain.span!==360
    fields[3].closest('.poseParam').hidden=groupMode&&s.preset==='four'
    if(groupMode&&domain.span!==360&&s.preset==='four')q('.stickAngles').hidden=true
    q('.mappedXY').hidden=angles
    if(!angles&&!isWhole(selected)){
      const presets=[['内环',0,35],['中环',35,75],['外环',75,100]]
      q('.keyGroup').replaceChildren(...presets.map(([text,lo,hi])=>{
        const b=document.createElement('button')
        b.textContent=text;b.onclick=()=>{Object.assign(s,{lo,hi});draw();commit()}
        return b
      }))
    }
    // The list height depends on which controls are visible below it.
    draw()
    if(!fitDirectionGroup())target.scrollIntoView({block:'nearest'})
  }
  function label(row){
    const s=row.spec
    row.el.querySelector('em').textContent=s.batch?stickDirections[s.direction]+'  '+regionStart(s)+'° → '+regionEnd(s)+'°':stickNames[s.kind]+(s.width?' · '+regionStart(s)+'° → '+regionEnd(s)+'°':'  '+s.lo+'–'+s.hi+'%')
    row.el.title=stickNames[s.kind]+' · '+axisBandText([s.lo,s.hi])+(s.width?' · '+regionStart(s)+'° → '+regionEnd(s)+'°':'')+(row.owner?' · '+db.names[indexOf(row)]:'')
  }
  const directionsOf=()=>selected.spec.kind==='whole'&&selected.owner?rows.filter(r=>r.owner===selected.owner&&r.spec.direction!=null):[]
  function outline(row){
    const s=row.spec
    const map=row===selected?projection:stickProjection(rowShape(row),domain)
    return map.area(s.start??domain.start,s.width??domain.span,s.lo,s.hi)
  }
  function draw(){
    const s=selected.spec
    const items=previewRows()
    if(s.linked)for(const row of siblings())label(row)
    else label(selected)
    const others=rows.filter(r=>!items.includes(r)&&!isWhole(r))
    for(const row of [...items,...others])row.outline=outline(row)
    q('.stickGhost').innerHTML=others.map(row=>'<path class="peer" data-row="'+rows.indexOf(row)+'" d="'+row.outline+'"/>').join('')
    const art=q('.stickArt')
    art.innerHTML=items.map(r=>'<g data-arc="'+rows.indexOf(r)+'">'+stickArt(r,domain,r===selected?projection:stickProjection(rowShape(r),domain),groupMode,rows.indexOf(r))+'</g>').join('')
    if(groupMode){
      const zones=items.map((r,i)=>'<clipPath id="sector'+i+'"><path d="'+r.outline+'"/></clipPath>').join('')
      let overlaps=''
      for(let i=0;i<items.length;i++)for(let j=0;j<i;j++)
        overlaps+='<path clip-path="url(#sector'+i+')" d="'+items[j].outline+'"/>'
      art.insertAdjacentHTML('afterbegin','<defs>'+zones+'</defs><g class="groupHatch" clip-path="url(#stickActive)" pointer-events="none" fill="url(#stickStripes)" stroke="none">'+overlaps+'</g>')
    }
    if(s.linked){
      for(const r of siblings()){
        const v=r.spec,[x,y]=stickProjection(rowShape(r),domain).point(v.start+v.width/2,(v.lo+v.hi)/2)
        if(Math.hypot(x,y)<155)art.insertAdjacentHTML('beforeend','<text class="compassLabel" pointer-events="none" x="'+x+'" y="'+y+'">'+stickDirections[v.direction]+'</text>')
      }
    }
    q('#stickSelection path').setAttribute('d',items.map(r=>r.outline).join(' '))
    q('.stickOverlap').setAttribute('d',s.kind==='whole'?'':others.map(r=>r.outline).join(' '))
    function field(i,name,v,min,max){
      const f=fields[i]
      f.closest('.poseParam').querySelector('span').textContent=name
      f.setAttribute('aria-label',name)
      f.min=min;f.max=max;f.step=i>=2?.5:1;f.value=v
      if(i>=2&&!groupMode){
        const j=i-2
        pointers[j].setAttribute('aria-valuenow',v)
        pointers[j].setAttribute('aria-valuetext',v+'°')
        pointers[j].setAttribute('aria-valuemin',0)
        pointers[j].setAttribute('aria-valuemax',360)
      }else if(i>=2){
        const dial=f.closest('.poseParam').querySelector('canvas')
        const a=2.33*(2*(v-min)/(max-min)-1)
        paintFocusDial(dial,false,Math.cos(a),Math.sin(a))
        dial.setAttribute('aria-label',name+'旋钮')
        dial.setAttribute('aria-valuemin',min)
        dial.setAttribute('aria-valuemax',max)
        dial.setAttribute('aria-valuenow',v)
      }else{
        fader.style.setProperty(i?'--end':'--start',v+'%')
        const h=handles[i]
        h.setAttribute('aria-valuenow',v)
        h.setAttribute('aria-valuemin',min)
        h.setAttribute('aria-valuemax',max)
      }
    }
    const lo=Math.min(...items.map(r=>r.spec.lo)),hi=Math.max(...items.map(r=>r.spec.hi))
    field(0,'行程起点',lo,0,Math.min(...items.map(r=>r.spec.hi))-1)
    field(1,'行程终点',hi,Math.max(...items.map(r=>r.spec.lo))+1,100)
    for(const [i,key] of ['lo','hi'].entries()){
      const mixed=items.some(r=>r.spec[key]!==s[key])
      fields[i].placeholder=mixed?'不同':''
      if(mixed)fields[i].value=''
    }
    if(groupMode){
      field(2,'偏移角',-s.turn,-180,180)
      const overlaps=stickJoints(groupSpecs(),domain).map(j=>j.overlap)
      const mixed=overlaps.some(v=>v!==overlaps[0])
      field(3,'重叠角',mixed?Math.round(overlaps.reduce((a,b)=>a+b,0)/overlaps.length):overlaps[0]||0,0,85)
      fields[3].placeholder=mixed?'不同':''
      if(mixed)fields[3].value=''
    }else if(s.width){
      const a=regionStart(s),b=regionEnd(s)
      field(2,'起始角',a,0,360)
      field(3,'终止角',b,0,360)
      // A seam inside the selection would split the pink interval. For an
      // upward sector put 0° in the middle and keep both grips in order.
      const span=domain.span
      if(drag?.key!=='degrees'){
        scaleStart=span<360?stickTurn(-domain.start-span):a+s.width<=360?0:
          b<=180&&a>=180?180:(a+b)/2
      }
      const left=stickTurn(a-scaleStart)
      degrees.style.setProperty('--start',left*100/span+'%')
      degrees.style.setProperty('--end',(left+s.width)*100/span+'%')
      q('.bearings').querySelectorAll('span').forEach((tick,i)=>{
        const n=scaleStart+span*i/4
        tick.textContent=(i===4&&n===360?360:stickTurn(n))+'°'
      })
      fields[3].placeholder=''
    }
    last=''
  }
  function setRange(key,value){
    for(const row of previewRows()){
      const v=row.spec
      v[key]=key==='lo'?stickClamp(value,0,v.hi-1):stickClamp(value,v.lo+1,100)
    }
  }
  function edge(key,delta){
    const s=selected.spec
    if(s.linked)return stickSeam(groupSpecs(),s,key,delta,domain)
    const a=s.start,b=a+s.width,loop=domain.span===360
    if(key==='start'){
      const start=stickClamp(a+delta,loop?b-360:domain.start,b-5)
      s.start=loop?stickTurn(start):start
      s.width=b-start
    }else s.width=stickClamp(s.width+delta,5,loop?360:domain.start+domain.span-a)
  }
  function setBearing(index,v,gesture){
    const s=selected.spec
    if(s.linked){
      const at=index?regionEnd(s):regionStart(s)
      // Track continuous pointer travel past 0° and against a clamped seam.
      const from=gesture?.bearing??at
      edge(index?'start':'end',gesture?from-v:-stickDelta(v-at))
      if(gesture){
        const after=index?regionEnd(s):regionStart(s)
        gesture.bearing=from+stickDelta(after-at)
      }
    }else{
      const width=stickTurn(index?v-regionStart(s):regionEnd(s)-v)||360
      edge(index?'start':'end',index?s.width-width:width-s.width)
    }
  }
  function adjust(i,value){
    const s=selected.spec
    const f=fields[i],v=stickClamp(i>=2?Math.round(value*2)/2:Math.round(value),+f.min,+f.max)
    if(i<2)setRange(i?'hi':'lo',v)
    else if(groupMode){
      if(i===2)stickRotateGroup(groupSpecs(),-v-s.turn)
      else stickOverlapGroup(groupSpecs(),v,domain)
    }else setBearing(i-2,v)
    draw();commit()
  }
  fields.forEach((f,i)=>{
    f.onchange=()=>Number.isFinite(f.valueAsNumber)?adjust(i,f.valueAsNumber):draw()
    f.onkeydown=e=>{if(e.key==='Enter')f.blur()}
  })
  const knobs=[...q('.stickAngles').querySelectorAll('canvas')]
  knobs.forEach((knob,j)=>{
    const i=j+2
    knob.onpointerdown=e=>{
      if(e.button!==0||!e.isPrimary)return
      e.preventDefault()
      document.activeElement?.blur()
      const start=+fields[i].value,unit=(+fields[i].max-fields[i].min)/160
      const k=unit*1680/Math.min(innerWidth,innerHeight*1.75)
      knob.setPointerCapture(e.pointerId)
      knob.onpointermove=m=>{
        if(knob.hasPointerCapture(m.pointerId))adjust(i,start+(e.clientY-m.clientY)*k*(m.shiftKey?.15:1))
      }
    }
    knob.onwheel=e=>{
      e.stopPropagation();e.preventDefault()
      adjust(i,+fields[i].value-Math.sign(e.deltaY)*(e.shiftKey?.5:1))
    }
  })
  ;[...handles,...knobs,...pointers].forEach((h,n)=>h.onkeydown=e=>{
    const i=n<4?n:n-2
    if(!['ArrowUp','ArrowRight','ArrowDown','ArrowLeft','Home','End'].includes(e.key))return
    e.preventDefault();e.stopPropagation()
    adjust(i,e.key==='Home'?+fields[i].min:e.key==='End'?+fields[i].max:+fields[i].value+(/Right|Up/.test(e.key)?1:-1)*(e.shiftKey?5:1))
  })
  q('.stickReset').onclick=()=>{
    const s=selected.spec,base=stickSpec(s.kind,domain)
    if(s.linked){
      const initial=stickPreset(s.preset,domain)
      for(const v of groupSpecs()){
        const ref=initial.find(r=>r.direction===v.direction)
        if(ref)Object.assign(v,{start:ref.start,width:ref.width,turn:0})
      }
      draw();commit();return
    }
    const initial=s.batch?stickPreset(s.preset,domain).find(r=>r.direction===s.direction):base
    Object.assign(s,{start:(initial||base).start,width:(initial||base).width})
    draw();commit()
  }

  function locate(el,e){
    if(el===degrees){
      const b=el.getBoundingClientRect()
      return {a:(e.clientX-b.left)*domain.span/b.width}
    }
    if(el===fader){
      const b=el.getBoundingClientRect()
      return {r:Math.round((e.clientX-b.left)*100/b.width)}
    }
    const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(plot.getScreenCTM().inverse())
    const v=stickShapePoint(p.x/160,p.y/160,rowShape(selected))
    return {r:Math.round(v.r),a:v.r?v.a:stickTurn(Math.atan2(p.x,-p.y)*180/Math.PI),x:p.x/160,y:p.y/160}
  }
  for(const el of [plot,fader,degrees]){
    el.onpointerdown=e=>{
      if(e.button!==0||!e.isPrimary||drag)return
      if(isDirection()&&el===plot){
        const origin=new DOMPoint(0,0).matrixTransform(plot.getScreenCTM())
        const offset=domain.span<360?domain.start+domain.span/2-calibration.angle():0
        el.setPointerCapture(e.pointerId);drag={key:'direction',el,origin,offset};el.onpointermove(e);return
      }
      if(stage!=='region'||!selected)return
      const pos=locate(el,e)
      if(el===degrees){
        const s=selected.spec
        const at=pointers.indexOf(e.target.closest('.grip47'))
        const start=stickTurn(regionStart(s)-scaleStart)
        const ends=[start,start+s.width]
        const index=at>=0?at:+(Math.abs(pos.a-ends[1])<Math.abs(pos.a-ends[0]))
        e.preventDefault()
        drag={key:'degrees',el,index,offset:at>=0?pos.a-ends[index]:0,
          bearing:scaleStart+ends[index],other:ends[1-index]}
        el.setPointerCapture(e.pointerId)
        if(at<0)el.onpointermove(e)
        return
      }
      const peer=e.target.closest('[data-row]')
      let key=e.target.closest('[data-drag]')?.dataset.drag
      function contains(r){
        if(isWhole(r))return false
        const v=stickShapePoint(pos.x,pos.y,rowShape(r))
        return stickSample(r.spec,v.r,v.a,domain)
      }
      const arc=e.target.closest('[data-arc]')
      const child=groupMode&&arc&&['start','end','rotate'].includes(key)
      const target=child?rows[+arc.dataset.arc]:peer?rows[+peer.dataset.row]:
        el===plot&&key==='band'&&isWhole(selected)?rows.find(contains):null
      if(target){
        selected=target;groupMode=false;build();Object.assign(pos,locate(el,e))
        if(!child)key=selected.spec.width?'rotate':'band'
      }
      const s=selected.spec
      if(el===fader)key=e.target.matches('i')?'band':e.target===handles[0]?'lo':e.target===handles[1]?'hi':Math.abs(pos.r-s.lo)<Math.abs(pos.r-s.hi)?'lo':'hi'
      if(key==null||key==='rotate'&&s.linked)return
      e.preventDefault()
      el.setPointerCapture(e.pointerId)
      const edit=s.linked?siblings():[selected]
      drag={key,pos,base:structuredClone(s),el,snapshot:edit.map(r=>[r.spec,{...r.spec}])}
      if(el===fader&&!handles.includes(e.target))el.onpointermove(e)
    }
    el.onpointermove=e=>{
      if(!drag||!el.hasPointerCapture(e.pointerId))return
      if(drag.key==='degrees'){
        const {index,offset}=drag
        const at=Math.round((locate(el,e).a-offset)*2)/2
        const angle=stickClamp(at,index?drag.other+5:0,index?domain.span:drag.other-5)
        setBearing(index,scaleStart+angle,drag)
        draw();return
      }
      if(drag.key==='direction'){
        const x=e.clientX-drag.origin.x,y=e.clientY-drag.origin.y
        if(Math.hypot(x,y)>12)calibration.turn(stickDelta(Math.atan2(x,-y)*180/Math.PI-drag.offset))
        return
      }
      const {key,pos,base}=drag,s=selected.spec,{r,a}=locate(el,e)
      drag.delta=(drag.delta||0)+stickDelta(a-pos.a)
      pos.a=a
      const delta=Math.round(drag.delta)
      // On reversal a neighbour already pushed past the overlap stays in place.
      if(s.linked&&(key==='start'||key==='end')){
        const initial=key==='start'?regionStart(base):regionEnd(base)
        setBearing(key==='end',initial-delta,drag)
        draw();return
      }
      for(const [v,initial] of drag.snapshot)Object.assign(v,initial)
      if(key==='lo'||key==='hi')setRange(key,r)
      else if(key==='band'){
        const items=previewRows()
        const d=stickClamp(r-pos.r,-Math.min(...items.map(v=>v.spec.lo)),100-Math.max(...items.map(v=>v.spec.hi)))
        for(const {spec} of items){spec.lo+=d;spec.hi+=d}
      }else if(key==='rotate'){
        s.start=domain.span===360?stickTurn(base.start+delta):stickClamp(base.start+delta,domain.start,domain.start+domain.span-s.width)
      }else edge(key==='start'?'end':'start',delta)
      draw()
    }
    el.onlostpointercapture=()=>{if(drag?.el===el){if(drag.key!=='direction')commit();drag=null}}
  }
  function monitor(x,y){
    const inputX=x,inputY=y
    const stamp=x+','+y
    if(last===stamp)return
    last=stamp
    if(stage==='raw')calibration.record(x,y)
    else [x,y]=calibration.convert(x,y,stage==='region'?rowShape(selected).on:shape.on)
    const raw=Math.min(100,Math.hypot(x,y)*100),bearing=stickTurn(Math.atan2(x,-y)*180/Math.PI)
    const preview=stage!=='region'||!selected
    const spatial=stickShapePoint(x,y,stage==='region'?rowShape(selected):shape)
    const r=preview?raw:spatial.r,angle=preview?bearing:spatial.a
    if(isDirection()){
      const [beforeX,beforeY]=calibration.convert(inputX,inputY,false)
      const [u,v]=[beforeX*160,beforeY*160]
      q('.processedDot').setAttribute('cx',u);q('.processedDot').setAttribute('cy',v)
    }
    if(stage==='shape'&&!orienting){
      const [px,py]=stickXY(spatial.outputAngle??spatial.a,spatial.value*160)
      const processed=q('.processedDot')
      processed.setAttribute('cx',px);processed.setAttribute('cy',py)
    }
    const [dx,dy]=stickXY(bearing,raw*1.6)
    line.setAttribute('x2',dx);line.setAttribute('y2',dy)
    dot.setAttribute('cx',dx);dot.setAttribute('cy',dy)
    point.classList.toggle('moving',raw>0)
    point.classList.toggle('inDead',!preview&&!r)
    const hits=new Set(),s=selected?.spec,matched=[]
    let sample
    for(const row of rows){
      const space=stickShapePoint(...calibration.convert(inputX,inputY,rowShape(row).on),rowShape(row))
      const result=stickSample(row.spec,space.r,space.a,domain)
      if(result)matched.push(row)
      row.el?.classList.toggle('hit',!!result&&(!!row.owner||row===selected||groupMode&&row.spec.batch===s.batch))
      if(row===selected)sample=result
      if(result&&row.owner)hits.add(db.names[indexOf(row)])
    }
    for(const row of rows)if(row.header)row.header.classList.toggle('hit',matched.some(v=>v.header===row.header&&(v.owner||v===selected||groupMode&&v.header===selected?.header)))
    meters[0].previousSibling.textContent=preview?'行程':'有效行程'
    meters[0].textContent=Math.round(r)+'%'
    meters[1].textContent=r?stickTurn(-Math.round(angle))+'°':'—'
    strength.textContent=isDirection()?'偏移 '+(-calibration.angle())+'°':stage==='shape'?'整形后 '+(spatial.value*100).toFixed(1)+'%':!preview?'原始 '+Math.round(raw)+'%':''
    if(!preview&&rowShape(selected).on)strength.textContent+='\n强度 '+(spatial.value*100).toFixed(1)+'%'
    if(stage==='raw'){
      if(r>0||points.length){
        points.push(dx.toFixed(1)+','+dy.toFixed(1))
        if(points.length>360)points.shift()
      }
      {
        ;[-y,x,y,-x].forEach((v,i)=>{
          peaks[i]=Math.max(peaks[i],Math.min(100,Math.round(v*100)))
          const row=q('.peaks').children[i]
          row.style.setProperty('--level',peaks[i]+'%')
          row.querySelector('output').textContent=peaks[i]+'%'
        })
      }
    }
    trail.setAttribute('points',stage==='raw'?points.join(' '):'')
    if(stage==='raw'||!preview&&!q('.mappedXY').hidden){
      const value=!preview&&s.kind==='whole'?(sample?.value||0)*(r?100*spatial.value/r:0):r/100
      stickXY(!preview&&s.kind==='whole'?spatial.outputAngle??angle:angle,value*100).forEach((v,i)=>{
        const row=q(preview?'.rawXY':'.mappedXY').children[i]
        row.style.setProperty('--offset',Math.min(0,v/2)+'%')
        row.style.setProperty('--level',Math.abs(v/2)+'%')
        row.querySelector('output').textContent=(Math.round(v)>0?'+':'')+Math.round(v)+'%'
      })
    }
    if(preview){
      lit.removeAttribute('d')
      meters[2].previousSibling.textContent='方向'
      meters[2].textContent=r?stickDirections[Math.floor(stickTurn(angle+22.5)/45)%8]:'—'
      foot.textContent=isDirection()?(shape.on?(r?'校正后 '+meters[1].textContent:'等待摇杆输入'):'已绕过整形'):stage==='shape'?(shape.on?'有效行程 '+spatial.r.toFixed(1)+'%':'已绕过整形'):r?'监看中':'等待摇杆输入'
      foot.title=''
      return
    }
    const custom=directionsOf()
    const nearby=matched.filter(row=>s.kind==='whole'?custom.includes(row):row.spec.kind!=='whole')
    const names=[...new Set(nearby.filter(row=>row.spec.direction!=null).map(row=>stickDirections[row.spec.direction]))]
    if(s.kind==='whole'&&!custom.length&&sample){
      names.push(stickDirections[sample.direction])
      lit.removeAttribute('d')
    }else lit.setAttribute('d',nearby.map(row=>row.outline).join(' '))
    const diagonal=names.length===2&&names.some(n=>n==='上'||n==='下')&&names.some(n=>n==='左'||n==='右')
    const direction=diagonal?['左','右','上','下'].filter(n=>names.includes(n)).join(''):names.join('、')
    meters[2].textContent=names.length?direction:sample&&s.kind!=='whole'?'范围内':'—'
    meters[2].title=meters[2].textContent
    meters[2].previousSibling.textContent=s.kind==='whole'||s.batch?'方向':'区域'
    if(hits.size){
      const names=document.createElement('strong')
      names.textContent=[...hits].join('、')
      foot.replaceChildren('触发　',names)
    }else foot.textContent=!r?(raw?'死区内':'拖动左侧摇杆测试'):sample?'已进入未绑定范围':'未触发'
    foot.title=foot.textContent
  }
  function manual(x,y){
    button.dataset.manual='1'
    ;[x,y]=limitAxes(range,x,y)
    pose(button,x,y,Math.hypot(x,y)>.02)
  }
  function reset(){
    demo=null;play.classList.remove('playing');play.textContent='演示'
    if(button.dataset.manual){delete button.dataset.manual;button.classList.remove('stick-down');pose(button,0,0,false)}
  }
  press.onpointermove=e=>{
    if(!press.hasPointerCapture(e.pointerId))return
    const b=press.getBoundingClientRect()
    if(button.pressButton)button.classList.toggle('stick-down',e.ctrlKey)
    manual(((e.clientX-b.left)/b.width-.5)*2,((e.clientY-b.top)/b.height-.5)*2)
  }
  press.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return
    reset();press.setPointerCapture(e.pointerId);press.onpointermove(e)
  }
  press.onlostpointercapture=reset
  play.onclick=()=>{
    if(demo!==null)return reset()
    demo=performance.now();play.classList.add('playing');play.textContent='停止'
  }
  function tick(t){
    if(demo!==null){
      const f=Math.max(0,(t-demo)/4800),s=stage!=='region'||!selected?{lo:0,hi:100}:groupMode?{lo:selected.spec.lo,hi:selected.spec.hi}:selected.spec
      if(f>=1)reset()
      else{
        const m=Math.min(1,f*6,(1-f)*6)
        const radius=(stage==='raw'?100:stage==='shape'?Math.min(100,f*130):s.lo+(s.hi-s.lo)*.78)*m/100
        const arc=stage==='raw'?stickDomain(range):domain
        const a=(s.start??arc.start)+(s.width??arc.span)*f
        const pair=stage==='region'&&selected
          ?projection.point(a,radius*100).map(v=>v/160):stickXY(a,radius)
        manual(...(stage==='raw'?pair:calibration.reverse(...pair,stage==='region'?rowShape(selected).on:shape.on)))
      }
    }
    monitor(button.stickX||0,button.stickY||0)
    frame=requestAnimationFrame(tick)
  }
  window.addEventListener('blur',reset)
  const {detachFocus}=positionFocus(button,press,171,fitKey)
  const detachDismiss=dismissOnBlank(detail,()=>exit())
  setupStrip()
  press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
  q('#back').onclick=()=>exit()
  let editOwner=profile()
  detail.refreshAction=()=>{
    if(editOwner!==profile()){
      editOwner=profile()
      rows=stickExpand(structuredClone(editOwner.stickDrafts?.[draftKey]||[]),domain).map(spec=>({spec}))
    }
    motion.stop()
    if(drag){if(drag.key!=='direction')commit();drag=null}
    reset();sync();refreshKeys($('#equipment'),'in');drawStrip();build()
  }
  detail.refreshAction()
  detail.focus({preventScroll:true})
  frame=requestAnimationFrame(tick)
  detail.onclose=()=>{
    listResize.disconnect()
    motion.stop()
    for(const type of ['pointerdown','keydown','wheel','input'])detail.removeEventListener(type,interrupt,true)
    if(drag&&drag.key!=='direction')commit()
    cancelAnimationFrame(frame);reset()
    window.removeEventListener('blur',reset)
    detachDismiss();detachFocus()
    delete detail.refreshAction
    detail.classList.remove('depthFocus','gyroFocus','buttonFocus','axisFocus','stickFocus')
    detail.replaceChildren()
  }
}
