const desktopUpdates=(()=>{
  const bridge=window.orbitUpdates&&window.chrome?.webview
  const type='freeinput-updates'
  const send=command=>bridge.postMessage({type,command})
  let state={},watch
  function row(){
    return bridge?`<div class="settingLine updateLine"><h3>软件更新</h3>
      <div class="diagnosticActions"><span data-update-version></span><button data-updates>检查更新 →</button></div></div>`:''
  }
  function connect(){
    const button=overlay.querySelector('[data-updates]')
    if(!button)return
    button.onclick=open
    paint()
  }
  function open(){
    const body=overlay.querySelector('section')
    body.innerHTML=`<main class="settingsPanel updatePanel">
      <div class="settingLine"><h3>软件更新</h3><button data-update-back>返回设置</button></div>
      <div class="updateDisplay">
        <div><span data-update-kind></span><strong data-current></strong></div>
        <svg class="pixel" aria-hidden="true" viewBox="0 0 18 14"><path d="M0 6H12V5H10V3H8V1H12V3H14V5H16V6H18V8H16V9H14V11H12V13H8V11H10V9H12V8H0Z"/></svg>
        <div><span data-target-label>可用版本</span><strong data-target></strong></div>
        <progress hidden max="100" aria-label="下载进度"></progress>
      </div>
      <div class="updateSummary"><h3 role="status"></h3><p tabindex="0"></p></div>
      <div class="settingLine"><label><input type="checkbox" data-auto>自动检查更新</label>
        <label>更新通道<select aria-label="更新通道"><option value="stable">正式版</option><option value="preview">测试版</option></select></label></div>
      <div class="updateFooter"><span></span><div class="diagnosticActions"></div></div>
    </main>`
    const panel=body.querySelector('main')
    panel.querySelector('[data-update-back]').onclick=()=>{watch?.disconnect();paintSettings()}
    panel.querySelector('select').onchange=e=>send(e.target.value)
    panel.querySelector('[data-auto]').onchange=e=>send(e.target.checked?'enable':'disable')
    panel.onclick=e=>{
      const command=e.target.closest('[data-command]')?.dataset.command
      if(command)send(command)
    }
    watch?.disconnect()
    watch=new MutationObserver(paint)
    watch.observe(document.querySelector('#mappingTools'),{attributes:true,attributeFilter:['data-live']})
    overlay.addEventListener('close',()=>watch.disconnect(),{once:true})
    overlay.scrollTop=0
    paint()
    if(!state.version&&!['inactive','checking'].includes(state.phase))send('check')
  }
  function paint(){
    const {current,installed,automatic,preview,notify,phase,version,message,notes,size,percent}=state
    document.querySelector('#settings')?.toggleAttribute('data-update',!!notify)
    const row=document.querySelector('#overlay [data-updates]')
    if(row){
      row.textContent=notify?'发现新版 →':'检查更新 →'
      row.toggleAttribute('data-update',!!notify)
      document.querySelector('[data-update-version]').textContent=current||''
    }
    const panel=document.querySelector('#overlay .updatePanel')
    if(!panel)return
    const find=s=>panel.querySelector(s)
    const busy=['checking','downloading','installing'].includes(phase)
    const locked=document.querySelector('#mappingTools').hasAttribute('data-live')
    find('[data-update-kind]').textContent=installed?'当前安装版':'当前便携版'
    find('[data-current]').textContent=current||'—'
    find('[data-target]').textContent=version||'—'
    find('[data-target-label]').textContent=version?.includes('-beta.')?'测试版':version?'正式版':'可用版本'
    find('select').value=preview?'preview':'stable'
    find('[data-auto]').checked=!!automatic
    find('select').disabled=find('[data-auto]').disabled=busy||phase==='inactive'
    find('progress').hidden=phase!=='downloading'
    find('progress').value=percent||0
    const title=message||({checking:'正在检查更新…',available:'更新内容',downloading:'正在下载 · '+percent+'%',
      installing:'正在保存配置…',ready:'校验通过，可以安装',current:'已是当前通道的最新版本'})[phase]||'按需检查更新'
    find('[role=status]').textContent=title
    const detail=notes|| (preview?'测试通道会接收测试版及更新的正式版。':'正式通道只接收正式版。')+
      ' 切换通道不会降级。检查更新时仅向 GitHub 请求版本信息。'
    if(find('p').textContent!==detail)find('p').textContent=detail
    find('.updateFooter span').textContent=phase==='ready'?
      (locked?'请先停止映射':'安装后将重新打开 FreeInput'):size?(size/1048576).toFixed(1)+' MB':''
    const actions=find('.diagnosticActions')
    function button(command,label,disabled=false){
      const b=document.createElement('button')
      b.dataset.command=command;b.textContent=label;b.disabled=disabled
      return b
    }
    const key=[phase,locked,version].join(' ')
    if(actions.dataset.state===key)return
    actions.dataset.state=key
    actions.replaceChildren()
    if(phase==='downloading')actions.append(button('cancel','取消下载'))
    else if(version&&!busy){
      actions.append(button('skip','跳过此版本'),phase==='ready'?button('install','安装并重启',locked):button('download','下载更新'))
    }else if(!busy&&phase!=='inactive')actions.append(button('check',phase==='error'?'重试':'检查更新'))
  }
  if(bridge){
    bridge.addEventListener('message',({data})=>{
      if(data?.type!==type||!data.state)return
      state=data.state;paint()
    })
    send('state')
  }
  return {row,connect}
})()
