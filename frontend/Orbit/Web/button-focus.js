// The rows are independent subscriptions. Only the explicit bind command
// changes which one the current action listens to.
const buttonRows=['按下','松开','长按','双击','组合键']
const rowNames=['普通按压','松开','长按','双击','组合键']
const keyTiming=[
  ['hold','按住多久',100,1500,400],
  ['doubleMs','最长间隔',100,1500,300],
  ['chordMs','最长间隔',1,2000,80],
  ['releaseMs','持续时长',10,2000,100]
]
const timingRows=[2,3,4,1]
const releaseTime=p=>p.releaseMs??keyTiming[3][4]
function buttonDescription(p){
  if(p.trigger==='组合键'){
    const members=(p.members||[]).map(partLabel).join(p.any?' / ':' + ')
    return '组合键 '+members+(p.order&&p.order!=='held'?' '+p.chordMs+' ms':'')
  }
  if(p.trigger==='短按')return '按下'
  const field=keyTiming[timingRows.indexOf(buttonRows.indexOf(p.trigger))]
  return p.trigger+(field?' '+(p[field[0]]??field[4])+' ms':'')
}
function setupButtonFocus(b){
  const id=b.dataset.id,name=partLabel(id)
  detail.classList.add('depthFocus','gyroFocus','buttonFocus')
  detail.setAttribute('aria-label','输入 · '+name)
  const fader=i=>{
    const [field,label,min,max]=keyTiming[i]
    return `<div class="poseParam" data-field="${field}">
      <span>${label}</span><input type="range" aria-label="${label}推子" min="${min}" max="${max}">
      <label><input type="number" min="${min}" max="${max}" aria-label="${label}">ms</label></div>`
  }
  detail.innerHTML=`
    <div class="gyroDesk">
      <div class="gyroTitle" data-default="${name===id}">${escapeText(name)}</div>
      <button id="bind"></button>
      <div class="gyroActions"><span>${b.stickBody?'摇杆按压':focusType(b)}</span><button id="back">返回　Esc</button></div>
      <section class="buttonRig" aria-label="按键调参">
        <div class="keyTrace" role="group" aria-label="触发方式">
          <div class="keyListTitle" aria-hidden="true"><b>触发方式</b><span>绑定的行为</span></div>
          ${buttonChoices()}
        </div>
        <div class="keyEditor">
          <div class="keyScope">
            <div class="keyReadout">
              <h3></h3><span class="keySource"></span><span class="keyResult" hidden><svg aria-hidden="true" viewBox="0 0 16 16"><path fill="currentColor" d="M1 7h3v2h2v2h1V9h2V7h2V5h2V3h3v4h-2v2h-2v2h-2v2H8v2H5v-2H3v-2H1z"/></svg>已触发</span>
              <button class="keyPlay">演示</button>
            </div>
            ${gestureMarkup()}
            <div class="keyFoot"><span role="status"><span class="keyMeasure"></span><b class="triggerBadge"></b><span class="keyHits"></span></span></div>
          </div>
          <div class="keyControls">
            ${fader(0)}${fader(1)}
            <section class="releaseInfo">
              ${fader(3)}
              <p>从松开按键开始计时，时间一到，行为自动结束。长按后松开也会触发。</p>
            </section>
            <section class="chords">
              ${chordControls()}
              ${fader(2)}
            </section>
            <section class="arbitrationBox">
              <div class="keyOption">
                <h3>触发时机</h3>
                <div class="keyGroup" data-option="exclusive" role="group" aria-label="触发时机" aria-describedby="pressScope">
                  <button title="按下立即触发，可与其他操作并行">并行触发</button>
                  <button title="长按、双击或组合键成立时，跳过普通按压">互斥触发</button>
                </div>
              </div>
              <div class="arbitration" id="pressScope" aria-live="polite"></div>
            </section>
          </div>
        </div>
      </section>
    </div>
    <button id="press" aria-label="按住测试 ${escapeText(name)}"></button>`
}

// Preview only. Each interval starts at down and ends at up. An instantaneous
// event is a one-element array, a held input has a null end.
function chordPreview(params,first,end,events){
  if(!params.members.length)return []
  const sets=params.members.map(id=>(events.get(id)||[]).filter(([at])=>
    params.order==='held'||(params.order!=='ordered'||at>first)&&Math.abs(at-first)<=params.chordMs))
  const spans=[]
  for(const t of [first,...sets.flat().map(([start])=>start)].sort((a,b)=>a-b)){
    if(t<first||t>=end)continue
    const hits=sets.map(group=>group.find(([a,b])=>a<=t&&(b==null||b>t))).filter(Boolean)
    if(!hits.length||!params.any&&hits.length!==sets.length)continue
    if(!params.any&&params.order!=='held'&&t-Math.min(first,...hits.map(([a])=>a))>params.chordMs)continue
    const ends=hits.map(([,b])=>b??Infinity)
    const until=Math.min(end,params.any?Math.max(...ends):Math.min(...ends))
    if(spans.length&&spans.at(-1)[1]>=t)spans.at(-1)[1]=Math.max(until,spans.at(-1)[1])
    else spans.push([t,until])
  }
  return spans.map(([a,b])=>[a,b===Infinity?null:b])
}
function keyPreview(edges,members,p,now,enabled){
  const out=[edges,[],[],[],[],[]]
  const [press,release,long,pair,chords]=out.slice(1)
  let pending=null
  for(const [start,up] of edges){
    const end=up??Infinity,elapsed=(up??now)-start
    const combos=chordPreview(p,start,end,members)
    chords.push(...combos)
    const consumed=p.exclusive&&enabled[4]&&combos.length>0
    const second=pending!=null&&start<=pending+p.doubleMs
    if(second&&p.exclusive&&enabled[3]&&press.at(-1)?.length===1&&press.at(-1)[0]>=start)press.pop()
    if(second&&!consumed){
      const at=p.exclusive&&enabled[4]&&p.order!=='held'?Math.min(end,start+p.chordMs):start
      if(at<=now)pair.push([at])
    }
    if(up!=null)release.push([up,up+releaseTime(p)])
    const held=elapsed>=p.hold
    if(held&&!consumed&&!(second&&enabled[3]))long.push([start+p.hold,up])
    pending=up!=null&&!second&&!consumed&&!(held&&enabled[2])?up:null
    if(!p.exclusive||!enabled.slice(2).some(Boolean))press.push([start,up])
    else if(!consumed&&!(second&&enabled[3])&&!(held&&enabled[2])){
      if(!enabled[2]&&!enabled[3]){
        const t=start+(p.order==='held'?0:p.chordMs)
        if(t<end&&now>=t)press.push([t,up])
        else if(up!=null)press.push([up])
      }else if(up!=null){
        const t=up+(enabled[3]?p.doubleMs:0)
        if(now>=t)press.push([t])
      }
    }
  }
  return out
}

function connectButtonFocus(button,press,exit,fitKey){
  const link=$('#bind'),id=button.dataset.id
  const panel=detail.querySelector('.buttonRig'),get=q=>panel.querySelector(q)
  const lanes=rowNames.map((_,i)=>get('[data-row="'+i+'"]')),play=get('.keyPlay')
  const candidates=conditionSources(button.dataset.id)
  const paintMembers=chordMemberEditor(get('.chordLine'),candidates,editMembers)
  const faders=keyTiming.map(([field])=>get('[data-field="'+field+'"]'))
  const put=(el,text)=>{if(el.textContent!==text)el.textContent=text}
  const status=get('.keyFoot [role=status]'),measure=get('.keyMeasure'),triggeredNames=get('.keyHits')
  function showReport(report){
    const {text,actions=[]}=typeof report==='string'?{text:report}:report
    const badge=text.endsWith('已触发 ')?'已触发 ':''
    put(measure,text.slice(0,text.length-badge.length))
    put(get('.triggerBadge'),badge)
    // Keep counts and punctuation outside the highlighted player-defined names.
    while(triggeredNames.childElementCount>actions.length)triggeredNames.lastElementChild.remove()
    actions.forEach(({name,count},i)=>{
      let entry=triggeredNames.children[i]
      if(!entry){
        entry=document.createElement('span')
        entry.append(i?'、':'',document.createElement('strong'),'')
        triggeredNames.append(entry)
      }
      put(entry.firstElementChild,name)
      put(entry.lastChild,count>1?' × '+count:'')
    })
    const title=text+triggeredNames.textContent
    if(status.title!==title)status.title=title
  }
  let params,row,owners,rules,lastAction,edges=[],members=new Map(),started,source,frame,down=false
  let simulation,now=0,memberDown=new Map(),stopAt=0
  const candidatesById=new Map(candidates.map(b=>[b.id,b]))
  const eligible=()=>params.members.length>0&&params.members.every(k=>candidatesById.has(k))
  const assigned=()=>active().in.includes(id)
  const index=p=>Math.max(0,buttonRows.indexOf(p.trigger))
  const currentRow=()=>assigned()?index(settingsFor('in',id)):-1
  const describe=()=>params.members.map(partLabel).join(params.any?' / ':' + ')
  function readProfile(selectBinding){
    owners=buttonRows.map(()=>[])
    // Only current profile bindings belong on the trigger keys. History is
    // consulted by settingsFor for the selected action, never as a reverse index.
    rules=new Map()
    db.names.forEach((_,i)=>{
      if(!profile().bindings[i]?.in.includes(id))return
      const rule=settingsFor('in',id,i)
      rules.set(i,rule)
      owners[index(rule)].push(i)
    })
    const p=settingsFor('in',id)
    // Save replies refresh bindings too. Only entering an action should navigate
    // to its binding. Editing a different trigger does not bind it.
    const boundRow=index(p)
    if(selectBinding)row=boundRow
    params={doubleMs:300,exclusive:false,order:'held',any:false,chordMs:80,releaseMs:releaseTime(p),members:[],...p}
    // Ordinary-press arbitration belongs to the active ordinary press.
    // A duration belongs only to its own action and input pair.
    const normal=rules.get(owners[0][0])
    if(normal)params.exclusive=!!normal.exclusive
    if(boundRow!==4&&owners[4].length&&!p.members){
      const combo=settingsFor('in',id,owners[4][0])
      for(const field of ['order','any','chordMs','members'])params[field]=combo[field]
    }
  }
  function saveField(field){
    const targets=field==='exclusive'?new Set([current,...owners[0]]):[current]
    for(const i of targets){
      const p=settingsFor('in',id,i)
      p[field]=structuredClone(params[field])
      if(rules.has(i))rules.set(i,p)
      rememberSettings('in',id,p,i)
    }
    save()
  }
  function paint(){
    const selected=currentRow()
    paintMembers(params.members)
    for(const [k,lane] of lanes.entries()){
      const label=lane.querySelector('.laneName')
      const text=owners[k].map(i=>padDefaults.label(i)).join('、')
      const caption=text||'未绑定'
      put(label.querySelector('span'),caption)
      label.title=rowNames[k]+' · '+caption
      lane.classList.toggle('assigned',!!text)
      lane.classList.toggle('editing',row===k)
      label.ariaCurrent=row===k?'true':null
    }
    for(const [field,values] of Object.entries(choices)){
      get('[data-option='+field+']').querySelectorAll('button').forEach((b,i)=>b.ariaPressed=params[field]===values[i])
    }
    get('.arbitrationBox').hidden=row===1
    put(get('#pressScope'),params.exclusive
      ?'先判定长按、双击或组合键。都未触发时，才执行普通按压。'
      :'按下立即执行普通按压，之后仍可触发长按、双击或组合键。')
    get('.releaseInfo').hidden=row!==1
    get('.chords').hidden=row!==4
    get('.keyReadout h3').textContent=['普通按压','松开按键','长按','双击','组合键'][row]
    panel.dataset.gesture=row
    play.disabled=row===4&&!eligible()
    exampleView.configure(row,params,partLabel(id),describe())
    for(const line of faders){
      const k=line.dataset.field
      line.hidden=line!==faders[timingRows.indexOf(row)]||k==='chordMs'&&params.order==='held'
      for(const el of line.querySelectorAll('input')){
        el.disabled=line.hidden
        if(el!==document.activeElement||el.type==='range')el.value=params[k]
      }
    }
    const same=row===selected
    link.ariaPressed=same
    link.disabled=row===4&&!same&&!eligible()
    link.textContent=link.disabled?'请添加组合成员':rowNames[row]+' · '+(same?'解除':selected<0?'绑定':'改绑')+'「'+db.names[current]+'」'
    link.title=link.textContent
    padDefaults.link(link)
    draw()
  }
  function pick(k){
    if(exampleView.drag)return
    if(!down&&source)reset()
    row=k
    paint()
  }
  const choices={exclusive:[false,true],any:chordOptions.any.map(([value])=>value),order:chordOptions.order.map(([value])=>value)}
  for(const [field,values] of Object.entries(choices)){
    get('[data-option='+field+']').querySelectorAll('button').forEach((b,i)=>b.onclick=()=>{
      if(!down&&source)reset()
      params[field]=values[i]
      saveField(field)
      if(field!=='exclusive')row=4
      paint()
    })
  }
  function editMembers(next){
    if(!next.length&&currentRow()===4){
      showReport('已绑定的组合至少需要一个成员，请先添加新成员。')
      return
    }
    params.members=next
    saveField('members')
    reset()
    paint()
  }
  function changeTime(i,ms,commit=true){
    const [key,,min,max]=keyTiming[i]
    if(!Number.isFinite(ms))return
    if(!down&&source)reset()
    row=timingRows[i]
    params[key]=Math.round(Math.max(min,Math.min(max,ms)))
    if(commit)saveField(key)
    paint()
  }
  for(const [i,line] of faders.entries()){
    const slider=line.querySelector('input'),field=line.querySelector('input[type=number]')
    slider.oninput=()=>changeTime(i,slider.valueAsNumber)
    field.onchange=()=>{
      changeTime(i,field.value===''?params[line.dataset.field]:field.valueAsNumber)
      field.value=params[line.dataset.field]
    }
    field.onkeydown=e=>{if(e.key==='Enter')field.blur()}
  }
  lanes.forEach((lane,k)=>lane.querySelector('.laneName').onclick=()=>pick(k))
  const exampleView=buttonExample(panel,changeTime,saveField,()=>{
    const field=get('.addMember:enabled')||get('.memberSlot')
    field?.focus({preventScroll:true})
    field?.showPicker?.()
  })
  function doubleWindow(){
    return Math.max(params.doubleMs,...owners[3].map(i=>rules.get(i).doubleMs??300))
  }
  function previewTail(){
    return Math.max(180,doubleWindow(),params.releaseMs,...owners[1].map(i=>releaseTime(rules.get(i))))
  }
  function draw(){
    const running=!!(down||simulation||now<stopAt)
    const enabled=owners.map((ids,k)=>!!ids.length||row===k)
    if(!eligible())enabled[4]=false
    // Test the draft's threshold on its own meter. For named actions evaluate
    // the same input edges against each binding's actual thresholds.
    const timing={...params,
      hold:Math.min(...owners[2].map(i=>rules.get(i).hold),row===2||!owners[2].length?params.hold:Infinity),
      doubleMs:row===3||!owners[3].length?doubleWindow():Math.max(...owners[3].map(i=>rules.get(i).doubleMs??300))
    }
    const outputs=keyPreview(edges,members,timing,now,enabled)
    const selected=row===2||row===3?keyPreview(edges,members,params,now,enabled)[row+1]:outputs[row+1]
    const hits=[],actions=[]
    for(const [k,lane] of lanes.entries()){
      let recent=false
      for(const i of owners[k]){
        const rule=rules.get(i)
        let events=outputs[k+1]
        if(k===1||k===2||k===3||k===4){
          const local=k===1?{releaseMs:releaseTime(rule)}:k===2?{hold:rule.hold}:k===3?{doubleMs:rule.doubleMs??300}:rule
          events=keyPreview(edges,members,{...timing,...local,exclusive:params.exclusive},now,enabled)[k+1]
        }
        if(!events.length)continue
        actions.push({name:padDefaults.label(i),count:events.length})
        recent||=events.some(([from,to])=>to===null||now-(to??from)<180)
      }
      const preview=k===row?selected:outputs[k+1]
      if(enabled[k]&&preview.length)hits.push(rowNames[k])
      if(k===row)recent||=preview.some(([from,to])=>to===null||now-(to??from)<180)
      lane.classList.toggle('hit',recent&&running)
    }
    const results=outputs.slice(1).map((list,k)=>!enabled[k]?[]:k===row?selected:list)
    const sourceName=edges.length?(simulation?'演示中':source==='演示'?'演示结果':'试按'):''
    put(get('.keySource'),sourceName)
    const primaryDown=simulation?edges.at(-1)?.[1]===null:down
    const partnerCount=simulation?[...members.values()].filter(list=>list.at(-1)?.[1]===null).length:memberDown.size
    const lead=memberDown.size&&params.order==='unordered'?Math.round(performance.now()-Math.min(...memberDown.values())):0
    const report=exampleView.update({row,params,edges,members,results,now,running,hits,actions,primaryDown,partnerCount,lead})
    showReport(report)
  }
  // A demo follows the selected rule instead of presenting a second
  // example timeline as part of the editor.
  function demoSequence(){
    if(row===3){
      const first=sampleTap
      const second=first+Math.round(params.doubleMs*.75)
      return [[0,first],[second,second+first]]
    }
    return [[0,row===2?params.hold+300:row===4?Math.max(600,params.chordMs+250):Math.min(260,params.hold-1)]]
  }
  let demo=[]
  function example(t){
    const clip=list=>list.filter(([a])=>a<=t).map(([a,b])=>t<b?[a,null]:[a,b])
    edges=clip(demo)
    members=new Map()
    if(row===4){
      const at=params.order==='held'?180:Math.max(1,Math.round(params.chordMs*.75))
      for(const key of params.members)members.set(key,clip([[at,at+180]]))
    }
    now=t
  }
  function manual(value){
    if(value===!!button.dataset.manual)return
    if(value)button.dataset.manual='1'
    else delete button.dataset.manual
    button.classList.toggle('pressing',value)
    pose(button,0,0,value)
  }
  function stopDemo(){
    if(!simulation)return
    simulation=null;manual(false)
    play.textContent='演示';play.classList.remove('playing')
  }
  function reset(){
    stopDemo()
    down=false;source='';stopAt=0;now=0
    memberDown.clear();edges=[];members.clear()
  }
  function input(value,t){
    if(down===value)return
    if(value){
      if(source!=='实测'||t-started>stopAt||edges.length>=2){
        started=t;edges=[];source='实测';members.clear()
        for(const [key,at] of memberDown)members.set(key,[[Math.round(at-t),null]])
      }
      edges.push([Math.round(t-started),null])
    }else{
      const end=Math.round(t-started)
      edges.at(-1)[1]=end
      stopAt=end+previewTail()+1
    }
    down=value;now=Math.round(t-started);draw()
  }
  let shift=false
  function shiftKey(e){
    if(e.key==='Shift')shift=e.type==='keydown'
  }
  window.addEventListener('keydown',shiftKey)
  window.addEventListener('keyup',shiftKey)
  function tick(){
    const t=performance.now()
    if(simulation){
      const span=demo.at(-1)[1]+previewTail()+100
      example(Math.min(span,Math.round(t-simulation)))
      manual(edges.at(-1)[1]==null)
      if(now>=span){stopDemo();source='演示'}
      draw()
    }else{
      let memberChanged=false
      for(const key of params.members){
        const held=shift||sourceActive(candidatesById.get(key))||false
        if(held===memberDown.has(key))continue
        memberChanged=true
        if(held)memberDown.set(key,t)
        else memberDown.delete(key)
        if(source!=='实测'||!down)continue
        if(!members.has(key))members.set(key,[])
        const events=members.get(key)
        if(held)events.push([Math.round(t-started),null])
        else if(events.length)events.at(-1)[1]=Math.round(t-started)
      }
      input(button.classList.contains('live'),t)
      if(source==='实测'&&(down||now<stopAt)){
        now=Math.round(t-started);draw()
      }else if(row===4&&(memberChanged||memberDown.size&&params.order==='unordered'&&!edges.length)){
        draw()
      }
    }
    frame=requestAnimationFrame(tick)
  }
  play.onclick=()=>{
    if(simulation){reset();draw();return}
    if(down||exampleView.drag)return
    memberDown.clear();demo=demoSequence();simulation=performance.now();source='演示中';stopAt=0
    play.textContent='停止';play.classList.add('playing')
  }
  function test(value){
    stopDemo();manual(value);input(value,performance.now())
  }
  press.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary)return
    press.dataset.pointer="true"
    press.setPointerCapture(e.pointerId)
    test(true)
  }
  press.onlostpointercapture=()=>{if(button.dataset.manual)test(false)}
  press.onkeydown=press.onkeyup=e=>{
    if(e.key===' '||e.key==='Enter'){
      delete press.dataset.pointer
      e.preventDefault()
      if(!e.repeat)test(e.type==='keydown')
    }
  }
  const cancel=()=>{shift=false;if(simulation){stopDemo();source='演示';stopAt=0;draw()}else if(button.dataset.manual)test(false)}
  press.onblur=()=>{delete press.dataset.pointer;cancel()}
  window.addEventListener('blur',cancel)
  const {detachFocus}=positionFocus(button.rocker||button.stickBody||button,press,232,fitKey)
  const detachDismiss=dismissOnBlank(detail,()=>exit())
  setupStrip()
  press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
  $('#back').onclick=()=>exit()
  link.onclick=()=>{
    if(currentRow()===row){bind('in',id);return}
    if(row===4&&!eligible())return
    const p=settingsFor('in',id)
    delete p.axisBand
    delete p.holdBand
    Object.assign(p,{trigger:buttonRows[row],exclusive:params.exclusive,hold:params.hold,doubleMs:params.doubleMs,releaseMs:params.releaseMs})
    if(row===4)Object.assign(p,{members:params.members,order:params.order,chordMs:params.chordMs,any:params.any})
    rememberSettings('in',id,p)
    if(!assigned())bind('in',id)
    else{save();render()}
  }
  let editOwner
  detail.refreshAction=()=>{
    const changed=editOwner!==profile()||lastAction!==db.actionIds[current]
    editOwner=profile()
    if(changed){exampleView.clear();lastAction=db.actionIds[current]}
    readProfile(changed)
    if(changed||!down)reset()
    refreshKeys($('#equipment'),'in')
    paint();drawStrip()
  }
  detail.refreshAction()
  detail.focus({preventScroll:true})
  tick()
  detail.onclose=()=>{
    cancelAnimationFrame(frame)
    window.removeEventListener('blur',cancel)
    window.removeEventListener('keydown',shiftKey)
    window.removeEventListener('keyup',shiftKey)
    manual(false);detachDismiss();detachFocus()
    delete detail.refreshAction
    detail.classList.remove('depthFocus','gyroFocus','buttonFocus')
    detail.replaceChildren()
  }
}
