// Stable identity is independent of the wheel's current ordering.
const actionsView=(()=>{
  let filter='all',owner=null,context=null,retained=null,baseAction=null
  const parts=name=>[...new Set(name.split(/[／/]/).map(s=>s.trim()).filter(Boolean))]
  const normalize=s=>s.normalize('NFKC').trim().replace(/\s+/g,' ').toLowerCase()
  const primary=i=>parts(db.names[i])[0]||db.names[i]
  const aliases=i=>[...new Set([...parts(db.names[i]).slice(1),...(db.aliases?.[db.actionIds[i]]||[])])]
  const names=i=>[primary(i),...aliases(i)]
  function aliasInput(host,i){
    host.innerHTML='<label>别名<input autocomplete="off" maxlength="160" placeholder="选填，多个用逗号分隔"></label>'
    const input=host.querySelector('input')
    input.value=i==null?'':aliases(i).join('，')
    return input
  }
  function add(name){
    db.actionIds.push(crypto.randomUUID())
    return db.names.push(name)-1
  }
  function addNumbered(){
    const taken=new Set(db.names.flatMap((_,i)=>names(i).map(normalize)))
    let n=1
    while(taken.has('新行为 '+n))n++
    return add('新行为 '+n)
  }
  // A new layer member and its catalog ID must reach autosave together.
  function selectNew(index){
    current=index
    layers.include(db.actionIds[index])
    save()
    if(layers.current())scope('profile')
    else render()
  }
  function rename(i,value,extra){
    const [name,...legacy]=parts(value)
    if(!name||db.names.some((_,n)=>n!==i&&normalize(primary(n))===normalize(name)))return false
    const seen=new Set([normalize(name)]),list=[]
    for(const raw of [...legacy,...extra.split(/[,，、／/]/)]){
      const key=normalize(raw)
      if(key&&!seen.has(key)){list.push(raw.trim());seen.add(key)}
    }
    const removed=new Set(i==null?[]:aliases(i).map(normalize).filter(a=>!seen.has(a)))
    if(i==null)i=add(name)
    db.names[i]=name
    const id=db.actionIds[i]
    if(list.length)(db.aliases??={})[id]=list
    else delete db.aliases?.[id]
    if(removed.size)for(const p of db.profiles){
      if(p.gameNames?.[id]&&removed.has(normalize(p.gameNames[id])))delete p.gameNames[id]
      for(const [word,ref] of Object.entries(p.gameWords||{})){
        if(ref!==id)continue
        try{
          const [,gameName]=JSON.parse(word)
          if(removed.has(gameName))delete p.gameWords[word]
        }catch{continue} // Ignore unrecognized legacy dictionary keys.
      }
    }
    return i
  }
  const alias=i=>{
    const value=profile().gameNames?.[db.actionIds[i]]
    return value&&aliases(i).includes(value)?value:''
  }
  const title=i=>primary(i)+(alias(i)?'（'+alias(i)+'）':'')
  function lookup(name){
    const text=normalize(name)
    return db.names.flatMap((n,i)=>[n,...names(i)].some(s=>normalize(s)===text)?[i]:[])
  }
  function matched(i,name){
    const group=profile().libraryId
    for(const p of db.profiles){
      if(p!==layers.base()&&(!group||p.libraryId!==group))continue
      const value=names(i).find(s=>normalize(s)===normalize(name))
      if(value)(p.gameNames??={})[db.actionIds[i]]=value
    }
  }
  const catalog=()=>layerCatalog(db,layers)
  const usage=i=>db.profiles.filter(p=>layerMember(p,null,i,db.actionIds[i])||
    p.behaviorLayers?.some(l=>l.rows[db.actionIds[i]])||
    Object.keys(p.params).some(k=>k.startsWith(i+'|')))
  function list(){
    const sets=catalog(),id=layers.id()
    if(owner!==layers.base()||context!==id){
      const returning=owner===layers.base()&&!id
      if(owner!==layers.base())baseAction=null
      owner=layers.base();context=id;retained=null
      filter=layers.list().length&&sets.profile.length?'profile':'all'
      if(returning&&baseAction&&sets[filter].includes(db.actionIds.indexOf(baseAction)))
        current=db.actionIds.indexOf(baseAction)
      if(sets[filter].length&&!sets[filter].includes(current))current=sets[filter][0]
    }
    if(!sets[filter].length)filter='all'
    if(!sets.all.length){retained=null;return []}
    if(!sets.all.includes(current))current=sets[filter][0]
    if(!id)baseAction=db.actionIds[current]
    if(filter==='all'){retained=null;return sets.all}
    if(!sets.profile.includes(current))retained=db.actionIds[current]
    else if(retained===db.actionIds[current]||!db.actionIds.includes(retained))retained=null
    return retained?sets.all.filter(i=>sets.profile.includes(i)||db.actionIds[i]===retained):sets.profile
  }
  function scope(value,jump=false){
    owner=layers.base();context=layers.id()
    retained=null
    const sets=catalog()
    filter=value&&value!=='all'&&sets.profile.length?'profile':'all'
    const items=sets[filter]
    if(items.length){
      if(jump)current=items.find(i=>sides.some(s=>!profile().bindings[i]?.[s]?.length))??items[0]
      else if(!items.includes(current))current=items[0]
    }
    render()
  }
  function move(n){
    const items=list(),pos=items.indexOf(current)
    if(!items.length)return
    if(filter!=='all'&&items.length===1&&retained)return scope(false)
    current=items[((pos+n)%items.length+items.length)%items.length]
    render()
    if(retained&&retained!==db.actionIds[current]){
      const id=retained
      clearTimeout(move.timer)
      move.timer=setTimeout(()=>{
        if(id===retained&&id!==db.actionIds[current]){retained=null;render()}
      },430)
    }
  }
  function go(i){
    if(!catalog().all.includes(i))return
    const items=list(),delta=items.indexOf(i)-items.indexOf(current)
    if(!items.includes(i)){current=i;scope(false)}
    else move(delta)
  }
  function scopes(sets){
    const entries=[]
    if(sets.profile.length||filter==='profile')entries.push(['profile','本配置'])
    entries.push(['all','全部'])
    return entries
  }
  function stepScope(step){
    const entries=scopes(catalog()),i=entries.findIndex(([key])=>key===filter)
    scope(entries[(i+step+entries.length)%entries.length][0])
  }
  function mount(nav){
    nav.setAttribute('role','group')
    nav.ariaLabel='行为显示范围'
    nav.innerHTML='<button type="button" class="scopeLabel"><b></b> <span></span> ⇄</button>'
    const button=nav.firstElementChild
    button.onclick=()=>stepScope(1)
    button.oncontextmenu=e=>{e.preventDefault();e.stopPropagation();stepScope(-1)}
    button.onkeydown=e=>{
      if(!['ArrowLeft','ArrowRight'].includes(e.key))return
      e.preventDefault();e.stopPropagation()
      stepScope(e.key==='ArrowLeft'?-1:1)
    }
  }
  function paint(){
    list()
    const sets=catalog(),entries=scopes(sets)
    const [,label]=entries.find(([key])=>key===filter)
    for(const nav of document.querySelectorAll('.fiScopeNav')){
      nav.hidden=entries.length===1||(!layers.list().length&&!!nav.closest('#strip'))
      if(nav.hidden)continue
      if(!nav.firstElementChild)mount(nav)
      const center=nav.querySelector('.scopeLabel')
      center.firstElementChild.textContent=label
      center.lastElementChild.textContent=sets[filter].length
      center.title='行为显示范围 · '+label+' · '+sets[filter].length+' 个行为\n左键下一个，右键上一个'
    }
  }
  return {catalog,parts,names,primary,alias,aliasInput,add,addNumbered,selectNew,rename,title,lookup,normalize,matched,scope,move,go,list,paint,usage,get pinned(){return !!retained}}
})()

// Defaults belong to their editing domain. Returning a preset never
// promotes it into successful mapping history.
const bindingHistory=(()=>{
  const threshold=20
  function defaults(p,side,id){
    if(side==='out'||id==='陀螺仪'||id==='触摸板'||p.stickShape)return {...p}
    if(isDigital(id))return {trigger:'按下',hold:400,...p}
    return {threshold,gain:100,...p}
  }
  // Native records already carry their backend variant identity. Compare
  // editor snapshots only at the paths where the gyro UI stores view state.
  // Standalone browser previews have no SDK. They only write these three UI fields.
  const motionView=globalThis.freeInputMapping?.motionView??['camera','selected','focus']
  function stable(p){
    const motion=p?.motion,common=p?.operationTemplate?.common?.motion
    return JSON.stringify(p,(_,v)=>{
      if(!v||typeof v!=='object'||Array.isArray(v))return v
      const view=v===motion||v===common
      return Object.fromEntries(Object.keys(v).sort().filter(k=>!view||!motionView.includes(k)).map(k=>[k,v[k]]))
    })
  }
  function signature(side,p){
    const q={...p}
    // Operation identity is significant even when two settings look alike.
    if(q.editOperation)q.editOperation={id:q.editOperation.id,kind:q.editOperation.kind,slots:q.editOperation.slots}
    delete q.bindingId
    if(q.threshold===threshold)delete q.threshold
    if(q.gain===100)delete q.gain
    if(q.trigger==='按下')delete q.trigger
    if(q.hold===400)delete q.hold
    if(side==='in'){
      if(q.trigger!=='长按')delete q.hold
      if(q.trigger!=='双击')delete q.doubleMs
      if(q.trigger!=='松开')delete q.releaseMs
      if(q.trigger!=='组合键')for(const k of ['members','order','any','chordMs'])delete q[k]
      if(!q.exclusive)delete q.exclusive
    }else if(!q.repeat)delete q.hz
    return stable(q)
  }
  const context=()=>libraryKey(layers.current())
  // Keep native ordinals, including gaps left by other layers' presets.
  function records(i,side,id,origin=context()){
    const h=db.history[i],key=side+'|'+id
    const entries=[]
    if(h?.[side].includes(id)){
      const options=[h.settings?.[paramKey(side,id,i)]||{},...h.variants?.[key]||[]]
      for(const [variant,p] of options.entries()){
        const sources=h.layerSources?.[key]?.[variant]
        if(sources?.length?!sources.includes(origin):!!origin)continue
        entries.push({id,settings:defaults(p,side,id),variant,local:true})
      }
    }
    if(!entries.length&&side==='out'&&suggestions(i,origin)?.includes(id))
      entries.push({id,settings:{},local:true})
    return entries
  }
  function suggestions(i,key=context()){
    const id=db.actionIds[i]
    return key?db.layerSuggestions?.[id]?.[key]:db.libraryOutputs?.[id]
  }
  function ports(i,key=context()){
    const h=db.history[i],result={in:[],out:[]}
    for(const side of ['in','out'])for(const port of h?.[side]||[]){
      const origins=h.layerSources?.[side+'|'+port]
      if(origins?.length?origins.some(keys=>keys.length?keys.includes(key):!key):!key)result[side].push(port)
    }
    for(const port of suggestions(i,key)||[])if(!result.out.includes(port))result.out.push(port)
    return result
  }
  const preferred=entries=>entries
  function initial(i,side,id){
    const prior=records(i,side,id)[0]
    if(prior)return prior.settings
    if(side==='in'&&!profile().bindings[i]?.in.includes(id)&&stickLayout(id))
      return {stickShape:stickShape()}
    return {}
  }
  function options(i,side,id){return records(i,side,id).map(r=>r.settings)}
  function pick(side,id,p){
    profile().params[paramKey(side,id)]=structuredClone(p)
    bind(side,id,false,true)
  }
  function labels(side,entries,i){
    const names=entries.map(o=>{
      const p=defaults(o.settings,side,o.id)
      const title=portText(side,o.id,i,p)
      const origin=o.layerSources?.map(name=>name||'基础层').join(' / ')
      const space=p.motion?.stages?.space
      const detail=space?.on&&space.shape==='球形'&&Number.isFinite(space.dead)?' · 死区 '+space.dead+'°/s':''
      return (origin?origin+' · ':'')+title+detail
    })
    const seen=new Map()
    return names.map(name=>{
      if(names.indexOf(name)===names.lastIndexOf(name))return name
      const n=(seen.get(name)||0)+1
      seen.set(name,n)
      return name+' · 方案 '+n
    })
  }
  function choose(side,id,showAll=false){
    const entries=records(current,side,id)
    // A projected operation omits ownership details. Hand the index to the
    // native workspace even for a single preset, just like the review list.
    const native=typeof behaviorLink!=='undefined'&&behaviorLink&&
      entries.some(({settings:p})=>p.editOperation||p.instanceId||side==='in'&&p.touchInput?.length)&&
      behaviorLink.preset?.(side,id)
    // Device clicks take the unique local preset. The history chip
    // remains the explicit route to every recorded variant.
    const candidates=showAll?entries:preferred(entries)
    if(candidates.length<2){
      if(candidates.length===1){
        const {settings,variant}=candidates[0]
        if(native){native(variant);return true}
        // An explicit recall wins over an old unbound draft on either end.
        pick(side,id,settings)
        return true
      }
      return false
    }
    const dlg=document.createElement('dialog')
    dlg.className='studioDialog mappingReview'
    dlg.innerHTML='<h3>选择绑定</h3><section></section><footer><button>取消</button></footer>'
    dlg.querySelector('button').onclick=()=>dlg.close()
    const titles=labels(side,entries,current)
    for(const [index,{settings:p,variant}] of entries.entries()){
      const b=document.createElement('button')
      b.textContent=titles[index]
      b.onclick=()=>{dlg.close();if(native)native(variant);else pick(side,id,p)}
      dlg.querySelector('section').append(b)
    }
    dlg.onclose=()=>dlg.remove()
    document.body.append(dlg);dlg.showModal()
    return true
  }
  return {ports,stable,options,records,preferred,initial,choose,pick,signature,defaults,labels}
})()
