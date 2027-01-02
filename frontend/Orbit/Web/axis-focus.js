// An interval belongs to the same (profile, action, port) as the other
// input parameters. The travel of split negative channels stays signed.
function axisDomain(id){
  const entry=id.startsWith('group-')&&savedGroup(id)
  const g=entry?.group
  if(g?.shape==='trigger')return [0,100]
  if(!g&&!axisSource(id)||g&&!axisLine(g)&&g.shape!=='bipolar')return null
  const [l,r,u,d]=axisRange(g,id,entry?.kind||kindForPort(id))
  return [(l||u)*100,(r||d)*100]
}
function focusType(b){
  if(b.matches('.gyro'))return '传感器'
  if(b.matches('.touch,.pointer'))return '坐标'
  if(b.matches('.rail'))return b.railHome===50?'双向轴':'单向轴'
  if(b.matches('.travel'))return '单向轴'
  if(b.matches('.stick,.gimbal'))return '双轴组合'
  return '按键'
}
function readBand(p,[min,max]){
  const pair=p.axisBand
  if(pair?.length===2&&pair[0]>=min&&pair[1]<=max&&pair[0]<pair[1])return pair.slice()
  const threshold=Math.max(0,Math.min(99,Math.round(p.threshold)))
  return max===0?[min,-threshold]:[threshold,max]
}
const axisBandText=([a,b])=>a+' ～ '+b+'%'
// The miniature scale reads left to right like the plot, including negative axes.
function bandIconPath([a,b],[min,max]){
  const unit=12/(max-min)
  const width=Math.max(3,Math.round((b-a)*unit))
  const x=Math.max(0,Math.min(12-width,Math.round(((a+b)/2-min)*unit-width/2)))
  const zero=min<0&&max>0?'M5 9h2v2H5z':''
  return `M0 7h12v1H0z M0 8h1v2H0z M11 8h1v2h-1z ${zero} M${x} 6V3h1V2h${width-2}v1h1v3z`
}
function setupAxisFocus(b){
  const name=partLabel(b.dataset.id)
  const showName=name!==b.dataset.id&&b.textContent.trim()!==name
  detail.classList.add('depthFocus','gyroFocus','buttonFocus','axisFocus')
  detail.setAttribute('aria-label','输入 · '+name)
  detail.innerHTML=`
    <div class="gyroDesk">
      <div class="gyroTitle" data-default="${!showName}">${escapeText(name)}</div>
      <button id="bind"></button>
      <div class="gyroActions"><span>${focusType(b)}</span><button id="back">返回　Esc</button></div>
      <section class="buttonRig" aria-label="行程调节">
        <div class="keyTrace">
          <div class="keyListTitle"><b>触发范围</b><span>绑定的行为</span></div>
          <div class="bandList"></div>
          <button class="addBand">＋ 添加范围</button>
        </div>
        <div class="keyEditor">
          <div class="keyScope">
            <div class="keyReadout">
              <h3>${b.matches('.travel')?'扳机行程':'轴行程'}</h3><output class="axisValue"></output>
              <button class="keyPlay">演示</button>
            </div>
            <div class="bandPlot">
              <div class="bandTicks"></div>
              <div class="plotRows"></div>
            </div>
            <div class="keyFoot"><span role="status"></span></div>
          </div>
          <div class="keyControls">
            ${rangeEditor.panel({caption:'范围'})}
            <div class="keyOption"><b>快速选取</b><div class="keyGroup"></div></div>
          </div>
        </div>
      </section>
    </div><button id="press" aria-label="拖动测试 ${escapeText(name)}"></button>`
}
function connectAxisFocus(button,press,exit,fitKey){
  const id=button.dataset.id,trigger=button.matches('.travel'),vertical=trigger||button.matches('.alongY')
  const domain=axisDomain(id)||[0,100],[min,max]=domain,mid=(min+max)/2
  const pct=x=>(x-min)*100/(max-min)+'%'
  const $d=s=>detail.querySelector(s)
  const link=$d('#bind'),list=$d('.bandList'),add=$d('.addBand'),play=$d('.keyPlay')
  const plot=$d('.plotRows'),foot=$d('.keyFoot span')
  const clamp=(v,l=min,h=max)=>Math.max(l,Math.min(h,Math.round(v)))
  const bound=i=>!!profile().bindings[i]?.in.includes(id)
  const presets=max===0?[[mid,max],[min,mid],[min,max]]:[[min,mid],[mid,max],[min,max]]
  const names=mid===0?['负向','正向','全程']:['前半程','后半程','全程']
  names.forEach((name,j)=>{
    const el=document.createElement('button')
    el.textContent=name
    el.onclick=()=>change([...presets[j]])
    $d('.keyGroup').append(el)
  })
  for(let i=0;i<=40;i++){
    const tick=document.createElement('i')
    tick.style.left=i*2.5+'%'
    if(i%10===0)tick.textContent=(min+(max-min)*i/40)+'%'
    $d('.bandTicks').append(tick)
  }
  let rows=[],selected,frame,demo=null,last=null
  // Drafts have no action ID. A bound row points at the binding object,
  // so that renaming or reindexing actions does not change its identity.
  const indexOf=r=>r.binding?db.names.findIndex((_,i)=>profile().bindings[i]===r.binding):-1
  const draftKey=JSON.stringify([inputKind(),id,min,max])
  function data(p){return {range:readBand(p,domain),holdBand:p.holdBand?.slice()}}
  function settings(i){
    const p={...settingsFor('in',id,i),axisBand:selected.range.slice()}
    if(selected.holdBand)p.holdBand=selected.holdBand.slice()
    else delete p.holdBand
    return p
  }
  let rangeHint=''
  const ranges=rangeEditor.mount($d('.keyControls'),()=>[selected],{
    preview:()=>{selected.hit=false;draw()},commit:write,domain,shiftStep:10
  })
  function persistDrafts(){
    const drafts=profile().axisDrafts??={}
    drafts[draftKey]=rows.filter(r=>!r.binding).map(r=>r.holdBand?{axisBand:r.range.slice(),holdBand:r.holdBand.slice()}:r.range.slice())
    save()
  }
  function syncRows(){
    rows=rows.filter(r=>!r.binding||indexOf(r)>=0&&r.binding.in.includes(id))
    db.names.forEach((_,i)=>{
      if(bound(i)&&!rows.some(r=>r.binding===profile().bindings[i]))
        rows.push({binding:profile().bindings[i],...data(settingsFor('in',id,i))})
    })
    if(!rows.length)rows.push(data(settingsFor('in',id)))
    if(!rows.includes(selected))selected=rows.find(r=>indexOf(r)===current)||rows[0]
  }
  function show(value){
    if(value===last)return
    last=value
    $d('.axisValue').textContent=value+'%'
    plot.style.setProperty('--live',pct(value))
    const next=rows.some(r=>r.binding&&r.range[0]===value)
    const hits=[]
    const pending=[]
    let enteredDraft=false
    for(const r of rows){
      const [a,b]=r.hit&&r.holdBand?r.holdBand:r.range
      // A draft can light its own indicator without changing a bound endpoint.
      const hit=(!!r.binding||r===selected)&&value!==0&&value>=a&&(value<b||value===b&&(!r.binding||!next||b!==r.range[1]))
      r.hit=hit
      r.el.classList.toggle('hit',hit)
      r.lane.classList.toggle('inBand',hit)
      if(hit&&r.binding)(r.binding.out?.length?hits:pending).push(padDefaults.label(indexOf(r)))
      if(hit&&!r.binding)enteredDraft=true
    }
    if(hits.length){
      const result=document.createElement('strong')
      result.textContent=hits.join('、')
      const badge=document.createElement('b')
      badge.className='triggerBadge'
      badge.textContent='已触发　'
      foot.replaceChildren(badge,result)
    }else{
      const [a,b]=selected.range
      const other=rows.filter(r=>r!==selected&&r.binding?.out?.length&&Math.max(a,r.range[0])<Math.min(b,r.range[1]))
      if(pending.length)foot.textContent='「'+pending.join('、')+'」尚未绑定输出'
      else if(value)foot.textContent=enteredDraft?'已进入未绑定范围':'当前行程未触发行为'
      else if(other.length&&(!selected.binding||selected.binding.out?.length))foot.textContent='与「'+other.map(r=>padDefaults.label(indexOf(r))).join('、')+'」重叠，'+(selected.binding?'':'绑定后')+'重叠部分会同时触发。'
      else foot.textContent=rangeHint||'拖动两端调整范围，拖动色块整体移动。'
    }
    foot.title=foot.textContent
  }
  function draw(){
    rangeHint=ranges.sync()
    for(const r of rows){
      const text=axisBandText(r.range)
      r.el.querySelector('em').textContent=text
      r.el.querySelector('path').setAttribute('d',bandIconPath(r.range,domain))
      r.lane.title=r.label+' · '+text
      r.el.title=r.lane.title
      r.lane.classList.toggle('dynamic',!!r.holdBand)
      if(r.holdBand){
        r.lane.style.setProperty('--hold-start',pct(r.holdBand[0]))
        r.lane.style.setProperty('--hold-end',pct(r.holdBand[1]))
      }
      r.lane.style.setProperty('--start',pct(r.range[0]))
      r.lane.style.setProperty('--end',pct(r.range[1]))
    }
    const value=last??0
    last=null;show(value)
  }
  function select(r,reveal=true){
    selected=r
    for(const item of rows){
      const on=item===r
      item.el.classList.toggle('editing',on)
      item.el.querySelector('.laneName').setAttribute('aria-current',String(on))
      item.lane.setAttribute('aria-current',String(on))
    }
    if(reveal)for(const el of [r.el,r.lane]){
      const box=el.parentElement
      if(el.offsetTop<box.scrollTop)box.scrollTop=el.offsetTop
      if(el.offsetTop+el.offsetHeight+5>box.scrollTop+box.clientHeight)
        box.scrollTop=el.offsetTop+el.offsetHeight+5-box.clientHeight
    }
    const same=indexOf(r)===current
    link.textContent=(same?'解除绑定':bound(current)?'改绑到':'绑定到')+'「'+db.names[current]+'」'
    link.setAttribute('aria-pressed',String(same))
    link.classList.toggle('linked',same)
    link.title=link.textContent
    padDefaults.link(link)
    draw()
  }
  function rebuild(){
    list.replaceChildren();plot.replaceChildren()
    rows.forEach((r,i)=>{
      const name=padDefaults.label(indexOf(r))
      r.label=name||'范围 '+String(i+1).padStart(2,'0')
      const el=r.el=document.createElement('div')
      el.className='keyLane'+(name?' assigned':'')
      el.innerHTML='<button class="laneName"><b><svg viewBox="0 0 12 12" aria-hidden="true" shape-rendering="crispEdges"><path fill="currentColor"/></svg><em></em></b><span></span></button>'
      el.querySelector('span').textContent=name||'未绑定'
      el.firstChild.onclick=()=>select(r)
      if(!r.binding&&rows.length>1){
        const remove=document.createElement('button')
        remove.className='removeBand'
        remove.textContent='×'
        remove.setAttribute('aria-label','删除'+r.label)
        remove.onclick=()=>{
          rows.splice(i,1)
          if(r===selected)selected=rows[Math.min(i,rows.length-1)]
          persistDrafts();rebuild()
        }
        el.append(remove)
      }
      list.append(el)
      const lane=r.lane=document.createElement('button')
      lane.className='bandLane'+(name?' assigned':'')
      lane.innerHTML='<span></span><div class="bandScale"><i class="bandHold"></i><i class="bandRegion"></i>'+
        '<i class="bandLimit start" data-edge="holdLo" title="维持起点"></i><i class="bandLimit end" data-edge="holdHi" title="维持终点"></i>'+
        '<i class="bandHandle start" data-edge="lo"></i><i class="bandHandle end" data-edge="hi"></i><i class="travelHead"></i></div>'
      lane.firstChild.textContent=r.label
      lane.onclick=()=>{if(r!==selected)select(r)}
      plot.append(lane)
      ranges.connectLane(lane.querySelector('.bandScale'),()=>{
        if(r===selected)return
        select(r,false)
        list.scrollTop=r.el.offsetTop-list.clientHeight/2+r.el.offsetHeight/2
      })
    })
    select(selected)
  }
  function change(pair){
    if(pair[0]===selected.range[0]&&pair[1]===selected.range[1])return draw()
    selected.range=pair
    rangeEditor.contain(selected)
    selected.hit=false
    draw();write()
  }
  function write(){
    if(selected.binding){
      const i=indexOf(selected)
      rememberSettings('in',id,settings(i),i)
      save()
    }else persistDrafts()
  }
  function manual(v){
    button.dataset.manual='1'
    const f=v/100
    if(trigger)setTravel(button,f)
    pose(button,vertical?0:f,vertical&&!trigger?f:0,v!==0)
    show(v)
  }
  function reset(){
    demo=null
    play.classList.remove('playing')
    play.textContent='演示'
    if(button.dataset.manual){manual(0);delete button.dataset.manual}
  }
  function tick(t){
    if(demo!==null){
      const elapsed=(t-demo)/3600
      if(elapsed>=1)reset()
      else{
        const steps=mid===0?[0,-100,0,100,0]:[0,max||min,0]
        const t1=Math.max(0,elapsed)*(steps.length-1),i=Math.floor(t1)
        manual(Math.round(steps[i]+(steps[i+1]-steps[i])*(t1-i)))
      }
    }else show(trigger?Number(button.dataset.depth)||0:clamp((button.railValue||0)*100))
    frame=requestAnimationFrame(tick)
  }
  play.onclick=()=>{
    if(demo!==null)return reset()
    demo=performance.now()
    play.classList.add('playing')
    play.textContent='停止'
  }
  press.style.cursor=vertical?'ns-resize':'ew-resize'
  press.onpointermove=e=>{
    if(!press.hasPointerCapture(e.pointerId))return
    const r=press.getBoundingClientRect()
    const f=vertical?(e.clientY-r.top)/r.height:(e.clientX-r.left)/r.width
    manual(clamp(min+(max-min)*f))
  }
  press.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return
    reset()
    press.setPointerCapture(e.pointerId)
    press.onpointermove(e)
  }
  press.onlostpointercapture=reset
  window.addEventListener('blur',reset)
  const {detachFocus}=positionFocus(button,press,232,fitKey)
  const detachDismiss=dismissOnBlank(detail,()=>exit())
  setupStrip()
  press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
  $d('#back').onclick=()=>exit()
  link.onclick=()=>{
    const old=rows.find(r=>indexOf(r)===current)
    const remove=old===selected
    if(old)delete old.binding
    if(!remove){
      const pair=selected.range.slice()
      rememberSettings('in',id,settings(current))
      if(selected.binding){
        selected={range:pair,holdBand:selected.holdBand?.slice()}
        rows.push(selected)
      }
      selected.binding=active()
    }
    if(!old||remove)bind('in',id)
    else render()
    persistDrafts()
  }
  add.onclick=()=>{
    // Suggest an unused part of the travel, but never move an existing band.
    let from=min,best=[min,min]
    const gaps=[...rows.map(r=>r.range),[max,max]].sort((a,b)=>a[0]-b[0])
    for(const [a,b] of gaps){
      if(a-from>best[1]-best[0])best=[from,a]
      from=Math.max(from,b)
    }
    selected={range:best[0]<best[1]?best:[...presets[1]]}
    rows.push(selected)
    persistDrafts();rebuild()
  }
  let editOwner
  detail.refreshAction=()=>{
    if(editOwner!==profile()){
      editOwner=profile()
      rows=(editOwner.axisDrafts?.[draftKey]||[]).map(r=>data(Array.isArray(r)?{axisBand:r}:r))
    }
    reset()
    syncRows()
    refreshKeys($('#equipment'),'in')
    drawStrip()
    rebuild()
  }
  detail.refreshAction()
  detail.focus({preventScroll:true})
  frame=requestAnimationFrame(tick)
  detail.onclose=()=>{
    ranges.finish();cancelAnimationFrame(frame);reset()
    window.removeEventListener('blur',reset)
    detachDismiss();detachFocus()
    delete detail.refreshAction
    detail.classList.remove('depthFocus','gyroFocus','buttonFocus','axisFocus')
    detail.replaceChildren()
  }
}
