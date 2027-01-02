// Keyboard identifiers must be exactly the same as the physical TKL keycaps.
const outputKey=(()=>{
  const codes={Escape:'Esc',ControlLeft:'Ctrl',ControlRight:'RCtrl',AltLeft:'Alt',AltRight:'RAlt',
    ShiftLeft:'Shift',ShiftRight:'RShift',MetaLeft:'Win',MetaRight:'RWin',ContextMenu:'Menu',Backspace:'Back',
    ArrowLeft:'←',ArrowRight:'→',ArrowUp:'↑',ArrowDown:'↓',Backquote:'\x60',Minus:'-',Equal:'=',BracketLeft:'[',
    BracketRight:']',Backslash:'\\',Semicolon:';',Quote:"'",Comma:',',Period:'.',Slash:'/',CapsLock:'Caps',
    Insert:'Ins',Delete:'Del',PageUp:'PgUp',PageDown:'PgDn',PrintScreen:'PrtSc',ScrollLock:'ScrLk'}
  function keyboard(e){
    const name=codes[e.code]||e.code.replace(/^(Key|Digit)/,'')
    return keyLayout.some(k=>k.name===name)?'键盘 / '+name:null
  }
  function mouse(e){
    const key=['左键','中键','右键','侧键1','侧键2'][e.button]
    return key?'鼠标 / '+key:null
  }
  return {keyboard,mouse}
})()

// The desktop uses the native transaction journal. Only the standalone Web mock uses snapshots.
const mappingBatch=(()=>{
  let last
  const snap=()=>({doc:structuredClone(db),index:current,owner:profile(),base:layers.base(),layer:layers.id()})
  const same=(a,b)=>bindingHistory.stable(a)===bindingHistory.stable(b)
  const commit=async(before)=>{
    // The write may wait behind later edits. Only journal this command's changes.
    layers.collect()
    const entry={before,after:snap()}
    let ok=false
    try{
      if(behaviorLink){
        const ack=await behaviorLink.flush()
        ok=!!ack
        if(ok)behaviorLink.rebase(entry.after.doc,ack)
      }
      else{save();ok=true}
    }catch(e){console.error(e)}
    if(ok)last=entry
    else restoreBatch(entry)
    return ok
  }
  async function execute(operation){
    const before=snap()
    const ack=await behaviorLink.execute(operation)
    if(!ack||before.owner!==profile())return null
    last=ack.transaction?{id:ack.transaction,owner:before.owner,index:before.index}:null
    return ack
  }
  async function undo(){
    if(behaviorLink){
      const entry=last
      if(!entry?.id||entry.owner!==profile())return false
      last=null
      if(!await behaviorLink.undo(entry.id))return false
      current=Math.max(0,Math.min(entry.index,db.names.length-1))
      render()
      return true
    }
    if(!last||!restoreBatch(last))return false
    last=null
    save();render()
    return true
  }
  function restoreBatch({before,after}){
    if(after.base!==layers.base()||before.base!==after.base||after.layer!==layers.id()||before.layer!==after.layer)return false
    const root=after.base
    if(!same(db.actionIds,after.doc.actionIds))return false
    const a=after.doc,b=before.doc
    let restored=false
    // Only replace sections that still match the import. Keep later changes.
    const restore=(target,old,next,key)=>{
      if(!same(old?.[key],next?.[key])&&same(target[key],next?.[key])){
        restored=true
        if(old?.[key]===undefined)delete target[key]
        else target[key]=structuredClone(old[key])
      }
    }
    for(let i=0;i<db.names.length;i++){
      const fresh=i>=b.names.length
      if(fresh&&(db.names[i]!==a.names[i]||db.profiles.some(p=>p!==root&&sides.some(s=>p.bindings[i]?.[s]?.length))))continue
      const prev=b.profiles[b.profile],next=a.profiles[a.profile]
      const keys=[...new Set([...Object.keys(prev.params),...Object.keys(next.params)])].filter(k=>k.startsWith(i+'|'))
      if(!same(root.bindings[i],next.bindings[i])||keys.some(k=>!same(root.params[k],next.params[k])))continue
      restore(root.bindings,prev.bindings,next.bindings,i)
      for(const k of keys)restore(root.params,prev.params,next.params,k)
      restore(db.history,b.history,a.history,i)
      for(const key of ['libraryOutputs','layerSuggestions'])
        if(db[key])restore(db[key],b[key],a[key],db.actionIds[i])
      for(const [j,p] of db.profiles.entries()){
        const old=b.profiles[j],nextProfile=a.profiles[j]
        if(p.gameNames)restore(p.gameNames,old?.gameNames,nextProfile?.gameNames,db.actionIds[i])
        if(p!==root&&p.bindings[i])restore(p.bindings[i],old?.bindings[i],nextProfile?.bindings[i],'deferOut')
      }
    }
    for(const [j,p] of db.profiles.entries()){
      restore(p,b.profiles[j],a.profiles[j],'gameWords')
      restore(p,b.profiles[j],a.profiles[j],'behaviorLayers')
      if(p.layout)restore(p.layout,b.profiles[j]?.layout,a.profiles[j]?.layout,'keyGroups')
    }
    if(restored)layers.refresh()
    for(let i=db.names.length-1;i>=b.names.length;i--)
      if(!db.history[i]&&!actionsView.usage(i).length&&db.names[i]===a.names[i])removeAction(i)
    if(restored)current=Math.min(before.index,db.names.length-1)
    return restored
  }
  function attach(i,side,id,p){
    const row=profile().bindings[i]??={in:[],out:[]}
    if(row[side].includes(id))return
    row[side].push(id)
    delete row.deferOut
    delete row['cleared'+side]
    delete row.auto?.[side]
    rememberSettings(side,id,p??bindingHistory.defaults(bindingHistory.initial(i,side,id),side,id),i)
  }
  function rememberOutput(i,id){
    if(memory(i).out.includes(id))return
    const scope=libraryKey(layers.current()),action=db.actionIds[i]
    if(scope){
      const suggestions=(db.layerSuggestions??={})[action]??={}
      ;(suggestions[scope]??=[]).push(id)
      for(const p of db.profiles)for(const l of p.behaviorLayers||[]){
        const row=l.rows[action]
        if(libraryKey(l)===scope&&row?.in?.length&&!row.out?.length&&!row.clearedout)row.deferOut=true
      }
      return
    }
    ;((db.libraryOutputs??={})[action]??=[]).push(id)
    // A library-only import must not finish a pre-existing half mapping
    // the next time that controller version is opened.
    for(const p of db.profiles){
      const row=p.bindings[i]
      if(row?.in.length&&!row.out.length&&!row.clearedout)row.deferOut=true
    }
  }
  return {snap,commit,execute,undo,attach,rememberOutput}
})()

const quickPair=(()=>{
  const toggle=document.getElementById('quickPair'),notice=document.getElementById('pairNotice')
  const undo=notice.querySelector('button')
  let owner,device,down=null,outputs=new Set(),group,timer,clearNotice,picker,busy=false,waiting=false,paused=false
  const pushed=new Set()
  // Standalone preview has no native seed. The desktop publishes the
  // workspace capture policy and rechecks the original sample on submission.
  let rules={triggerOn:55,triggerOff:35,stickOn:65,stickOff:38,windowMs:65}
  const configure=next=>{if(next)rules=next}
  configure(window.freeInputMapping?.quickRules)
  let latest=null
  const enabled=()=>db.quickMapping!==false&&!toggle.parentElement.hasAttribute('data-live')
  function paint(){
    if(owner!==profile()||device!==activeInput?.key){
      suspend()
      owner=profile();device=activeInput?.key
    }
    toggle.setAttribute('aria-checked',String(enabled()))
    const layer=layers.current()
    const held=layerConditions.held(layer)
    const help=(layer?'映射到「'+layer.name+'」'+(held.length?'，不计入激活键 '+held.map(id=>partLabel(id)).join('、'):'')+'。\n':'')+'按住手柄键或扳机，再按键盘键或在空白处按鼠标键。\n映射到手柄时，按住按键、扣住扳机或推住摇杆，点选输出手柄上的目标。'
    toggle.setAttribute('aria-description',(enabled()?'':'点击开启快速映射。\n')+help)
  }
  function message(text,canUndo=false){
    clearTimeout(clearNotice)
    notice.querySelector('span').textContent=text
    undo.hidden=!canUndo
    notice.hidden=false
    clearNotice=setTimeout(()=>notice.hidden=true,canUndo?9000:3200)
  }
  function reset(){
    clearTimeout(timer)
    group=null;waiting=false
  }
  function suspend(){
    reset();outputs.clear();pushed.clear();down=null;latest=null
    picker?.close()
    notice.hidden=true
  }
  // A stationary controller may send no more packets until its next press.
  // Only accept a cached neutral state. Never pair a key held across modes.
  function resume(){
    const initial=nativePads.get(activeInput?.key)?.sample
    if(initial&&!down&&available())observe(initial)
  }
  function available(){
    return enabled()&&!paused&&mode!=='intro'&&!tableImport.capturing&&
      !document.querySelector('dialog[open],.inlineName,#scene.outgoing')
  }
  function sync(){
    if(owner!==profile()||device!==activeInput?.key)paint()
    return available()
  }
  toggle.onclick=()=>{
    db.quickMapping=!enabled()
    suspend();paint();resume();save()
    message(enabled()?'快速映射已开启 · 按住手柄控件，再点输出或按键鼠键':'快速映射已关闭')
  }
  undo.onclick=async()=>{
    if(!busy&&owner===profile())message(await mappingBatch.undo()?'已撤销':'配置已变化，无法撤销')
  }
  function match(input,output){
    const hits=[]
    for(const [i] of db.names.entries()){
      const b=layers.current()&&!layers.current().rows[db.actionIds[i]]?null:profile().bindings[i],h=memory(i)
      const left=b?.in.includes(input),right=b?.out.includes(output)
      const a=left||h?.in.includes(input),z=right||h?.out.includes(output)
      if(!a&&!z)continue
      const rank=left&&right?0:left&&!b.out.length||right&&!b.in.length?1:a&&z?2:3
      const values=(side,id,bound)=>bound?[settingsFor(side,id,i)]:bindingHistory.preferred(bindingHistory.records(i,side,id)).map(o=>o.settings)
      const ins=values('in',input,left),outs=values('out',output,right)
      for(const p of ins.length?ins:[{trigger:'按下'}])for(const q of outs.length?outs:[{}])
        hits.push({i,rank,p,q,extra:b&&(b.in.length&&!left||b.out.length&&!right)})
    }
    const rank=Math.min(...hits.map(x=>x.rank))
    return hits.filter(x=>x.rank===rank)
  }
  async function apply(input,output,choice,sample){
    if(busy||!sync())return
    const target=owner
    busy=true
    try{
      if(choice?.rank===0){
        current=choice.i
        message('已有映射 · '+actionsView.title(current))
      }else if(behaviorLink){
        const ack=await mappingBatch.execute({op:'quick',layer:layers.id(),input,output,padSample:sample,
          ...(choice?.index!=null?{choice:choice.index,choiceAction:choice.action}:choice?.create?{create:true}:{})})
        if(!ack){message('保存失败，请检查配置');return}
        if(!ack.affected.length){message('已由整套映射连接 · '+partLabel(output));return}
        current=db.actionIds.indexOf(ack.affected[0])
        if(current<0){current=0;return}
        if(profile()===target&&enabled())message(partLabel(input)+' → '+actionsView.title(current)+' → '+partLabel(output),true)
      }else{
        const before=mappingBatch.snap()
        current=choice?choice.i:actionsView.addNumbered()
        mappingBatch.attach(current,'in',input,choice?.p)
        mappingBatch.attach(current,'out',output,choice?.q)
        const text=partLabel(input)+' → '+actionsView.title(current)+' → '+partLabel(output)
        const ok=await mappingBatch.commit(before)
        if(profile()===target&&enabled())message(ok?text:'保存失败，请检查配置',ok)
      }
      render()
    }finally{
      busy=false
      if(!down?.size&&!outputs.size)reset()
    }
  }
  function choose(input,output,hits,sample){
    const dlg=picker=document.createElement('dialog')
    dlg.className='studioDialog quickDialog'
    dlg.id='fastMapping'
    dlg.innerHTML='<h3>选择行为</h3><p></p><section></section><footer><button autofocus>取消</button></footer>'
    dlg.querySelector('p').textContent=(layers.current()?layers.current().name+' · ':'')+partLabel(input)+' → '+partLabel(output)
    function option(text,choice){
      const btn=document.createElement('button')
      btn.textContent=text
      btn.onclick=()=>{
        if(owner!==profile()||device!==activeInput?.key){suspend();return}
        dlg.close()
        apply(input,output,choice,sample)
      }
      dlg.querySelector('section').append(btn)
    }
    const titles=hits.map(c=>actionsView.title(c.i)+' · '+portText('in',input,c.i,c.p)+' → '+portText('out',output,c.i,c.q))
    const count=new Map()
    hits.forEach((c,i)=>{
      const title=titles[i],n=(count.get(title)||0)+1
      count.set(title,n)
      const suffix=titles.indexOf(title)===titles.lastIndexOf(title)?'':' · 方案 '+n
      option(title+suffix+(c.extra?' · 追加':''),c)
    })
    option('＋ 新建行为',behaviorLink?{create:true}:undefined)
    dlg.querySelector('footer button').onclick=()=>dlg.close()
    dlg.onclose=()=>{dlg.remove();if(picker===dlg)picker=null}
    document.body.append(dlg)
    outputs.clear();pushed.clear();down=null;reset()
    dlg.showModal()
  }
  async function resolve(){
    if(!sync()||!group){reset();return}
    waiting=true
    if(deviceLibrary.mismatch()){
      message('请先在配置库中适配当前手柄')
    }else if(group.inputs.size!==1||group.outputs.size!==1){
      message('检测到多个键，请松开后重试')
    }else{
      const input=[...group.inputs][0],output=[...group.outputs][0]
      if(behaviorLink){
        const attempt=group
        const proposal=await behaviorLink.execute({op:'quick',layer:layers.id(),input,output,padSample:attempt.sample},true)
        if(!proposal||group!==attempt||!sync())return
        const pending=proposal.pending.find(p=>p.kind==='quick')
        if(!pending){
          if(!proposal.affected.length){message('已由整套映射连接 · '+partLabel(output));return}
          const i=db.actionIds.indexOf(proposal.affected[0])
          const row=profile().bindings[i]
          const existing=row?.in.includes(input)&&row.out.includes(output)&&
            (!layers.current()||layers.current().rows[db.actionIds[i]])
          return apply(input,output,existing?{rank:0,i}:undefined,attempt.sample)
        }
        const hits=pending.options.map((o,index)=>{
          const i=db.actionIds.indexOf(o.action),row=profile().bindings[i]
          return {index,i,action:o.action,p:o.input,q:o.output,extra:row&&(row.in.length&&!row.in.includes(input)||row.out.length&&!row.out.includes(output))}
        })
        return choose(input,output,hits,attempt.sample)
      }
      const hits=match(input,output),hit=hits[0]
      const prior=hit&&memory(hit.i)
      const different=prior&&((prior.in.length&&!prior.in.includes(input))||(prior.out.length&&!prior.out.includes(output)))
      if(!hit||hits.length===1&&(hit.rank===0||hit.rank<3&&!different&&!hit.extra&&(!hit.p.trigger||hit.p.trigger==='按下')))
        return apply(input,output,hit)
      return choose(input,output,hits)
    }
    if(!down?.size&&!outputs.size)reset()
  }
  // A click closes the capture window immediately. A release while the
  // backend is resolving a unique match must not cancel this observation.
  function padClick(output){
    if(!families.slice(2).includes(output.split(' / ')[0])||!sync())return false
    if(busy||group||waiting)return true
    if(!down?.size&&!pushed.size)return false
    const inputs=new Set([...(down||[]),...pushed])
    const attempt=group={inputs,outputs:new Set([output]),pad:true,sample:latest}
    resolve().finally(()=>{if(group===attempt)reset()})
    return true
  }
  function update(){
    if(group?.pad)return
    if(busy||waiting){
      if(!busy&&!down?.size&&!outputs.size)reset()
      return
    }
    if(!group&&down?.size&&outputs.size){
      group={inputs:new Set(down),outputs:new Set(outputs)}
      timer=setTimeout(resolve,rules.windowMs)
    }
    if(group){
      for(const k of down)group.inputs.add(k)
      for(const k of outputs)group.outputs.add(k)
    }
  }
  function observe(s){
    if(!s){suspend();return}
    if(owner!==profile()||device!==activeInput?.key)paint()
    if(!enabled()||paused||mode==='intro')return
    const next=new Set()
    const layer=layers.current()
    const sample={down:[],held:[...(down||[]),...pushed],sticks:{},travel:{}}
    for(const [id,on] of Object.entries(s.keys)){
      if(layerConditions.isHeld(layer,id))continue
      if(touchModel.isPad(id))continue
      if(!s.native&&id.startsWith('HidButton')&&s.keys.A!=null)continue
      const t=s.travel?.[id]
      if(t!=null)sample.travel[id]=t
      else if(on)sample.down.push(id)
      if(t!=null?t>=(down?.has(id)?rules.triggerOff:rules.triggerOn)/100:on)next.add(id)
    }
    for(const [i,id] of sticks.entries()){
      const xy=s.axes?.slice(2*i,2*i+2)
      if(xy?.length===2&&activeInput?.kind!=='通用 HID'&&!layerConditions.isHeld(layer,id))
        sample.sticks[id]=Math.min(1,Math.hypot(...xy))
      if(sample.sticks[id]>=(pushed.has(id)?rules.stickOff:rules.stickOn)/100)pushed.add(id)
      else pushed.delete(id)
    }
    latest=sample
    if(down&&next.size===down.size&&[...next].every(id=>down.has(id)))return
    if(!available()||!down&&(next.size||pushed.size)){down=null;pushed.clear();outputs.clear();reset();return}
    down=next;update()
  }
  const controls='button,input,textarea,select,label,a,[contenteditable],[role=button],.control,.inlineName,dialog,#profiles,#wheel,#mappingTools,#pairNotice'
  function press(e){
    if(e.repeat||e.isComposing||e.key==='Escape'||!sync())return
    if(e.target.closest?.(e.code?'input,textarea,select,[contenteditable]':controls))return
    if(e.code&&(e.key===' '||e.key==='Enter')&&e.target.matches?.('button:focus-visible'))return
    const id=e.code?outputKey.keyboard(e):outputKey.mouse(e)
    if(!id)return
    outputs.add(id)
    if(down?.size){e.preventDefault();e.stopImmediatePropagation()}
    update()
  }
  function release(e){
    const id=e.code?outputKey.keyboard(e):outputKey.mouse(e)
    if(outputs.delete(id))update()
  }
  window.addEventListener('keydown',press,true)
  window.addEventListener('keyup',release,true)
  window.addEventListener('mousedown',press,true)
  window.addEventListener('mouseup',release,true)
  window.addEventListener('blur',()=>{paused=true;suspend()})
  window.addEventListener('focus',()=>{paused=false;resume()})
  document.addEventListener('close',resume,true)
  document.addEventListener('beforetoggle',e=>{
    if(e.target.matches('dialog')&&e.newState==='open'&&e.target!==picker)suspend()
  },true)
  return {paint,observe,suspend,resume,padClick,configure}
})()
