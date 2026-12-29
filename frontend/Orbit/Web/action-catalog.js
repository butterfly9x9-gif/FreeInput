// Stable identity is independent of the wheel's current ordering.
const actionsView=(()=>{
  let filtered=false,owner=null,retained=null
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
      if(p!==profile()&&(!group||p.libraryId!==group))continue
      const value=names(i).find(s=>normalize(s)===normalize(name))
      if(value)(p.gameNames??={})[db.actionIds[i]]=value
    }
  }
  const used=i=>sides.some(s=>profile().bindings[i]?.[s]?.length)
  const indices=()=>db.names.map((_,i)=>i)
  function list(){
    if(owner!==profile()){
      owner=profile();retained=null
      if(filtered&&!indices().some(used))filtered=false
      if(filtered&&!used(current))current=indices().find(used)
    }
    if(!filtered)return indices()
    if(retained&&!db.actionIds.includes(retained))retained=null
    if(!used(current))retained=db.actionIds[current]
    else if(retained===db.actionIds[current])retained=null
    return indices().filter(i=>used(i)||db.actionIds[i]===retained)
  }
  function scope(value,jump=false){
    owner=profile()
    retained=null
    const items=indices().filter(used)
    filtered=!!value&&items.length>0
    if(filtered&&jump)current=items.find(i=>sides.some(s=>!profile().bindings[i][s].length))??items[0]
    else if(filtered&&!used(current))current=items[0]
    render()
  }
  function move(n){
    const items=list(),pos=items.indexOf(current)
    if(filtered&&items.length===1&&retained)return scope(false)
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
  function paint(){
    list()
    const n=indices().filter(used).length
    const button=$('#scopeChoice')
    button.textContent=(filtered?'本配置 '+n:'全部 '+db.names.length)+' ⇄'
    button.title=filtered?'查看全部行为':'仅查看本配置已使用的行为'
    button.disabled=!n&&!filtered
    button.onclick=()=>scope(!filtered)
  }
  return {parts,primary,alias,aliasInput,add,rename,title,lookup,normalize,matched,scope,move,go,list,paint,used,get pinned(){return !!retained}}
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
    const names=entries.map(o=>portText(side,o.id,i,defaults(o.settings,side,o.id)))
    const seen=new Map()
    return names.map(name=>{
      if(names.indexOf(name)===names.lastIndexOf(name))return name
      const n=(seen.get(name)||0)+1
      seen.set(name,n)
      return name+' · 方案 '+n
    })
  }
  function choose(side,id){
    const entries=options(current,side,id)
    // A projected operation omits ownership details. Hand the index to the
    // native workspace even for a single preset, just like the review list.
    const native=typeof behaviorLink!=='undefined'&&behaviorLink&&
      entries.some(p=>p.editOperation||p.instanceId)&&
      behaviorLink.preset(side,id)
    if(entries.length<2){
      if(native&&entries.length===1){native(0);return true}
      return false
    }
    const dlg=document.createElement('dialog')
    dlg.className='studioDialog mappingReview'
    dlg.innerHTML='<h3>选择绑定</h3><section></section><footer><button>取消</button></footer>'
    dlg.querySelector('button').onclick=()=>dlg.close()
    const titles=labels(side,entries.map(settings=>({id,settings})),current)
    for(const [index,p] of entries.entries()){
      const b=document.createElement('button')
      b.textContent=titles[index]
      b.onclick=()=>{dlg.close();if(native)native(index);else pick(side,id,p)}
      dlg.querySelector('section').append(b)
    }
    dlg.onclose=()=>dlg.remove()
    document.body.append(dlg);dlg.showModal()
    return true
  }
  return {stable,options,choose,pick,signature,defaults,labels}
})()
