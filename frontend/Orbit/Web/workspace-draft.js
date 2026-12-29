// WebView editors retain object identity for pointer capture, batches and focus.
// Only the revision returned by the workspace can become the next edit base.
function workspaceDraft(seed){
  function freeze(v){
    if(v&&typeof v==='object'){
      Object.values(v).forEach(freeze)
      Object.freeze(v)
    }
    return v
  }
  let committed=freeze(seed.document)
  const object=v=>v!==null&&typeof v==='object'
  const clone=v=>JSON.parse(JSON.stringify(v))
  const equal=(a,b)=>a===b||object(a)&&object(b)&&Array.isArray(a)===Array.isArray(b)&&
    Object.keys(a).length===Object.keys(b).length&&Object.keys(a).every(k=>Object.hasOwn(b,k)&&equal(a[k],b[k]))
  function difference(a,b,path=[],edits=[]){
    if(a===b)return edits
    if(object(a)&&object(b)&&Array.isArray(a)===Array.isArray(b)&&(!Array.isArray(a)||a.length===b.length)){
      for(const k of new Set([...Object.keys(a),...Object.keys(b)]))
        difference(Object.hasOwn(a,k)?a[k]:undefined,Object.hasOwn(b,k)?b[k]:undefined,[...path,k],edits)
    }else edits.push(b===undefined?{path,erase:true}:{path,value:b})
    return edits
  }
  function prepare(draft,revision){
    for(const p of draft.profiles)p.profileId??=crypto.randomUUID()
    const submitted=clone(draft)
    const command=revision?{edits:difference(committed,submitted)}:{document:submitted}
    return {submitted,command:{...command,transaction:crypto.randomUUID()}}
  }
  function accept(draft,submitted,next){
    committed=freeze(next)
    // A save may finish while a different profile or action is being edited.
    // Never apply index-based responses to a reordered catalog.
    if(!equal(draft.actionIds,submitted.actionIds)||
      !equal(draft.profiles.map(p=>p.profileId),submitted.profiles.map(p=>p.profileId)))return false
    let changed=false
    for(const {path,erase,value} of difference(submitted,next)){
      const key=path.at(-1)
      let parent=draft,old=submitted
      for(const k of path.slice(0,-1)){
        if(!object(parent)||!Object.hasOwn(parent,k)){parent=null;break}
        parent=parent[k];old=old[k]
      }
      if(!object(parent)||!equal(parent[key],old?.[key]))continue
      if(erase)delete parent[key]
      else Object.defineProperty(parent,key,{value:structuredClone(value),enumerable:true,writable:true,configurable:true})
      changed=true
    }
    return changed
  }
  function pending(doc,items){
    const index=id=>doc.actionIds.indexOf(id)
    return items.map(p=>({...p,index:index(p.action),rivals:p.rivals.map(index),
      options:p.options.map(o=>({...o,id:o.port})),available:p.options.map(o=>o.port)}))
  }
  // Confirmation changes the committed history only. Retain edits made
  // while the host was opening the controller.
  const started=(draft,next)=>accept(draft,committed,next)
  return {open:()=>structuredClone(committed),prepare,accept,started,pending,equal}
}
