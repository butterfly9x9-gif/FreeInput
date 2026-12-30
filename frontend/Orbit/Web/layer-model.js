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
    editor={id,base:source,view,baseline:structuredClone({bindings:source.bindings,params:source.params})}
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
    const layer=current()
    if(!layer)return
    const i=document.actionIds.indexOf(id)
    editor.view.bindings[i]??={in:[],out:[]}
    ;(layer.rows[id]??={}).member=true
  }
  return {base,list,current,id,effective,select,collect,restore,disable,include,refresh}
}

// Membership is distinct from runtime inheritance. A layer can hold an
// unfinished action, while merely viewing a control never adds one.
function layerCatalog(db,layers){
  const base=layers.base(),selected=layers.current(),all=[],profile=[],layer=[]
  const present=row=>!!(row?.in?.length||row?.out?.length)
  function local(l,i,id){
    const patch=l.rows[id]
    if(!patch||(!patch.in?.length&&!patch.out?.length&&patch.in&&patch.out))return false
    if(patch.member)return true
    const inherited=base.bindings[i]
    if(!present({...inherited,...patch}))return false
    return !!(patch.in||patch.out||Object.keys(patch.params||{}).some(k=>{
      const [side,...name]=k.split('|')
      return inherited?.[side]?.includes(name.join('|'))
    }))
  }
  db.names.forEach((_,i)=>{
    const id=db.actionIds[i],root=present(base.bindings[i])
    all.push(i)
    if(root||layers.list().some(l=>local(l,i,id)))profile.push(i)
    if(selected?local(selected,i,id):root)layer.push(i)
  })
  return {all,profile,layer}
}
