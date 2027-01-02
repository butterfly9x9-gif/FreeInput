// A direction is part of a binding, not a second HID control. Only assigned
// directions go into a profile. Keep the action's other presets for reuse.
const gyroId='陀螺仪'
const poseNames=['俯仰＋','俯仰−','偏航＋','偏航−','横滚＋','横滚−']
const defaultPose=()=>({threshold:40,release:20,window:3,hold:true})
const usesGyro=i=>profile().bindings[i]?.in.includes(gyroId)
const gyroParams=i=>settingsFor('in',gyroId,i).motion
const gyroMode=i=>gyroParams(i)?.mode||'简单'
const gyroUsers=()=>db.names.map((_,i)=>i).filter(usesGyro)
const assignedPoses=i=>usesGyro(i)&&gyroMode(i)==='姿态'?gyroParams(i)?.gestures||{}:{}
function nextPoseMotion(draft){
  const occupied=gyroUsers().map(assignedPoses)
  const free=k=>!occupied.some(slots=>slots[k])
  // An unbound draft can outlive its slot. Another action may own it now.
  const prior=Object.keys(draft?.gestures||{})
  if(draft?.mode==='姿态'&&prior.length&&prior.every(free))return draft
  const index=poseNames.findIndex((_,k)=>free(k))
  if(index<0)return null
  return {mode:'姿态',selected:'project',gestures:{[index]:defaultPose()}}
}
function gyroDescription(motion){
  if(!motion)return ''
  const assigned=Object.keys(motion.gestures||{})
  if(motion.mode==='姿态'&&assigned.length)return assigned.map(k=>poseNames[k]).join('、')
  return motion.mode
}
function gestureSession(send,link){
  let selected=null,mode=null,stage=null
  const drafts=new Map()
  const saved=i=>{
    const entries=bindingHistory.records(i,'in',gyroId)
    return Object.assign({},layers.current()?null:db.history[i]?.poses,...entries.reverse().map(o=>o.settings.motion?.gestures))
  }
  const assigned=assignedPoses
  const owners=k=>gyroUsers().filter(i=>assigned(i)[k])
  const local=()=>{const key=JSON.stringify([layers.current()?.id,db.actionIds[current]]);if(!drafts.has(key))drafts.set(key,{});return drafts.get(key)}
  function editingParams(){
    const m=structuredClone(gyroParams(current))
    if((mode==='姿态'&&stage==='project')||(!mode&&!m&&gyroUsers().some(i=>gyroMode(i)==='姿态'))){
      const focus=Object.keys(assigned(current))[0]
      if(focus!==undefined)selected=+focus
      const pose=gyroUsers().find(i=>gyroMode(i)==='姿态')
      const common=pose===undefined?{}:gyroParams(pose)
      return {...(m?.mode==='姿态'?m:common),gestures:assigned(current),mode:'姿态',selected:'project'}
    }
    return m
  }
  function refresh(){
    const pose=mode==='姿态'
    const bound=pose?!!assigned(current)[selected]:usesGyro(current)&&gyroMode(current)===mode
    const label=pose?poseNames[selected]+' · ':''
    link.textContent=label+(pose?(bound?'解除':'绑定'):(bound?'解除绑定':'绑定到'))+'「'+db.names[current]+'」'
    padDefaults.link(link)
    link.title=link.textContent
    link.classList.toggle('linked',!!bound)
    link.classList.toggle('remembered',!pose&&!bound&&memory().in.includes(gyroId)&&gyroMode(current)===mode)
    link.setAttribute('aria-pressed',String(!!bound))
    if(!pose)return
    const routes=poseNames.map((name,k)=>{
      const ids=owners(k),mine=assigned(current)[k],candidate=saved(current)[k]
      const example=assigned(ids[0])[k]
      const params=mine||local()[k]||candidate||example||defaultPose()
      return {name,params,owners:ids.map(i=>padDefaults.label(i))}
    })
    send('directions',{routes,selected})
  }
  function sync(motion){
    if(mode!=='姿态'&&motion.mode==='姿态')selected=null
    mode=motion.mode;stage=motion.selected
    if(selected===null)selected=+(Object.keys(assigned(current))[0]??0)
    refresh()
  }
  function select(k){
    selected=k
    const ids=owners(k)
    if(ids.length&&!ids.includes(current)){
      current=ids[0]
      detail.refreshAction()
      selected=k
    }
    refresh()
  }
  function edit(k,params){
    local()[k]=params
    if(assigned(current)[k]){
      const value=settingsFor('in',gyroId)
      value.motion.gestures[k]=params
      rememberSettings('in',gyroId,value)
      save()
    }
    refresh()
  }
  // Resolve the owner once on release. Loading a different action while
  // the pointer is captured would destroy the plot during the drag.
  function plotEdit(k,key,value){
    if(!Number.isInteger(k)||!poseNames[k]||!Number.isFinite(value))return
    if(key==='window'?value<1||value>5:!['threshold','release'].includes(key)||!Number.isInteger(value)||value<1||value>90)return
    select(k)
    const p=assigned(current)[k]||local()[k]||saved(current)[k]||defaultPose()
    edit(k,{...p,[key]:value})
  }
  function toggle(motion,params){
    const wasBound=usesGyro(current)
    const pose=motion.mode==='姿态'
    if(pose&&!params)return
    const existing=assigned(current)
    const remove=pose?!!existing[selected]:wasBound&&gyroMode(current)===motion.mode
    if(remove&&(!pose||Object.keys(existing).length===1)){
      bind('in',gyroId)
      refresh()
      return
    }
    if(pose){
      motion.gestures={...existing}
      if(remove)delete motion.gestures[selected]
      else motion.gestures[selected]=params
    }
    rememberSettings('in',gyroId,{...settingsFor('in',gyroId),motion})
    if(!usesGyro(current))bind('in',gyroId,true)
    else save()
    refresh()
  }
  return {editingParams,refresh,sync,select,edit,plotEdit,toggle}
}