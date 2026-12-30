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
    if(layers.current())scope('layer')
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
  const used=i=>catalog().profile.includes(i)
  function list(){
    const sets=catalog(),id=layers.current()?.id
    if(owner!==layers.base()||context!==id){
      const returning=owner===layers.base()&&!id
      if(owner!==layers.base())baseAction=null
      owner=layers.base();context=id;retained=null
      // The wheel and focused control follow the same editor. An empty
      // base has no local rows, so restore its last library selection.
      if(layers.list().length){
        filter=sets.layer.length?'layer':'all'
        if(returning&&filter==='all')current=Math.max(0,db.actionIds.indexOf(baseAction))
      }else if(filter==='layer')filter='profile'
      if(!sets[filter].length)filter='all'
      if(!sets[filter].includes(current))current=sets[filter][0]
    }
    if(!id)baseAction=db.actionIds[current]
    // Removing the last layer from base does not change the editor ID.
    // Never keep a scope that disappeared, or pin another layer's action
    // after the last member was deleted.
    if(filter==='layer'){
      if(!layers.list().length)filter=sets.profile.length?'profile':'all'
      else if(id&&!sets.layer.length)filter='all'
    }
    if(filter==='all'){retained=null;return sets.all}
    if(retained&&!db.actionIds.includes(retained))retained=null
    if(!sets[filter].includes(current))retained=db.actionIds[current]
    else if(retained===db.actionIds[current])retained=null
    if(!retained)return sets[filter]
    return sets.all.filter(i=>sets[filter].includes(i)||db.actionIds[i]===retained)
  }
  function scope(value,jump=false){
    owner=layers.base();context=layers.current()?.id
    retained=null
    const sets=catalog(),key=typeof value==='string'?value:value?'profile':'all'
    filter=sets[key].length?key:'all'
    const items=sets[filter]
    if(jump)current=items.find(i=>sides.some(s=>!profile().bindings[i]?.[s]?.length))??items[0]
    else if(!items.includes(current))current=items[0]
    render()
  }
  function move(n){
    const items=list(),pos=items.indexOf(current)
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
    const items=list(),delta=items.indexOf(i)-items.indexOf(current)
    if(!items.includes(i)){current=i;scope(false)}
    else move(delta)
  }
  function scopes(sets){
    const entries=[]
    if(layers.list().length&&(sets.layer.length||filter==='layer'))entries.push(['layer',layers.current()?.name||'基础层'])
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
    nav.innerHTML='<button type="button" data-scope-step="-1" aria-label="上一个行为范围"></button>'+
      '<button type="button" class="scopeLabel"><b></b> <span></span></button>'+
      '<button type="button" data-scope-step="1" aria-label="下一个行为范围"></button>'
    for(const button of nav.children)button.onclick=()=>stepScope(Number(button.dataset.scopeStep||1))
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
      center.title='行为显示范围 · '+label+' · '+sets[filter].length+' 个行为'
    }
  }
  return {parts,primary,alias,aliasInput,add,addNumbered,selectNew,rename,title,lookup,normalize,matched,scope,move,go,list,paint,used,get pinned(){return !!retained}}
})()

// Defaults belong to their editing domain. Returning a preset never
// promotes it into successful mapping history.
const bindingHistory=(()=>{
  function defaults(p,side,id){
    if(side==='out'||id==='陀螺仪'||id==='触摸板')return {...p}
    if(isDigital(id))return {trigger:'按下',hold:400,...p}
    return {threshold:20,gain:100,...p}
  }
  const viewFields=new Set(['camera','expanded','panelOpen','viewport','selected','focus'])
  const stable=p=>JSON.stringify(p,(key,v)=>viewFields.has(key)?undefined:v&&typeof v==='object'&&!Array.isArray(v)?
    Object.fromEntries(Object.keys(v).sort().map(k=>[k,v[k]])):v)
  function signature(side,p){
    const q={...p}
    // Operation identity is significant even when two settings look alike.
    if(q.editOperation)q.editOperation={id:q.editOperation.id,kind:q.editOperation.kind,slots:q.editOperation.slots}
    delete q.bindingId
    if(q.threshold===20)delete q.threshold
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
  const context=()=>layers.current()?.name||''
  // Keep the native ordinal stable. Only the display order changes when
  // switching layers. An untagged preset can still be recalled manually.
  function records(i,side,id,origin=context()){
    const h=memory(i),sources=h.layerSources?.[side+'|'+id]||[]
    const entries=options(i,side,id).map((settings,variant)=>{
      const layerSources=sources[variant]||[]
      return {id,settings,variant,layerSources,local:layerSources.includes(origin)}
    })
    return entries.sort((a,b)=>Number(b.local)-Number(a.local))
  }
  function preferred(entries){
    return entries[0]?.local?entries.filter(o=>o.local):entries
  }
  function initial(i,side,id){
    const h=memory(i),key=side+'|'+id
    const found=h.layerSources?.[key]?.findIndex(names=>names.includes(context()))
    return found>0?h.variants?.[key]?.[found-1]:h.settings?.[paramKey(side,id,i)]
  }
  function options(i,side,id){
    const h=memory(i)
    if(!h?.[side].includes(id))return []
    const prior=h.variants?.[side+'|'+id]||[]
    const all=[h.settings?.[paramKey(side,id,i)]||{},...prior]
    if(typeof behaviorLink!=='undefined'&&behaviorLink)return all.map(p=>defaults(p,side,id))
    return [...new Map(all.map(p=>[signature(side,p),defaults(p,side,id)])).values()]
  }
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
      entries.some(({settings:p})=>p.editOperation||p.instanceId)&&
      behaviorLink.preset(side,id)
    // Device clicks take the unique local preset. The history chip
    // remains the explicit route to every recorded variant.
    const candidates=showAll?entries:preferred(entries)
    if(candidates.length<2){
      if(native&&candidates.length===1){native(candidates[0].variant);return true}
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
  return {stable,options,records,preferred,initial,choose,pick,signature,defaults,labels}
})()
