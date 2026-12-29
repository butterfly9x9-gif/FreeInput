// One draft mutation per gesture, including linked threshold handles.
// This layer edits values in display units. It never processes a device frame.
function rigParameterEditor(state,radial,limit,tables,save){
  function put(target,key,value){
    target[key]=value
    if(key==='dead'||key==='end')target[(radial(target)?'overall21_':'axis21_')+key]=value
  }
  function syncEnds(stage,m,changed){
    const ends=['end','endY','endZ'].slice(0,radial(m)?1:stage==='space'?3:2)
    const dead=[m.dead,m.y,m.z]
    const coupled=['椭圆','椭球'].includes(m.shape)
    const turningOn=coupled&&ends.includes(changed)&&m[changed]>0
    const next=ends.map((key,i)=>{
      if(m[key]>dead[i])return m[key]
      if((turningOn||key===changed&&m[key]>0)&&dead[i]<limit)
        return Math.min(limit,+(dead[i]+.01).toFixed(2))
      return 0
    })
    const off=coupled&&next.includes(0)
    ends.forEach((key,i)=>{
      const value=off?0:next[i]
      if(m[key]!==value)put(m,key,value)
    })
  }
  function writeStage(stage,m,key,value){
    if(key==='shape'){
      const old=radial(m),next=['球形','圆形'].includes(value)
      if(old!==next)for(const name of ['dead','end']){
        m[(old?'overall21_':'axis21_')+name]=m[name]
        m[name]=m[(next?'overall21_':'axis21_')+name]
      }
    }
    if(['dead','y','z','end','endY','endZ'].includes(key))value=Math.max(0,Math.min(limit,value))
    if(key==='startGain22'||key==='gain'){
      value=Math.max(1,Math.min(16,value))
      value=key==='startGain22'?Math.min(value,m.gain):Math.max(value,m.startGain22??1)
    }
    put(m,key,value)
    if(['shape','dead','y','z','end','endY','endZ'].includes(key))syncEnds(stage,m,key)
    if(key==='wdpLevel'||key==='peakLevel'){
      const kind=key.slice(0,-5),table=tables[kind]
      const lo=Math.floor(value),hi=Math.ceil(value),mix=value-lo
      const fields=Object.keys(table[lo])
      m[kind+'Values']=Object.fromEntries(fields.map(k=>[k,table[lo][k]*(1-mix)+table[hi][k]*mix]))
      m.correction=m[kind+'Values'].correction_limit
    }
  }
  return (path,value)=>{
    const parts=path.split('.'),key=parts.pop()
    const target=parts.reduce((node,k)=>node[k],state())
    if(parts.length===2&&parts[0]==='stages'&&['space','flat'].includes(parts[1]))
      writeStage(parts[1],target,key,value)
    else target[key]=value
    save()
  }
}

// Keep the public instrument entry point stable for pointer and keyboard edits.
function writeRig(path,value){
  rigParameterEditor(rigState,radial21,thresholdMax,motionFilterTables,saveLab)(path,value)
}
