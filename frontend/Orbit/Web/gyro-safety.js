// Evidence belongs to the current reader, never to a profile or a binding.
const gyroSafety=(()=>{
  let key=null,monitor='',runtime='',published=''
  function publish(){
    const next=runtime||monitor
    if(next===published)return
    published=next
    window.dispatchEvent(new Event('gyro-safety'))
  }
  function connect(id){
    if(key===id)return
    key=id
    runtime=monitor=''
    publish()
  }
  function observe(frame){
    if(!frame.gyro)return
    const next=frame.accel===false||frame.accel===0?'missing':frame.accelRejected?'rejected':''
    if(next===monitor)return
    monitor=next
    publish()
  }
  window.chrome?.webview?.addEventListener('message',({data})=>{
    if(data?.type!=='freeinput-sensors')return
    const value=data.report?.gravity
    runtime=value==='unconfirmed'||value==='rejected'?value:''
    if(value==='verified'||data.report?.state==='waiting')monitor=''
    publish()
  })
  function defaultMode(device){
    return device?.accel&&!published?'四元数':'简单'
  }
  return {connect,observe,defaultMode,get warning(){return published}}
})()
