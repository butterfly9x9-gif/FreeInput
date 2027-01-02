// Input has already normalized the wire protocol. This table describes the
// editor's physical positions, including Nintendo's different face legends.
const sourceModel=(()=>{
  const sequence=(prefix,n)=>Array.from({length:n},(_,i)=>prefix+(i+1))
  const xbox=['A','B','X','Y','LB','RB','View','Menu','L3','R3','M1']
  const pro=['A','B','X','Y','View','M1','Menu','L3','R3','LB','RB','Capture']
  const pro2=['X','Y','A','B','LB','RB','View','Menu','R3','L3','M1','Capture','C','BackR','BackL']
  const pair=['↓','↑','→','←','SL1','SR1','View','L3','LB','LT','Capture',
    'X','Y','A','B','SL2','SR2','Menu','R3','RB','RT','M1']
  const labels={DSE:'DualSense Edge',DualSense:'DualSense',DS4:'DUALSHOCK 4',Switch:'Switch Pro',Switch2:'Switch 2 Pro'}
  const hex=v=>v.toString(16).toUpperCase().padStart(4,'0')
  function describe(d){
    const {driver,product,vendor,buttons,axes,hats}=d
    if(d.kind&&d.order&&d.ports){
      return decorate(d,d.kind,d.order,d.ports)
    }
    // Browser fixtures and older read-only captures have no native descriptor.
    let kind='通用 HID',order=[]
    if(driver.startsWith('ps5-'))kind=driver.includes('edge')?'DSE':'DualSense'
    else if(driver==='ps4-hid')kind='DS4'
    else if(driver.startsWith('xbox')||driver==='native-state')kind='Xbox'
    else if(driver.startsWith('switch-pro-'))kind='Switch'
    else if(driver==='switch2-usb'&&product===0x2069)kind='Switch2'
    else if(driver==='joycon-pair'&&buttons===22)kind='Switch'
    if(kind==='Xbox')order=[...xbox,...(buttons===12?['Share']:sequence('P',Math.max(0,buttons-11)))]
    else if(kind==='Switch')order=driver==='joycon-pair'?pair:pro
    else if(kind==='Switch2')order=pro2
    else if(sonyBoards.includes(kind))order=sonyButtons[kind]
    const generic=kind==='通用 HID'
    order=sequence('HidButton',buttons).map((v,i)=>order[i]||v)
    const sensors=[...(d.contacts?['触摸板']:[]),...(d.gyro?['陀螺仪']:[])]
    const names=generic?sequence('HidAxis',axes):[...stickAxes,...triggerIds].slice(0,axes)
    const directions=Array.from({length:hats},(_,i)=>['↑','→','↓','←'].map(id=>i?'帽'+(i+1)+id:id))
    const ports=[...new Set([...order,...directions.flat(),...names,...sensors,...(!generic&&axes>=4?sticks:[])])]
    return decorate(d,kind,order,ports)
  }
  function decorate(d,kind,order,ports){
    const {driver,product,vendor,buttons,axes,hats}=d
    const directions=Array.from({length:hats},(_,i)=>['↑','→','↓','←'].map(id=>i?'帽'+(i+1)+id:id))
    const sensors=ports.filter(id=>id==='触摸板'||id==='陀螺仪')
    const hardware=hex(vendor)+' · '+hex(product)
    const name=driver==='joycon-pair'?'Joy-Con 左右组合':labels[kind]||(
      driver==='native-state'&&vendor===0x2dc8&&product===0x3106?'Ultimate C 有线手柄':
      (kind==='Xbox'?'Xbox 兼容':driver==='generic-hid'?'通用 HID':driver)+' '+hardware)
    return {...d,kind,order,ports,directions,sensors,name,signature:d.signature||[vendor,product,driver,buttons,axes,hats,+!!d.gyro,d.contacts].join('/')}
  }
  function sample(d,f){
    const keys={},travel={}
    d.order.forEach((id,i)=>keys[id]=!!f.keys[i])
    d.directions.forEach((hat,n)=>hat.forEach((id,i)=>keys[id]=!!(f.directions[n]&(1<<i))))
    const axes=f.values.map(n=>n<0?n/32768:n/32767)
    if(d.kind!=='通用 HID')triggerIds.forEach((id,i)=>{
      travel[id]=d.driver==='joycon-pair'?Number(!!keys[id]):((f.values[i+4]??-32768)+32768)/65535
      keys[id]=travel[id]>=.5
    })
    return {native:true,keys,travel,axes,touch:f.touch,transport:['未知','USB','蓝牙','其他'][d.bus],
      conditions:{gyro:f.gyroActive,triggers:d.driver==="joycon-pair"||d.kind==="通用 HID"?null:f.triggerActive},
      gyro:f.angular.map(v=>clampUnit(v*180/(300*Math.PI))),
      motion:f.gyro&&f.motionSample!==false?{
        calibration:f.calibration,gyroBiasDps:f.gyroBiasDps,
        measurementNs:f.measurementNs??f.timeNs,segment:f.segment,angular:f.angular.map(v=>v*180/Math.PI),
        acceleration:f.accel&&f.gravity?.length===3&&f.gravity.every(Number.isFinite)?f.gravity.map(v=>v/9.80665):null
      }:null}
  }
  return {describe,sample}
})()

const sourceSession=(()=>{
  let list=[],selected=null,state='',live=null
  const bridge=window.chrome?.webview
  function request(key){
    bridge.postMessage({type:'orbit-sources',key:key||undefined})
  }
  function publish(){
    if(detail.open)return
    deviceBar.syncSources(list,live)
    if(overlay.open&&overlay.querySelector('.settingsPanel'))paintSettings()
    if(overlay.open&&overlay.querySelector('aside'))paintLibrary()
    if(!live&&['请选择手柄','手柄已断开 · 等待原设备'].includes(state)){
      const known=list.filter(d=>!d.temporary&&deviceLibrary.match(profile(),d))
      const preferred=known.find(d=>profile().controller?.key===d.key)||(known.length===1?known[0]:null)
      if(preferred&&preferred.key!==selected)request(preferred.key)
    }
  }
  function receive({data:p}){
    if(p?.type==='orbit-list'){
      selected=p.key
      state=p.state
      if(state!=='已连接')deviceMaintenance.monitorSensor(null)
      gyroSafety.connect(state==='已连接'?selected:null)
      list=p.items?.map(sourceModel.describe)||[]
      if(live&&(selected!==live.key||state!=='已连接')){
        nativePads.clear()
        mappingTrace.observe(null)
        quickPair.observe(null)
        live=null
      }
      publish()
    }
    if(p?.type==='orbit-batch'){
      for(const frame of p.frames){
        if(frame.discontinuity){
          nativePads.delete(p.key)
          if(p.key===selected)quickPair.observe(null)
          continue
        }
        receive({data:{type:'orbit-frame',key:p.key,frame}})
      }
      return
    }
    if(p?.type!=='orbit-frame'||p.key!==selected||state!=='已连接')return
    const d=list.find(v=>v.key===selected)
    if(!d)return
    const f=p.frame
    gyroSafety.observe(f)
    if(f.gyro&&f.calibration)deviceMaintenance.monitorSensor(f)
    if(!live||['buttons','axes','hats','gyro','contacts','accel'].some(k=>live[k]!==f[k])){
      const {buttons,axes,hats,gyro,contacts,accel}=f
      live=sourceModel.describe({...d,buttons,axes,hats,gyro,contacts,accel})
      publish()
    }
    const sample=sourceModel.sample(live,f)
    nativePads.set(selected,{...live,sample,at:performance.now()})
    if(activeInput?.key===selected){
      mappingTrace.observe(sample)
      quickPair.observe(sample)
      if(sample.motion)detail.sampleMotion?.(sample.motion,sample,live)
    }
  }
  function start(){
    if(!window.orbitSources)return
    bridge.addEventListener('message',receive)
    detail.addEventListener('close',publish)
    request()
  }
  return {start,request,get selected(){return selected},get state(){return state}}
})()
