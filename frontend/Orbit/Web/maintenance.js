const deviceMaintenance=(()=>{
  const host=window.chrome?.webview,topic='freeinput-maintenance'
  let serial=0,last=null,sensor=null,busy=false
  const panel=()=>overlay.querySelector('.driverReport')
  function displaySensor(){
    const view=overlay.querySelector('[data-session-gyro]')
    if(!view)return
    view.hidden=!sensor||sensor.calibration==='unavailable'||sensor.state==='waiting'
    if(view.hidden)return
    const text={
      idle:'放稳手柄，保持静止约 3 秒。仅本次映射生效。',
      collecting:'正在采样，请保持静止并停留在 FreeInput。',
      ready:'已校准 · '+sensor.samples+' 个采样 · 仅本次映射有效',
      failed:'校准未完成，已保留原有零偏。请放稳手柄重试。'
    }
    view.querySelector('p').textContent=text[sensor.calibration]
    const button=view.querySelector('button')
    button.disabled=!sensor.canCalibrate
    button.textContent=sensor.calibration==='collecting'?'采样中':'重新校准'
    button.onclick=()=>{
      button.disabled=true
      host.postMessage({type:'freeinput-live',cmd:'calibrate'})
    }
  }
  const cmd=(action,name)=>'<button data-maintenance="'+action+'">'+name+'</button>'
  function draw(){
    const view=panel()
    if(!view)return
    const body=view.querySelector('.reportBody')
    if(last){
      const {hidHide:h,virtualOutput:v,recovery:r,custom,running,restartPending}=last
      const version=item=>item.version?' · '+escapeText(item.version):''
      const section=(name,description,buttons)=>'<div class="driverItem"><h4>'+name+'</h4><p>'+escapeText(description)+
        '</p><div>'+buttons+'</div></div>'
      const hidHint=restartPending?'组件等待重启，请重启 Windows 后重新检测。':
        h.state==='ready'?'已验证官方签名和驱动连接。'+(custom?'正在使用指定路径。':''):h.detail
      body.innerHTML=(running?'<p>正在映射，请先停止映射再维护驱动。</p>':'')+
        (r.state==='pending'?section('上次会话待恢复',r.detail,cmd('review','核对与归档')+cmd('client','打开配置工具 ↗')):'')+
        section('实体手柄隐藏 · HidHide'+version(h),hidHint,
          cmd('install',h.state==='missing'?'安装 HidHide':'安装 / 修复')+cmd('select','选择路径')+
          (custom?cmd('reset','自动查找'):'')+(r.state!=='pending'&&h.path?cmd('client','配置工具 ↗'):''))+
        section('虚拟手柄 · HIDMaestro'+version(v),v.detail,cmd('prepare-base','安装 / 修复')+cmd('probe','输出自检'))+
        section('USB/IP',v.usbip==='unknown'?'未确认组件版本。':'组件状态 · '+v.usbip,cmd('prepare-usb','安装 / 修复'))
    }
    for(const b of view.querySelectorAll('[data-maintenance]'))
      b.disabled=busy||!!(last?.running&&b.dataset.maintenance!=='inspect')
  }
  function ask(action){
    if(busy||!panel())return
    busy=true
    panel().querySelector('[role=status]').textContent=action==='inspect'?'正在检测…':'等待操作完成…'
    draw()
    host.postMessage({type:topic,id:++serial,action})
  }
  host?.addEventListener('message',({data})=>{
    if(data?.type==='freeinput-sensors'){sensor=data.report;displaySensor();return}
    if(data?.type!==topic||data.id!==serial)return
    busy=false
    if(data.status)last=data.status
    if(!panel())return
    draw()
    panel().querySelector('[role=status]').textContent=data.error||data.message||
      '检测完成 · 安装和修复需确认。输出自检会短暂创建虚拟手柄。'
  })
  function back(){
    paintSettings()
    overlay.querySelector('[data-drivers]').focus({preventScroll:true})
  }
  overlay.addEventListener('cancel',e=>{if(panel()){e.preventDefault();back()}})
  function open(){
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
    if(busy){
      draw()
      panel().querySelector('[role=status]').textContent='等待操作完成…'
    }else ask('inspect')
  }
  return {open,displaySensor}
})()
