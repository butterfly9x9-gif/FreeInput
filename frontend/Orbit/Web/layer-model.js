// The editing selection never affects the active layers at runtime.
// Only device metadata and layout belong to the entire profile.
function layerModel(document){
  let editor=null
  const base=()=>document.profiles[document.profile]
  const list=()=>base().behaviorLayers||[]
  const same=(a,b)=>a===b||JSON.stringify(a)===JSON.stringify(b)
  const extras=['padDefaults','touchBoard','axisDrafts','stickDrafts']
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
    const bindings={},params={}
    const view={...source,bindings,params,operationInstances:{}}
    for(const key of extras)view[key]=structuredClone(layer[key])
    for(const [action,local] of Object.entries(layer.rows)){
      const i=document.actionIds.indexOf(action)
      if(i<0)continue
      const row=bindings[i]={in:[...(local.in||[])],out:[...(local.out||[])]}
      for(const [k,v] of Object.entries(local.params||{}))params[i+'|'+k]=structuredClone(v)
      for(const key of flags)if(local[key])row[key]=structuredClone(local[key])
    }
    editor={id,base:source,view}
  }
  function collect(){
    const layer=current()
    if(!layer)return
    const {view}=editor
    const next={}
    for(const [idx,row] of Object.entries(view.bindings)){
      const id=document.actionIds[idx]
      if(!id)continue
      const prior=layer.rows[id]
      const local={}
      const joined=!prior?.member&&!prior?.in?.length&&!prior?.out?.length&&(row.in.length||row.out.length)
      if(prior?.member||row.member||joined)local.member=true
      for(const side of ['in','out']){
        if(joined||row[side].length||prior?.[side])local[side]=row[side].slice()
      }
      for(const key of flags)if(row[key])local[key]=structuredClone(row[key])
      if(Object.keys(local).length)next[id]=local
    }
    for(const [key,value] of Object.entries(view.params)){
      const split=key.indexOf('|'),id=document.actionIds[key.slice(0,split)]
      if(split<1||!id)continue
      const row=next[id]??={}
      ;(row.params??={})[key.slice(split+1)]=structuredClone(value)
    }
    layer.rows=next
    for(const key of extras){
      if(view[key]===undefined)delete layer[key]
      else if(!same(view[key],layer[key]))layer[key]=structuredClone(view[key])
    }
  }
  function include(id){
    const layer=current(),i=document.actionIds.indexOf(id)
    const row=effective().bindings[i]??={in:[],out:[]}
    if(layer)(layer.rows[id]??={}).member=true
    else row.member=true
  }
  return {base,list,current,id,effective,select,collect,include,refresh}
}

// A layer can hold an unfinished action without any endpoints.
function libraryKey(layer){return layer?.libraryKey||layer?.name||''}
function layerMember(p,l,i,id){
  const row=l?l.rows[id]:p.bindings[i]
  return !!(row?.member||row?.in?.length||row?.out?.length)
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
    if(here||origins.has(key)||!key&&!origins.size)all.push(i)
  })
  return {all,profile}
}
