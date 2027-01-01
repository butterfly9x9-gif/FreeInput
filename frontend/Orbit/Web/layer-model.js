// The selected editor is ephemeral. Runtime always receives the base and
// stable-ID overrides together. Never serialize the selected editor as base.
function layerModel(document,stable=JSON.stringify){
  let editor=null
  const base=()=>document.profiles[document.profile]
  const list=()=>base().behaviorLayers||[]
  const same=(a,b)=>a===b||JSON.stringify(a)===JSON.stringify(b)
  const extras=['touchBoard','axisDrafts','stickDrafts']
  const current=()=>editor?.base===base()?list().find(l=>l.id===editor.id):null
  const effective=()=>current()?editor.view:base()
  const id=()=>current()?.id||''
  // An acknowledgement may include new rows, implicit choices or a batch
  // undo. Retain the view identity held by dialogs and pointer sessions.
  function refresh(){
    if(!editor||editor.base!==base())return
    const view=editor.view
    select(editor.id)
    if(!editor)return
    for(const key of Object.keys(view))if(!(key in editor.view))delete view[key]
    Object.assign(view,editor.view)
    editor.view=view
  }
  const flags=['auto','clearedin','clearedout','deferOut']
  function select(id){
    const source=base(),layer=list().find(l=>l.id===id)
    editor=null
    if(!layer)return
    const {bindings,params}=structuredClone({bindings:source.bindings,params:source.params})
    // A library hit is a suggestion, not the base layer's running binding.
    // Keep deliberate sparse overrides live. Give a new local edit its own
    // endpoints so the other end is solved against this library alone.
    const isolated=new Set()
    if(layer.name)for(const i of layerCatalog(document,{base},layer).all){
      const patch=layer.rows[document.actionIds[i]]
      if(!patch||patch.member&&((patch.in&&patch.out)||(!patch.in&&!patch.out))){
        isolated.add(String(i))
        delete bindings[i]
      }
    }
    for(const k of Object.keys(params))if(isolated.has(k.split('|',1)[0]))delete params[k]
    const baseline=structuredClone({bindings,params})
    const view={...source,bindings,params}
    for(const key of extras)view[key]=structuredClone(layer[key]??source[key])
    for(const row of Object.values(bindings))for(const key of flags)delete row[key]
    for(const [action,patch] of Object.entries(layer.rows)){
      const i=document.actionIds.indexOf(action)
      if(i<0)continue
      const row=bindings[i]??={in:[],out:[]}
      for(const side of ['in','out'])if(patch[side])row[side]=patch[side].slice()
      for(const [k,v] of Object.entries(patch.params||{}))params[i+'|'+k]=structuredClone(v)
      for(const key of flags)if(patch[key])row[key]=structuredClone(patch[key])
    }
    editor={id,base:source,view,baseline,isolated}
  }
  function collect(){
    const layer=current()
    if(!layer)return
    const {view,baseline}=editor
    const next={}
    for(const [idx,row] of Object.entries(view.bindings)){
      const id=document.actionIds[idx]
      if(!id)continue
      // Explicitly disabling an action masks both ends, even if a missing
      // end is supplied on the base layer later.
      const prior=layer.rows[id]
      const off=prior?.in?.length===0&&prior?.out?.length===0&&!row.in.length&&!row.out.length
      const patch=off?{in:[],out:[]}:{}
      for(const side of ['in','out']){
        if(prior?.[side]||!same(row[side],baseline.bindings[idx]?.[side]||[]))patch[side]=row[side].slice()
      }
      if(prior?.member)patch.member=true
      for(const key of flags)if(row[key]&&(!off||key!=='auto'))patch[key]=structuredClone(row[key])
      if(Object.keys(patch).length)next[id]=patch
    }
    for(const [key,value] of Object.entries(view.params)){
      const split=key.indexOf('|'),id=document.actionIds[key.slice(0,split)]
      if(!layer.rows[id]?.params?.[key.slice(split+1)]&&
        (same(value,baseline.params[key])||stable(value)===stable(baseline.params[key])))continue
      if(split<1||!id)continue
      const row=next[id]??={}
      ;(row.params??={})[key.slice(split+1)]=structuredClone(value)
    }
    for(const idx of editor.isolated){
      const patch=next[document.actionIds[idx]]
      if(!patch||Object.keys(patch).length===1&&patch.member)continue
      patch.in??=[]
      patch.out??=[]
      patch.member=true
    }
    layer.rows=next
    for(const key of extras){
      if(same(view[key],base()[key]))delete layer[key]
      else if(view[key]!==undefined)layer[key]=structuredClone(view[key])
    }
  }
  function restore(action){
    const layer=current()
    if(!layer)return
    delete layer.rows[action]
  }
  function disable(action){
    const layer=current()
    layer.rows[action]={in:[],out:[]}
  }
  function include(id){
    const layer=current(),i=document.actionIds.indexOf(id)
    const row=effective().bindings[i]??={in:[],out:[]}
    if(layer)(layer.rows[id]??={}).member=true
    else row.member=true
  }
  return {base,list,current,id,effective,select,collect,restore,disable,include,refresh}
}

// Membership is distinct from runtime inheritance. A layer can hold an
// unfinished action, while merely viewing a control never adds one.
function libraryKey(layer){return layer?.libraryKey||layer?.name||''}
function layerMember(p,l,i,id){
  const present=row=>!!(row?.in?.length||row?.out?.length)
  const base=p.bindings[i]
  if(!l)return !!base?.member||present(base)
  const row=l.rows[id]
  if(!row)return false
  if(row.member)return true
  if(!present({...base,...row}))return false
  return !!(row.in||row.out||Object.keys(row.params||{}).some(k=>{
    const [side,...name]=k.split('|')
    return base?.[side]?.includes(name.join('|'))
  }))
}
// Global identity, per-library suggestions and local configuration membership
// are distinct. A passive base binding is never a local membership.
function layerCatalog(db,layers,selected=layers.current()){
  const all=[],profile=[],key=libraryKey(selected)
  db.actionIds.forEach((id,i)=>{
    const here=layerMember(layers.base(),selected,i,id)
    if(here)profile.push(i)
    const origins=new Set()
    if(!here){
      const h=db.history?.[i]
      for(const side of ['in','out'])for(const port of h?.[side]||[]){
        const lists=h.layerSources?.[side+'|'+port]
        if(!lists?.length)origins.add('')
        else for(const list of lists)for(const name of list.length?list:[''])origins.add(name)
      }
      if(db.libraryOutputs?.[id]?.length)origins.add('')
      for(const name of Object.keys(db.layerSuggestions?.[id]||{}))origins.add(name)
      for(const p of db.profiles){
        if(layerMember(p,null,i,id))origins.add('')
        for(const l of p.behaviorLayers||[])if(layerMember(p,l,i,id))origins.add(libraryKey(l))
        if(origins.has(key))break
      }
    }
    if(here||selected?.rows[id]||origins.has(key)||!key&&!origins.size)all.push(i)
  })
  return {all,profile}
}
