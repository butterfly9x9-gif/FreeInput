const deviceMaintenance=(()=>{
  const host=window.chrome?.webview,topic='freeinput-maintenance'
  let serial=0,last=null,sensor=null,busy=false,startup=false
  const labels={recovery:'手柄隐藏恢复记录',hidHide:'HidHide',virtualOutput:'虚拟手柄驱动',usbip:'USB/IP'}
  const panel=()=>overlay.querySelector('.driverReport')
  let monitor=null
  function monitorSensor(frame){
    if(!frame){
      if(!monitor)return
      monitor=null
    }else{
      const calibration=frame.calibration
      if(monitor?.calibration===calibration&&monitor.samples===frame.calibrationSamples)return
      monitor={calibration,samples:frame.calibrationSamples,hasBias:!!frame.gyroBiasDps,
        canCalibrate:calibration!=='collecting'&&calibration!=='unavailable'}
    }
    if(!sensor)displaySensor()
  }
  function calibrate(){
    if((sensor||monitor)?.canCalibrate)host?.postMessage({type:'freeinput-live',cmd:'calibrate'})
  }
  function displaySensor(){
    const state=sensor||monitor
    const view=overlay.querySelector('[data-session-gyro]')
    if(!view)return
    view.hidden=!state||state.calibration==='unavailable'||state.state==='waiting'
    if(view.hidden)return
    const text={
      idle:'放稳手柄约 10 秒可自动校准。手动校准需静止约 3 秒。',
      observing:'正在自动校准，请保持静止约 10 秒。',
      collecting:'正在采样，请保持静止约 3 秒。',
      ready:'已校准 · '+state.samples+' 个采样 · 本次连接有效',
      failed:'校准未完成。'+(state.hasBias?'已保留原有零偏。':'')+'请放稳手柄重试。'
    }
    view.querySelector('p').textContent=text[state.calibration]||''
    const button=view.querySelector('button')
    button.disabled=!state.canCalibrate
    button.textContent=state.calibration==='collecting'?'采样中':'重新校准'
    button.onclick=calibrate
  }
  const cmd=(action,name)=>'<button data-maintenance="'+action+'">'+name+'</button>'
  function draw(){
    const view=panel()
    if(!view)return
    const body=view.querySelector('.reportBody')
    if(last){
      const {hidHide:h,virtualOutput:v,recovery:r,custom,running,restartPending}=last
      const version=item=>item.version?' · '+escapeText(item.version):''
      const section=(id,name,description,buttons)=>'<div class="driverItem" data-component="'+id+'"><h4>'+
        (last.attention?.includes(id)?'<span class="driverFlag">!</span>':'')+name+'</h4><p>'+escapeText(description)+
        '</p><div>'+buttons+'</div></div>'
      const hidHint=restartPending?'组件等待重启，请重启 Windows 后重新检测。':
        h.state==='ready'?'已验证官方签名和驱动连接。'+(custom?'正在使用指定路径。':''):h.detail
      body.innerHTML=(running?'<p>正在映射，请先停止映射再维护驱动。</p>':'')+
        (r.state==='pending'?section('recovery','上次会话待恢复',r.detail,cmd('review','核对与归档')+cmd('client','打开配置工具 ↗')):'')+
        section('hidHide','实体手柄隐藏 · HidHide'+version(h),hidHint,
          cmd('install',h.state==='missing'?'安装 HidHide':'安装 / 修复')+cmd('select','选择路径')+
          (custom?cmd('reset','自动查找'):'')+(r.state!=='pending'&&h.path?cmd('client','配置工具 ↗'):''))+
        section('virtualOutput','虚拟手柄 · HIDMaestro'+version(v),v.detail,cmd('prepare-base','安装 / 修复')+cmd('probe','输出自检'))+
        section('usbip','USB/IP',v.usbip==='unknown'?'未确认组件版本。':'组件状态 · '+v.usbip,cmd('prepare-usb','安装 / 修复'))
    }
    for(const b of view.querySelectorAll('[data-maintenance]'))
      b.disabled=busy||!!(last?.running&&b.dataset.maintenance!=='inspect')
  }
  function ask(action,automatic=false){
    if(busy||(!automatic&&!panel()))return
    startup=automatic
    busy=true
    if(panel()){
      panel().querySelector('[role=status]').textContent=action==='inspect'?'正在检测…':'等待操作完成…'
      draw()
    }
    host.postMessage({type:topic,id:++serial,action})
  }
  // Wait for the first compiled plan, including the offline profile. A manual
  // visit during startup shares this request and consumes any pending redirect.
  if(window.orbitStartupCheck&&behaviorLink)window.addEventListener('load',async()=>{
    await behaviorLink.drain()
    if(!serial)ask('inspect',true)
  },{once:true})
  function showResult(data){
    const items=data.status?.attention||[]
    const message=items.length?'请检查 '+items.map(key=>labels[key]).join('、')+'。可关闭此页继续编辑。':
      '检测完成 · 安装和修复需确认。输出自检会短暂创建虚拟手柄。'
    draw()
    panel().querySelector('[role=status]').textContent=data.error||data.message||message
    const item=panel().querySelector('.driverFlag')?.closest('.driverItem')
    if(item)item.scrollIntoView({block:'nearest'})
  }
  function showStartup(data){
    if(data.id!==serial||!startup)return
    // Do not replace a profile recovery prompt or interrupt another editor.
    const active=document.querySelector('dialog[open]')
    if(active){
      active.addEventListener('close',()=>showStartup(data),{once:true})
      return
    }
    startup=false
    showOverlay('settings')
    display()
    showResult(data)
  }
  host?.addEventListener('message',({data})=>{
    if(data?.type==='freeinput-sensors'){sensor=data.report;monitor=null;displaySensor();return}
    if(data?.type!==topic||data.id!==serial||!busy)return
    busy=false
    if(data.status)last=data.status
    if(startup){
      if(data.error||data.status?.attention?.length)showStartup(data)
      else startup=false
    }else if(panel())showResult(data)
  })
  function back(){
    paintSettings()
    overlay.querySelector('[data-drivers]').focus({preventScroll:true})
  }
  overlay.addEventListener('cancel',e=>{if(panel()){e.preventDefault();back()}})
  function display(){
    overlay.dataset.diagnostic=''
    overlay.querySelector('section').innerHTML='<main class="sessionReport driverReport">'+
      '<div class="reportHead"><button data-return aria-label="返回常规设置">←</button><h3>驱动管理</h3>'+
      cmd('inspect','重新检测')+'</div><div class="reportBody"></div><div role="status"></div></main>'
    panel().onclick=e=>{
      const button=e.target.closest('button')
      if(!button)return
      if(button.hasAttribute('data-return'))back()
      else if(button.dataset.maintenance)ask(button.dataset.maintenance)
    }
    panel().querySelector('[data-return]').focus({preventScroll:true})
  }
  function open(){
    startup=false
    display()
    if(busy){
      draw()
      panel().querySelector('[role=status]').textContent='正在检测…'
    }else ask('inspect')
  }
  return {open,displaySensor,monitorSensor,calibrate}
})()
