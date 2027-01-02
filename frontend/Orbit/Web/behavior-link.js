// This transport exists only in the mapping host. Browser previews remain local.
const behaviorLink=window.freeInputMapping&&(()=>{
  const type='freeinput-mapping',bridge=window.chrome.webview
  const workspace=workspaceDraft(window.freeInputMapping)
  let starting=false
  let revision=window.freeInputMapping.revision,sequence=0,flight=null,queued=false,finish=false,refreshPending=false
  let pending=[],owner=null,waiters=[],error=''
  let issues={},layerIssues={},unsupported=null
  const blocked=id=>unsupported?.has(id)??false
  const here=()=>owner===layers.base()&&pending.find(item=>item.index===current&&(item.layer||'')===layers.id())
  const sideName=side=>side==='in'?'输入':'输出'

  // Only one write at a time. A newer edit supersedes the previous display
  // decision, but still uses the revision acknowledged by the native store.
  function send(task){
    if(starting||flight||!queued)return
    queued=false
    const {command,submitted}=workspace.prepare(db,revision)
    flight={id:++sequence,profile:layers.base(),finish,submitted,task,transaction:command.transaction}
    if(task?.undo){
      delete command.edits
      command.undo=task.undo
    }else if(task){command.commands=[task.operation];command.preview=task.preview}
    const catalog=unsupported?undefined:families.slice(2).flatMap(m=>[...ports(m),'L3','R3'].map(k=>m+' / '+k))
    bridge.postMessage({type,id:sequence,revision,...command,finish,catalog,
      physical:activeInput?.driver?activeInput:undefined,inputBoard:activeInput?.kind,
      connected:activeInput?.driver?{ports:activeInput.ports,accel:activeInput.accel,contacts:activeInput.contacts}:undefined,
      sourceKey:activeInput?.key,order:activeInput?.order})
  }
  function save(){
    queued=true
    send()
  }
  // Coalesce edits before preparing a plan. Only the final acknowledgement
  // carries the version the chip may request, never an earlier autosave.
  function prepare(){
    finish=true
    return flush()
  }
  function execute(operation,preview,undo){
    return submit(()=>operation,preview,undo)
  }
  async function submit(build,preview=false,undo=null){
    const target=profile()
    while(flight||starting)await new Promise(resolve=>waiters.push(resolve))
    if(!preview){
      // Commit pending local work separately. The undo journal may own
      // the command, never an earlier edit that happened to be in flight.
      const draft=workspace.prepare(db,revision).command
      if((!revision||draft.edits.length)&&!await flush())return null
      while(flight||starting)await new Promise(resolve=>waiters.push(resolve))
    }
    if(target!==profile())return null
    const operation=build()
    if(!operation&&!undo)return null
    return new Promise(resolve=>{
      queued=true
      send({operation,preview,resolve,undo})
    })
  }
  // An index is meaningful only within the ordered choices that were shown.
  // Autosave may advance the revision without changing those choices.
  function selection(read){
    const target=profile(),action=db.actionIds[current],offered=structuredClone(read())
    return (operation,preview=false)=>submit(()=>{
      if(target!==profile()||action!==db.actionIds[current]||!workspace.equal(offered,read())){
        mappingChip.notice('候选已变化，请重新选择')
        return null
      }
      return {...operation,action,revision,...(layers.id()?{layer:layers.id()}:{})}
    },preview)
  }
  function settle(report){
    finish=false
    for(const resolve of waiters)resolve(report)
    waiters=[]
  }
  async function drain(){
    if(detail.flushGyro&&!await detail.flushGyro())return false
    if(flight||starting)await new Promise(resolve=>waiters.push(resolve))
    return !error
  }
  bridge.addEventListener('message',({data})=>{
    if(data?.type==='freeinput-started'){
      if(data.expected!==revision)return
      revision=data.revision
      if(workspace.started(db,data.document))render()
      return
    }
    if(data==='flush-workspace'){
      drain().then(ok=>bridge.postMessage(ok?'workspace-saved':'workspace-unsaved'),
        ()=>bridge.postMessage('workspace-unsaved'))
      return
    }
    if(data?.type!==type||data.id!==flight?.id)return
    const sent=flight
    flight=null
    if(sent.task&&(data.error||sent.task.preview)){
      sent.task.resolve(data.error?null:data)
      if(data.error){mappingChip.notice('无法应用 · '+data.error)}
      if(queued)send()
      else settle(null)
      return
    }
    if(data.error){
      queued=false
      error=data.error
      settle(null)
      mappingChip.notice('未保存 · '+error)
      return
    }
    if(data.revision!==revision)data.transaction=sent.transaction
    revision=data.revision
    const updated=workspace.accept(db,sent.submitted,data.document)||refreshPending
    refreshPending=queued&&updated
    if(sent.task?.undo)current=Math.max(0,Math.min(current,db.names.length-1))
    sent.task?.resolve(data)
    if(queued){send();return}
    if(updated)layers.refresh()
    data.pending=workspace.pending(data.document,data.pending)
    let changed=updated||!!error||owner!==sent.profile||JSON.stringify(pending)!==JSON.stringify(data.pending)
    quickPair.configure(data.quickRules)
    if(padDefaults.accept(sent.profile,data.padRoutes))changed=true
    if(data.unsupported){
      unsupported=new Set(data.unsupported)
      changed=true
    }
    const nextIssues=data.issues||{}
    changed||=JSON.stringify(issues)!==JSON.stringify(nextIssues)
    const nextLayers=data.layerIssues||{}
    changed||=JSON.stringify(layerIssues)!==JSON.stringify(nextLayers)
    issues=nextIssues
    layerIssues=nextLayers
    error=''
    owner=sent.profile
    pending=data.pending
    data.submitted=sent.submitted
    settle(data)
    if(changed&&owner===layers.base()){
      render()
      if(overlay.open&&overlay.dataset.page==='library'&&!overlay.querySelector('.inlineName'))paintLibrary()
    }
  })
  function hint(side){
    if(error&&!side)return '<span>未保存 · '+escapeText(error)+'</span>'
    const item=here()
    if(!item||side&&side!==item.side){
      if(side||owner!==layers.base())return ''
      const layer=layers.id(),feedback=layerIssues[layer]
      const message=layer?feedback?.actions?.[db.actionIds[current]]||feedback?.status:issues[current]
      return message?'<span role="status">'+escapeText(message)+'</span>':''
    }
    const label=sideName(item.side)
    const title=item.kind==='conflict'?label+'冲突':item.kind==='review'?'确认'+label:'选择'+label
    return '<button data-resolve'+(side?' data-end="'+side+'"':'')+'>'+title+'　↗</button>'
  }
  function panel(title,message){
    const dialog=document.createElement('dialog')
    dialog.className='studioDialog mappingReview'
    dialog.innerHTML='<h3></h3><p></p><section></section><footer><button autofocus>关闭</button></footer>'
    dialog.querySelector('h3').textContent=title
    dialog.querySelector('p').textContent=message
    dialog.querySelector('button').onclick=()=>dialog.close()
    dialog.onclose=()=>dialog.remove()
    document.body.append(dialog)
    dialog.showModal()
    return dialog
  }
  function choose(){
    const item=here()
    if(!item)return false
    const {side,available,rivals}=item
    const taken=!available.length
    const prompt=taken?'常用选项已被占用，请指定其他控件。':
      rivals.length?'与「'+rivals.map(i=>db.names[i]).join('、')+'」有相同候选，请手动确认。':
      '选择后将使用该行为保存的参数。'
    const dlg=panel(db.names[current]+' · 选择'+sideName(side),prompt)
    const list=dlg.querySelector('section')
    // Native choices already include the resolved board and operation owner.
    // Keep one row per option. Only absent ports are shown as unavailable.
    const select=selection(here)
    const titles=bindingHistory.labels(side,item.options,current)
    for(const [choice,option] of item.options.entries()){
      const b=document.createElement('button')
      b.textContent=titles[choice]+(option.unavailable?'　不可用':option.keepCommon?'　沿用当前共用设置':'')
      b.disabled=!!option.unavailable
      b.onclick=async()=>{
        dlg.close()
        if(side==='out'&&mode==='out')family=option.id.split(' / ')[0]
        if(option.id.startsWith('group-')||option.id.startsWith('part-')){
          // Rebuilding a split or composite control still needs its editor.
          bindingHistory.pick(side,option.id,option.settings)
          return
        }
        await select({op:'choose',side,port:option.id,choice})
      }
      list.append(b)
    }
    for(const id of memory()[side])if(!available.includes(id)){
      const b=document.createElement('button')
      b.disabled=true
      const who=db.names.filter((_,i)=>profile().bindings[i]?.[side].includes(id)&&
        (!layers.current()||layers.current().rows[db.actionIds[i]]))
      b.textContent=portText(side,id,current)+(who.length?'　已用于'+who.join('、'):'　不可用')
      list.append(b)
    }
    const more=document.createElement('button')
    more.textContent='前往'+sideName(side)
    more.onclick=()=>{dlg.close();changeMode(side)}
    dlg.querySelector('footer').append(more)
    return true
  }
  function details(checks=[],partial=[],warnings=[]){
    const dlg=panel('映射检查',checks.length?'以下映射暂不运行，其余完整映射仍可使用。':
      partial.length?'以下行为仍可运行，仅跳过不可用的输入。':'切换操作层时，基础层会暂停。')
    const section=dlg.querySelector('section')
    for(const [title,reasons] of [['操作层切换',warnings],['本次跳过',checks],['仅使用可用输入',partial]]){
      if(!reasons.length)continue
      if(warnings.length||checks.length&&partial.length){
        const heading=document.createElement('h4')
        heading.textContent=title
        section.append(heading)
      }
      for(const reason of reasons){
        const text=document.createElement('div')
        text.textContent=reason
        section.append(text)
      }
    }
  }
  function startingOutput(value){
    if(starting===value)return
    starting=value
    if(!starting){
      if(queued)send()
      else settle(null)
    }
  }
  function flush(){
    const done=new Promise(resolve=>waiters.push(resolve))
    save()
    return done
  }
  if(window.freeInputMapping.recovered)
    window.addEventListener('load',()=>panel('已从备份恢复','主配置文件缺失或损坏。已载入上一次有效备份，请核对最近的修改。'),{once:true})
  function rebase(snapshot,ack){
    workspace.accept(snapshot,ack.submitted,ack.document)
  }
  function preset(side,port){
    const select=selection(()=>bindingHistory.records(current,side,port))
    return async variant=>{
      const operation={op:'bind',side,port,variant}
      if(side!=='in'||!touchModel.isPad(port))return select(operation)
      const action=db.actionIds[current],layer=layers.id()
      const plan=await select(operation,true)
      if(!plan)return
      const conflict=plan.pending?.find(item=>item.action===action&&item.side===side&&
        (item.layer||'')===(layer||'')&&item.options?.some(o=>o.port===port&&o.keepCommon))
      if(!conflict)return select(operation)
      const dlg=panel(db.names[current]+' · 选择输入','这个区域已有其他行为在使用。继续会保留它们的共用设置。')
      const button=document.createElement('button')
      button.textContent='沿用当前共用设置'
      button.onclick=()=>{dlg.close();select({...operation,keepCommon:true})}
      dlg.querySelector('section').append(button)
    }
  }
  return {open:workspace.open,startingOutput,execute,preset,undo:id=>execute(null,false,id),rebase,save,prepare,flush,drain,hint,choose,details,blocked}
})()
