// This adapter only handles units and display. Processors, gates, posture
// detectors and filter clocks belong to the native observer session.
const instrumentPreview=(()=>{
  let native=false,seq=0,first=1,signature='',source='',last=null,held=new Set()
  let processed=null,failed=false
  const unit=v=>[0,1,2].map(i=>(v?.[i]||0)/180)
  function load(enabled){
    native=!!enabled
    signature=source=''
    first=seq+1
    last=processed=null
    failed=false
    delete document.body.dataset.observing
  }
  function submit(kind,angular,acceleration,report){
    if(!native||action===null)return
    const {focus,camera,selected,...motion}=settings()
    if(!acceleration&&motion.mode==='四元数'){
      // Ignore in-flight replies from a previous mode or synthetic demo.
      first=seq+1
      source=''
      processed=null
      return
    }
    if(motion.mode==='姿态'){
      motion.gestures=gesturePanel.parameters()
      if(!Object.keys(motion.gestures).length)return
    }
    if(kind!=='hardware')delete motion.bias
    const activation=motion.activation||{}
    const members=activation.members??(activation.key?[activation.key]:[])
    const controls=report?.controls??(live()?packet.controls:null)
    const names=controls?.names||[]
    const buttons=members.map((_,i)=>'HidButton'+(names.length+i+1))
    if(members.length)motion.activation={mode:activation.mode,any:activation.any,members:buttons}
    const key=JSON.stringify([motion,members,controls?.kind,names])
    const rebuild=source!==kind||signature!==key
    if(!rebuild&&(failed||report&&report===last))return
    let observe
    if(rebuild){
      source=kind
      signature=key
      first=seq+1
      processed=null
      failed=false
      observe={port:'陀螺仪',settings:{motion},profile:{controller:{kind:controls?.kind||'DSE',ports:['陀螺仪',...names,...buttons]}}}
    }
    last=report
    const frame={atNs:Math.round(performance.now()*1e6),preview:true,gyroDps:angular,
      accel:acceleration?.map(v=>v*9.80665)??[0,0,0],keys:[...(controls?.keys||[]),...members.map(k=>Number(held.has(k)))],
      axes:controls?.axes,hats:controls?.hats,touch:controls?.touch,
      measurementNs:report?.measurementNs,imuSegment:report?.segment}
    send('observe',{action,seq:++seq,observe,frame})
  }
  function receive({seq:ticket,result,error}){
    if(!native||ticket<first||failed)return
    const sample=Object.values(result?.processors||{})[0]
    if(!sample){
      failed=true
      processed=null
      toast('无法预览 · '+error)
      return
    }
    document.body.dataset.observing='native'
    const raw=unit(sample.bodyDps),space=unit(sample.spaceDps),projected=unit(sample.projectedDps)
    const flat=unit(sample.planeDps),posture=unit(sample.postureDps)
    const output=stageDisabled('flat')?space:flat
    processed={raw,space,projected,flat,output,gate:sample.enabled,posture,monitors:sample.monitors}
    if(rigState().mode==='姿态'){
      const slots=Object.fromEntries(Object.values(result.inputs).map(v=>[v.slot,v]))
      gesturePanel.advance(processed,sample.dt,slots)
    }
  }
  function observe(p){submit('hardware',p.angular,p.acceleration,p)}
  function tick(r){
    if(!tilt&&!r.playing&&live())observe(packet)
    else submit(tilt?'manual':r.playing?'sample':'idle',r.raw.map(v=>v*180),[0,0,1])
    const zero=[0,0,0]
    return publishRig(r,processed||{raw:r.raw,space:zero,projected:zero,flat:zero,output:zero,gate:false})
  }
  return {enabled:()=>native,load,observe,tick,receive,get monitors(){return processed?.monitors},keys:ids=>{held=new Set(ids)}}
})()
