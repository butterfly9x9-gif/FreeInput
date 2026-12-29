// Read on demand. Frame age indicates freshness, never a hardware report rate.
const diagnosticPanel=(()=>{
  const topic='freeinput-diagnostics',host=window.chrome?.webview
  const pane=()=>overlay.querySelector('.sessionReport:not(.driverReport)')
  const find=q=>pane()?.querySelector(q)
  let sequence=0,timer
  function capture(){
    const stream=nativePads.get(activeInput?.key)
    const fresh=stream?stream.at!==-Infinity&&(stream.driver||performance.now()-stream.at<250):connected
    const sample=fresh?stream?.sample:null
    const params=profile().params?.[paramKey('in',gyroId)]?.motion
    const calibration=params?.mode==='穿透'?'穿透模式 · 不使用校准':
      params?.bias?.length===3?'已保存静止零偏':'未保存静止零偏'
    const vector=a=>a?.map(v=>Number(v.toFixed(4)))
    return {
      device:activeInput?.name||'未连接手柄',source:stream?.driver||(stream?'原生 HID':activeInput?'标准手柄接口':'无'),
      transport:stream?.sample.transport,product:stream&&stream.product.toString(16).padStart(4,'0'),
      input:fresh?'已收到输入':activeInput?'等待有效输入':'未连接',
      action:db.names[current],calibration,accelerationG:vector(sample?.motion?.acceleration),
      angularDegreesPerSecond:vector(sample?.motion?.angular),contacts:sample?.touch.length,
      display:innerWidth+' × '+innerHeight,profiles:db.profiles.length,actions:db.names.length
    }
  }
  function renderReport({view:v,session:s,environment:env,previous}){
    const online=v.input==='已收到输入',rt=s?.runtime,driver=env?.driver
    const status=!s?'浏览器预览':rt.running?'映射试运行':online?'输入监看':'等待输入'
    const driverNames={registered:'已登记',missing:'未找到',partial:'不完整',restart:'等待重启',newer:'较新版本',older:'较旧版本',unsupported:'不支持',error:'无法读取'}
    const row=([k,value])=>'<div><dt>'+k+'</dt><dd>'+escapeText(value)+'</dd></div>'
    const info=[
      ['当前会话',status],
      ['实体输入',v.device+(v.transport?' · '+v.transport:'')],
      ['输入快照',v.input+(online?' · '+v.source:'')],
      ['映射输出',rt?.running?'试运行记录中 · 不发送至游戏':s?.live||'未启动'],
      ['静止校准',v.action+' · '+v.calibration],
      ['加速度计',v.accelerationG?'已收到数据 · '+Math.hypot(...v.accelerationG).toFixed(2)+' g':'暂无数据'],
      ['最近错误',s?s.lastError||'未记录错误':'未接入桌面服务']
    ]
    if(s?.sensors){
      const g=s.sensors
      if(g.gravity!=='unused')info.push(['重力检测',({checking:'检测中',verified:'已通过',rejected:'数据异常',unconfirmed:'尚未确认'})[g.gravity]])
      if(g.calibration!=='unavailable')info.push(['会话零偏',g.hasBias?'已校准 · '+g.samples+' 个采样':'沿用配置'])
    }
    if(s?.validation)info.push(['映射检查',s.validation])
    if(s?.pending)info.push(['待确认配对',s.pending+' 项'])
    find('[data-summary]').innerHTML=info.map(row).join('')
    const hid=env?.visibility
    const modes={missing:'未找到命令行工具',unreadable:'无法读取',inverse:'反向应用列表',unverified:'无法核实物理接口',
      'other-devices':'隐藏列表中另有设备'}
    const cloak=modes[hid?.state]||(!hid?'状态未知':hid.cloak?'已开启':'已关闭')
    const selection=hid?.selectedHidden==null?'未核实':hid.selectedHidden?'已隐藏':'未隐藏'
    find('[data-system]').innerHTML=env?[
      ['WebView2',s.browser],['运行权限',env.administrator?'管理员':'普通用户'],
      ['HidHide',env.hidHide+' · '+cloak],
      ['所选手柄',selection],['本程序允许列表',hid?.allowListed==null?'未核实':hid.allowListed?'已登记':'未登记'],
      ['虚拟输出组件',[driverNames[driver.state]||driver.state,driver.version].filter(Boolean).join(' · ')],
      ['USB/IP',driver.usbip],['隐藏恢复记录',env.recovery?(env.held?'当前会话使用中':'发现待核查记录'):'未发现']
    ].map(row).join(''):''
    find('[data-environment]').hidden=!env
    find('pre').textContent=[...(s?.logs||[]),...(previous?.length?['','上次会话',...previous]:[]),'','技术详情',
      JSON.stringify({view:v,session:s&&{...s,logs:undefined},environment:env},null,2)].join('\n')
  }
  function finish(message){
    clearTimeout(timer)
    if(!pane())return
    find('[data-refresh]').disabled=false
    find('[data-export]').disabled=!behaviorLink
    find('[role=status]').textContent=message
  }
  function refresh(exportFile=false){
    if(!pane())return
    const view=capture()
    if(!behaviorLink){renderReport({view});finish('导出诊断需使用桌面版');return}
    const id=++sequence
    find('[data-refresh]').disabled=find('[data-export]').disabled=true
    find('[role=status]').textContent=exportFile?'正在导出…':'正在读取…'
    clearTimeout(timer)
    timer=setTimeout(()=>{sequence++;finish('未收到本机服务响应，请刷新重试')},10000)
    host.postMessage({type:topic,id,view,export:exportFile,sourceKey:window.orbitSources?activeInput?.key:undefined})
  }
  host?.addEventListener('message',({data})=>{
    if(data?.type!==topic||data.id!==sequence||!pane())return
    if(data.error){finish('诊断失败 · '+data.error);return}
    renderReport(data.report)
    finish(data.path?'已导出至 '+data.path:'更新于 '+new Date(data.report.session.at).toLocaleTimeString('zh-CN',{hour12:false}))
  })
  function back(){
    ++sequence
    clearTimeout(timer)
    paintSettings()
    overlay.querySelector('[data-inspect]').focus({preventScroll:true})
  }
  overlay.addEventListener('cancel',e=>{
    if(!pane())return
    e.preventDefault()
    back()
  })
  overlay.addEventListener('close',()=>{
    clearTimeout(timer)
    overlay.removeAttribute('data-diagnostic')
  })
  function open(){
    overlay.dataset.diagnostic=''
    overlay.querySelector('section').innerHTML=`<main class="sessionReport">
      <div class="reportHead"><button data-return aria-label="返回常规设置">←</button><h3>诊断</h3>
        <button data-refresh>刷新状态</button><button data-export>导出诊断</button></div>
      <div class="reportBody">
        <dl data-summary></dl>
        <details data-environment><summary>运行环境</summary><dl data-system></dl></details>
        <details><summary>技术详情与最近日志</summary><pre translate="no"></pre></details>
      </div>
      <div role="status"></div>
    </main>`
    find('[data-return]').onclick=back
    find('[data-refresh]').onclick=()=>refresh()
    find('[data-export]').onclick=()=>refresh(true)
    for(const details of pane().querySelectorAll('details'))details.ontoggle=()=>{
      if(details.open)details.scrollIntoView({block:'nearest'})
    }
    find('[data-return]').focus({preventScroll:true})
    refresh()
  }
  return {open,refresh}
})()
