// The workspace owns the route table. A focused default is a private
// parameter draft: opening it never attaches ports to the wheel selection.
const padDefaults=(()=>{
  let owner,table=window.freeInputMapping?.padRoutes||{},draft
  function accept(base,next){
    if(!next)return false
    const changed=owner!==base||bindingHistory.stable(table)!==bindingHistory.stable(next)
    owner=base;table=next
    return changed
  }
  const enabled=model=>{
    const entry=layers.effective().padDefaults?.[model]
    return !!entry&&entry.enabled!==false
  }
  function toggle(model){
    const options=layers.effective().padDefaults??={}
    const on=enabled(model)
    const settings=options[model]??={}
    settings.enabled=!on
    save();render()
  }
  function switchMarkup(model){
    return '<button type="button" class="padDefaultSwitch" role="switch" data-pad-defaults="'+model+'" aria-checked="'+enabled(model)+
      '" aria-description="仅作用于当前操作层的 '+model+'。按位置映射可用控件，单独绑定的输入优先。中键可停用单项，右键修改参数后独立为行为。"><i aria-hidden="true"></i>整套映射</button>'
  }
  function paint(panel){
    const button=panel.querySelector('[data-pad-defaults]')
    if(button)button.ariaChecked=String(enabled(button.dataset.padDefaults))
  }
  function routes(side,id){
    owner??=layers.base()
    if(owner!==layers.base())return []
    return (table[layers.id()]||[]).filter(r=>r[side==='in'?'input':'output']===id&&enabled(r.output.split(' / ')[0]))
  }
  const direct=(input,output)=>routes('in',input).some(r=>r.output===output&&!r.disabled&&!r.occupied)
  const caption=r=>partLabel(r.input)+' → '+partLabel(r.output)
  function hint(side,id){
    const pairs=routes(side,id)
    if(!pairs.length)return
    return pairs.map(r=>'整套映射 · '+caption(r)+(r.disabled?'（已停用）':r.targetOccupied?'（独立输出优先）':r.occupied?'（已有独立绑定）':'')).join('\n')
  }
  function options(side,id,add){
    for(const route of routes(side,id)){
      const model=route.output.split(' / ')[0]
      const input=route.input
      add((route.disabled?'恢复':'停用')+'默认映射 · '+model,()=>{
        const settings=layers.effective().padDefaults[model]
        const muted=new Set(settings.disabled)
        if(route.disabled)muted.delete(input)
        else muted.add(input)
        settings.disabled=[...muted]
        clearBuild();save();render()
      },'default')
    }
  }
  function view(){
    if(draft&&(draft.owner!==layers.effective()||draft.index!==current))leave()
    return draft?.view
  }
  function leave(){
    if(!draft)return
    draft=null
    document.querySelector('#strip .defaultHeading')?.remove()
  }
  function label(index){
    return view()&&index===current?'整套映射':db.names[index]
  }
  function link(button){
    if(!view())return
    const apply=button.ariaPressed==='false'&&draft.side==='in'&&draft.id!=='触摸板'&&draft.id!==gyroId
    button.dataset.defaultApply=String(apply)
    if(!button.disabled)button.textContent=apply?'应用为独立行为':'切回「'+db.names[current]+'」'
    button.title=apply?'用当前操作替换默认映射':'返回当前行为，保留整套映射'
  }
  function inspect(side,id){
    leave()
    const base=layers.effective()
    if(base.bindings[current]?.[side].includes(id))return
    const choices=routes(side,id).filter(r=>!r.occupied&&!r.disabled)
    if(!choices.length)return
    const input=choices[0].input
    // Output edits address a single target. The compiler groups compatible
    // routes for physical edits and verifies ownership again at commit.
    const pairs=side==='out'?choices:choices.filter(r=>r.group===choices[0].group)
    const row={in:[input],out:pairs.map(r=>r.output)}
    const params={}
    const model={...base,bindings:{[current]:row},params,axisDrafts:{},stickDrafts:{}}
    const source=structuredClone(choices[0].source)
    if(sticks.includes(input)){
      source.stickShape=stickShape(false)
      source.stickRanges=[{kind:'whole',lo:0,hi:100}]
    }
    if(input==='触摸板'){
      model.touchBoard=structuredClone(base.touchBoard||{version:6,zones:[touchModel.zone('区域 1')],overlap:false,flipX:false,flipY:false,angle:0})
      model.touchBoard.raw=true
    }
    params[paramKey('in',input)]=bindingHistory.defaults(source,'in',input)
    for(const {output,target} of pairs){
      const p=structuredClone(target),a=analogOutput.defaultBinding(output)
      if(a&&!p.analogOutput)p.analogOutput=a
      params[paramKey('out',output)]=p
    }
    draft={owner:base,view:model,index:current,side,id,pairs,initial:structuredClone(params)}
  }
  function commit(){
    const temp=view()
    if(!temp||!behaviorLink)return false
    const job=draft
    const {index,owner:base,initial,side,id,pairs}=job
    const key=paramKey(side,id,index)
    const settings=temp.params[key]
    if(!settings||!temp.bindings[index].in.length||!temp.bindings[index].out.length)return false
    // Coalesce pointer samples while the native promotion is being saved.
    if(job.pending)return true
    // Debounce identical drafts. Only promotePad interprets defaults and
    // inactive settings to decide whether this edit creates an action.
    const signature=p=>{
      const value={...p}
      delete value.editOperation
      return bindingHistory.stable(value)
    }
    if(signature(initial[key])===signature(settings))return false
    const {input,output}=pairs[0]
    const sent=structuredClone(settings)
    job.pending=behaviorLink.execute({op:'promotePad',layer:layers.id(),input,output,side,
      initial:initial[key],settings:sent}).then(ack=>{
      job.pending=null
      if(!ack)return false
      if(layers.effective()!==base||draft!==job)return true
      const latest=temp.params[key]
      if(!ack.affected.length){
        initial[key]=sent
        if(latest&&signature(latest)!==signature(sent))commit()
        return true
      }
      const i=db.actionIds.indexOf(ack.affected[0])
      if(i<0)return true
      leave()
      current=i
      if(latest&&signature(latest)!==signature(sent)){
        const saved=settingsFor(side,id,i)
        const edit={...latest,editOperation:saved.editOperation}
        if(!edit.editOperation)delete edit.editOperation
        rememberSettings(side,id,edit,i)
        save()
      }
      render()
      return true
    })
    return true
  }
  const pending=()=>draft?.pending??true
  function strip(track){
    if(!view())return false
    track.innerHTML='<button class="defaultHeading" type="button" aria-pressed="true">整套映射</button>'
    const key=track.firstChild
    key.title=draft.pairs.map(caption).join('\n')+'\n修改参数后自动创建独立行为'
    key.onclick=e=>{e.stopPropagation();leave();render()}
    const button=detail.querySelector('#bind')
    if(button)link(button)
    return true
  }
  document.addEventListener('click',e=>{
    if(!draft||!e.target.closest?.('#detail'))return
    const button=e.target.closest('#bind')
    if(button&&button.dataset.defaultApply!=='true'){
      e.preventDefault();e.stopImmediatePropagation()
      leave();render()
    }else if(e.target.closest('#newAction,.fiScopeNav,.layerPicker')){
      leave();render()
    }
  },true)
  return {enabled,label,link,direct,accept,toggle,switchMarkup,paint,hint,options,view,inspect,commit,pending,leave,strip}
})()
