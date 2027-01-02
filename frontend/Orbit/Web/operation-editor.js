// The editor gives one explicit identity to the slots it creates together.
// Existing independent bindings and legacy records never join merely because
// their endpoints, mode names or parameter values match.
const operationEditor=(()=>{
  function assign(kind,id,p,index){
    if(!behaviorLink)return p
    const previous=p.editOperation
    if(previous?.kind===kind)return p
    delete p.editOperation
    if(!kind)return p
    const owner=profile()
    const groups=new Map()
    for(const [i,row] of Object.entries(owner.bindings)){
      if(+i===index||!row.in.includes(id))continue
      const other=owner.params[paramKey('in',id,i)]
      if(other?.editOperation?.kind===kind)groups.set(other.editOperation.id,other)
    }
    // An imported project can have multiple independent operations on one
    // port. Never select a sibling by row order when the owner is ambiguous.
    const sibling=groups.size===1?[...groups.values()][0]:null
    p.editOperation={id:sibling?.editOperation.id||crypto.randomUUID(),kind}
    if(sibling){
      if(kind==='pose')p.motion={...structuredClone(sibling.motion),gestures:p.motion.gestures}
      if(kind==='regions')p.stickShape=structuredClone(sibling.stickShape)
      if(kind==='gestures')p.exclusive=!!sibling.exclusive
    }
    return p
  }
  function input(id,p,index){
    if(id===gyroId)return assign(p.motion?.mode==='姿态'&&Object.keys(p.motion.gestures||{}).length?'pose':null,id,p,index)
    if(!detail.open||touchModel.isPad(id))return p
    if(p.stickRanges?.length)return assign('regions',id,p,index)
    if(p.axisBand)return assign('ranges',id,p,index)
    if(isDigital(id))return assign('gestures',id,p,index)
    return p
  }
  // Resolve only the first manual click. Never reinterpret a recalled preset,
  // a detail edit or a completed binding when another endpoint changes.
  function directInput(id,p,outputs){
    if(id===gyroId){
      if(outputs.length&&outputs.every(isButtonPort)){
        const motion=nextPoseMotion(p.motion)
        if(!motion){
          layoutNotice('六个姿态方向均已绑定，请在陀螺仪详情中调整')
          return null
        }
        if(motion!==p.motion)delete p.editOperation
        return {...p,motion}
      }
      if(!p.motion||Object.keys(p.motion).every(key=>key==='mode'))
        return {...p,motion:{mode:gyroSafety.defaultMode(activeInput)}}
      return p
    }
    if(!p.stickRanges?.length&&outputs.some(keyDirections.isGroup)){
      const stick=stickInput(id,p)
      if(stick){
        const stickRanges=directionRegions('eight',stick.domain,stick.reflected)
        if(stickRanges.length){
          const result={...p,stickRanges}
          if(behaviorLink)result.editOperation={id:crypto.randomUUID(),kind:'regions'}
          return result
        }
      }
    }
    return p
  }
  return {input,directInput}
})()
