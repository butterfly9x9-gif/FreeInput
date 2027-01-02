// A library entry owns variants, each with its own full mapping and layout.
// Device choice never edits action names or the shared history.
const deviceLibrary=(()=>{
  let page=0
  // A tagged variant owns its descriptor. Generic profiles only remember
  // presentation data, never a source key that could start a live session.
  const offline=()=>layers.base().controller||layers.base().layout?.lastInput
  const source=()=>activeInput?.driver?activeInput:activeInput?null:offline()
  function remember(d){
    if(!d?.driver||d.temporary||layers.base().controller||mismatch())return false
    const {kind,name,driver,buttons,axes,order,ports,sensors,contacts,gyro,accel}=d
    const hint={kind,name,driver,buttons,axes,order,ports,sensors,contacts,gyro,accel}
    const state=layout()
    if(state.device===kind&&JSON.stringify(state.lastInput)===JSON.stringify(hint))return false
    state.lastInput=structuredClone(hint)
    state.device=kind
    return true
  }
  const group=p=>p.libraryId||p
  const same=(p,d)=>!!d&&!!p.controller&&p.controller.signature===d.signature&&p.controller.key===d.key
  const variants=p=>db.profiles.filter(v=>group(v)===group(p))
  function match(p,d){
    if(!d||d.temporary)return null
    const exact=variants(p).filter(v=>same(v,d))
    return exact.length===1?exact[0]:null
  }
  function mismatch(){
    const d=activeInput
    return !!d?.driver&&(layers.base().controller?!same(layers.base(),d):
      [...plan(layers.base(),d).refs.values()].some(r=>!r.mapped))
  }
  function setChannels(){
    const d=source()
    const n=d?.kind==='通用 HID'?d.axes:4
    hidAxes.splice(0,hidAxes.length,...Array.from({length:n},(_,i)=>'HidAxis'+(i+1)))
    const m=d?.kind==='通用 HID'?d.buttons:12
    hidKeys.splice(0,hidKeys.length,...Array.from({length:m},(_,i)=>'HidButton'+(i+1)))
    page=0
  }
  function select(index){
    layers.select(null)
    db.profile=index
    remember(activeInput)
    setChannels()
    clearBuild()
    $('#equipment').dataset.type=''
    save()
    render()
  }
  function attach(d){
    const found=match(layers.base(),d)
    if(found&&found!==layers.base())select(db.profiles.indexOf(found))
    else{
      setChannels()
      if(remember(d))save()
    }
  }
  function create(p){
    if(activeInput?.driver&&!activeInput.temporary)p.controller=structuredClone(activeInput)
    return p
  }
  function tagName(v,items){
    const tag=v.controller?.name||v.controller?.kind||'通用配置'
    const duplicate=items.filter(i=>i.controller?.name===v.controller?.name).length>1
    return tag+(duplicate?' · '+(v.controller?.key?.slice(-4)||String(items.indexOf(v)+1)):'')
  }
  function sidebar(){
    const all=new Set(),html=[]
    for(const p of db.profiles){
      if(all.has(group(p)))continue
      all.add(group(p))
      const items=variants(p)
      const currentGroup=items.includes(layers.base())
      const best=currentGroup?layers.base():match(p,activeInput)||p
      const button=(v,label,cls)=>'<button class="'+cls+'" data-profile="'+db.profiles.indexOf(v)+'" aria-pressed="'+(v===layers.base())+'">'+escapeText(label)+'</button>'
      html.push(button(best,p.name,'profileTitle'))
      if(!currentGroup)continue
      html.push('<div class="profileTags">')
      for(const v of items)html.push(button(v,tagName(v,items),'profileTag'))
      if(activeInput?.driver&&!same(layers.base(),activeInput)&&!match(layers.base(),activeInput))
        html.push('<button data-convert-input>＋ 适配当前手柄</button>')
      html.push('</div>'+profileLibrary.tools(items.length))
    }
    return html.join('')
  }
  function members(p){
    const a=p?.motion?.activation
    return [...(p?.members||[]),...(a?.members||[]),...(a?.key?[a.key]:[])]
  }
  function rewrite(p,get){
    const a=p?.motion?.activation
    for(const item of [p,a])if(item?.members)item.members=item.members.map(get)
    if(a?.key)a.key=get(a.key)
  }
  function type(label,switchPad=false,digital=[]){
    if(['陀螺仪','触摸板'].includes(label))return label
    if(sticks.includes(label))return 'stick'
    if(['LT','RT'].includes(label)&&!switchPad&&!digital.includes(label))return 'trigger'
    if(/^(HidAxis\d+|[LR]S [XY])$/.test(label))return 'axis'
    if(/[−+]$/.test(label)&&label.length>1)return 'half'
    return 'button'
  }
  function plan(p,d,inspect=true){
    const old=p.controller,kind=old?.kind||p.layout?.device||d?.kind||inputKinds[0]
    const origin=p.layout?.boards?.[kind]
    const target=d.ports
    const tagged=!!old&&same(p,d)
    const groups=origin?.bundles||[]
    const sameLayout=kind===d?.kind&&(kind!=='通用 HID'||tagged||!old)
    const digital=sameLayout?origin?.digital||[]:[]
    const refs=new Map(),withoutGravity=[]
    const root=id=>id.replace(/([XY]|\d)[−+]$/,'$1')
    const fits=id=>target.includes(root(id))&&(!/^Hid|^帽/.test(id)||tagged||!old&&origin&&kind===d.kind)
    const groupFor=id=>groups.find(g=>g.id===id)
    const oldType=id=>type(id,kind.startsWith('Switch'),origin?.digital)
    const newType=id=>type(id,d.kind.startsWith('Switch'),digital)
    const validGroup=id=>sameLayout&&groupFor(id)?.members.every(v=>!v||fits(v))
    function note(id,i){
      if(!refs.has(id)){
        const options=target.filter(v=>newType(v)===oldType(id))
        const mapped=(fits(id)&&oldType(id)===newType(id))||validGroup(id)?id:null
        refs.set(id,{id,options:id.startsWith('group-')||id.startsWith('part-')?[]:options,
          mapped,actions:new Set()})
      }
      refs.get(id).actions.add(i)
    }
    const settings=(i,id)=>p.params[i+'|in|'+id]||bindingHistory.records(i,'in',id,'')[0]?.settings||{}
    if(inspect)for(const [i,row] of Object.entries(p.bindings))for(const id of row.in){
      note(id,i)
      const params=settings(i,id)
      for(const m of members(params))note(m,i)
      if(id==='陀螺仪'&&d.gyro&&d.accel!=null&&!d.accel&&params.motion?.mode==='四元数')
        withoutGravity.push(db.names[i])
    }
    function board(){
      const next=sameLayout&&origin?structuredClone(origin):{open:[],labels:{},offsets:{}}
      next.bundles=next.bundles?.filter(g=>validGroup(g.id))
      return next
    }
    function apply(){
      const next=structuredClone(p)
      next.profileId=crypto.randomUUID()
      const get=id=>refs.has(id)?refs.get(id).mapped:id
      const used=new Map()
      for(const r of refs.values()){
        if(r.mapped==null)throw Error('请逐项选择替换或移除')
        if(!r.mapped)continue
        if(used.has(r.mapped))throw Error('多个控件指向了 '+r.mapped+'，请分别选择')
        used.set(r.mapped,r.id)
      }
      next.controller=structuredClone(d)
      const layout=next.layout??={open:[]}
      layout.device=d.kind
      const boards=layout.boards??={}
      boards[d.kind]=board()

      for(const [i,row] of Object.entries(next.bindings)){
        const kept=[]
        // Remove old addresses first, including when users swap two HID keys.
        for(const id of row.in)if(refs.has(id))delete next.params[i+'|in|'+id]
        for(const id of row.in){
          if(!refs.has(id)){kept.push(id);continue}
          const mapped=get(id),params=structuredClone(settings(i,id))
          // Never weaken a chord or an IMU gate by dropping its missing key.
          if(!mapped||members(params).some(k=>!get(k))){row.clearedin=true;continue}
          rewrite(params,get)
          if(params.editOperation&&next.operationInstances?.[params.editOperation.id])
            next.operationInstances[params.editOperation.id].endpoint=mapped
          if(kept.includes(mapped))throw Error('「'+db.names[i]+'」已有 '+mapped)
          kept.push(mapped)
          next.params[i+'|in|'+mapped]=params
        }
        row.in=kept
        if(row.auto?.in)delete row.auto
      }
      return next
    }
    return {refs,apply,board,withoutGravity}
  }
  async function preview(){
    const p=layers.base(),d=activeInput
    if(!d?.driver)return
    if(match(p,d)){
      select(db.profiles.indexOf(match(p,d)))
      paintLibrary()
      return
    }
    const dialog=document.createElement('dialog')
    dialog.className='studioDialog devicePreview'
    dialog.innerHTML='<header><h3>适配当前手柄</h3><button aria-label="关闭">×</button></header>'+
      '<main><div class="route"></div><p></p><section></section><p role="alert"></p><footer><button>取消</button><button data-apply></button></footer></main>'
    document.body.append(dialog)
    const find=q=>dialog.querySelector(q)
    const cancel=()=>dialog.close()
    find('header button').onclick=find('footer button').onclick=cancel
    dialog.onclose=()=>dialog.remove()
    const route=find('.route'),error=find('[role=alert]'),apply=find('[data-apply]')
    apply.textContent='保存手柄版本'
    route.textContent=p.name+'　→　'+d.name
    const review=plan(p,d,!behaviorLink)
    if(behaviorLink){
      const result=await behaviorLink.execute({op:'device',controller:d,board:review.board(),review:true},true)
      const check=result?.pending.find(item=>item.kind==='device')
      if(!check||p!==layers.base()||activeInput?.key!==d.key){
        dialog.remove()
        if(!check)mappingChip.notice('无法读取手柄适配信息，请重新打开预览')
        return
      }
      const missing=new Map(check.missing.map(m=>[m.port,m]))
      for(const ref of check.references){
        const m=missing.get(ref.port)
        review.refs.set(ref.port,{id:ref.port,options:m?.options||[],mapped:m?null:ref.port,
          actions:ref.actions.map(a=>db.actionIds.indexOf(a)).filter(i=>i>=0),
          scopes:ref.scopes.map(s=>s||'基础层'),gates:ref.gates})
      }
      review.withoutGravity=check.withoutGravity||[]
      review.drafts=(check.drafts||[]).map(({scope,action})=>
        (scope||'基础层')+' · '+(db.names[db.actionIds.indexOf(action)]||action))
    }
    function draw(){
      const rows=[...review.refs.values()].sort((a,b)=>Number(!!a.mapped)-Number(!!b.mapped))
      const n=rows.filter(r=>!r.mapped).length
      find('p').textContent=(n?n+' 项需要确认。':review.drafts?.length?'':'控件均可沿用。')+'原配置保留。移除组合成员或启停键会跳过依赖它的绑定。'
      if(review.drafts?.length)find('p').textContent+='原配置中以下映射已失效，保留后仍需调整。'+review.drafts.join('、')+'。'
      if(review.withoutGravity.length)find('p').textContent+='当前手柄缺少加速度计，「'+review.withoutGravity.join('」「')+'」将保留四元数设置，启动时跳过。'
      const area=find('section')
      area.replaceChildren()
      error.textContent=''
      for(const row of rows){
        const line=document.createElement('label')
        const text=document.createElement('span')
        text.textContent=nativeLabel(row.id,p.controller?.kind||p.layout?.device||inputKinds[0])
        const sub=document.createElement('small')
        const names=[...row.actions].map(i=>db.names[i])
        if(row.gates?.length)names.push('切换条件 · '+row.gates.join('、'))
        if(row.scopes?.length)names.unshift(row.scopes.join('、'))
        sub.textContent=names.join(' / ')
        text.append(sub)
        line.append(text)
        if(row.mapped){
          const label=nativeLabel(row.mapped,d.kind)
          line.append(label===text.firstChild.textContent?'保留':label)
        }
        else {
          const select=document.createElement('select')
          select.append(new Option('选择替换…','?'),...row.options.map(v=>new Option(nativeLabel(v,d.kind),v)),new Option(row.gates?.length?'移除相关绑定，缺少条件的层暂停':'移除相关绑定',''))
          select.onchange=()=>row.mapped=select.value==='?'?null:select.value
          line.append(select)
        }
        area.append(line)
      }
    }
    draw()
    apply.onclick=async()=>{
      if(p!==layers.base()||d.key!==activeInput?.key||d.signature!==activeInput?.signature){
        error.textContent='手柄或配置已变更，请重新打开预览';return
      }
      try{
        if([...review.refs.values()].some(row=>row.mapped==null))throw Error('请逐项选择替换或移除')
        if(variants(p).some(v=>same(v,d)))throw Error('已有这个手柄版本，请直接选择标签')
        if(behaviorLink){
          apply.disabled=true
          const map=Object.fromEntries([...review.refs].map(([key,row])=>[key,row.mapped]))
          const conversion={op:'device',controller:d,map,board:review.board()}
          if(review.refs.size&&[...review.refs].some(([key,row])=>key!==row.mapped)){
            const preview=await behaviorLink.execute({...conversion,review:true},true)
            const reviewPlan=preview?.pending.find(item=>item.kind==='device')
            if(!reviewPlan)throw Error('无法确认替换结果，请重新打开预览')
            const conflict=reviewPlan.missing.find(item=>item.reason==='duplicate replacement')
            if(conflict)throw Error('同一操作层内的控件不能替换为同一个输入，请调整替换选项')
            if(reviewPlan.missing.length)throw Error('这些控件需要重新选择 · '+reviewPlan.missing.map(item=>item.port).join('、'))
            if(!dialog.open||p!==layers.base()||d.key!==activeInput?.key||d.signature!==activeInput?.signature)throw Error('手柄或配置已变更，请重新打开预览')
          }
          const result=await behaviorLink.execute(conversion)
          if(!result)throw Error('无法适配，请检查替换控件与设备能力')
          select(db.profile)
        }else{
          const next=review.apply()
          next.libraryId=p.libraryId??=crypto.randomUUID()
          select(db.profiles.push(next)-1)
        }
        dialog.close()
        paintLibrary()
      }catch(e){apply.disabled=false;error.textContent=e.message}
    }
    dialog.showModal()
  }
  function showAxis(id){
    const index=hidAxes.indexOf(parentAxis(id))
    if(index>=0)page=Math.floor(index/4)
  }
  document.addEventListener('click',e=>{
    if(e.target.dataset?.hidPage==null)return
    page=Number(e.target.dataset.hidPage)
    render()
  })
  return {attach,select,create,sidebar,showAxis,preview,source,offline,mismatch,plan,match,variants,tagName,get page(){return page}}
})()
