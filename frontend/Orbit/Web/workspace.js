const overlay=$('#overlay')
function drawGhost(){
  const canvas=$('#ghost')
  canvas.hidden=mode==='both'||db.noGhost
  if(canvas.hidden||canvas.dataset.name===actionsView.primary(current))return
  // Switching the foreground device must not restart the background blend.
  const name=canvas.dataset.name=actionsView.primary(current)
  const previous=canvas.cloneNode(), next=canvas.cloneNode()
  previous.getContext('2d').drawImage(canvas,0,0)
  const ctx=next.getContext('2d')
  ctx.clearRect(0,0,210,46)
  ctx.font='900 41px "Microsoft YaHei",sans-serif'
  ctx.textAlign='center'
  ctx.textBaseline='middle'
  const letters=Array.from(name)
  const half=Math.ceil(letters.length/2)
  const size=Math.min(35,Math.floor(42/half))
  ctx.font='900 '+size+'px "Microsoft YaHei",sans-serif'
  for(const [i,chars] of [letters.slice(0,half),letters.slice(half)].entries()){
    chars.forEach((char,j)=>ctx.fillText(char,i?190:20,22+(j-(chars.length-1)/2)*size))
  }
  const pixels=ctx.getImageData(0,0,210,46)
  for(let i=3;i<pixels.data.length;i+=4)pixels.data[i]=pixels.data[i]>85?255:0
  ctx.putImageData(pixels,0,0)
  // Blend glyphs inside the canvas. The shell controls opacity and drift.
  cancelAnimationFrame(canvas.frame)
  const screen=canvas.getContext('2d'),start=performance.now()
  function blend(t){
    const f=Math.max(0,Math.min(1,(t-start)/175))
    screen.clearRect(0,0,canvas.width,canvas.height)
    screen.globalCompositeOperation='lighter'
    screen.globalAlpha=1-f
    screen.drawImage(previous,0,0)
    screen.globalAlpha=f
    screen.drawImage(next,0,0)
    screen.globalAlpha=1
    screen.globalCompositeOperation='source-over'
    if(f<1)canvas.frame=requestAnimationFrame(blend)
  }
  blend(matchMedia('(prefers-reduced-motion: reduce)').matches?start+175:start)
}
function drawStrip(){
  const track=$('#strip div'),items=actionsView.list(),count=items.length
  if(padDefaults.strip(track))return
  if(track.children.length!==count)track.innerHTML=items.map(i=>'<button data-index="'+i+'"></button>').join('')
  for(const [j,button] of [...track.children].entries()){
    const i=items[j]
    button.dataset.index=i
    const d=(j-items.indexOf(current)+count+Math.floor(count/2))%count-Math.floor(count/2)
    button.inert=Math.abs(d)>2
    button.style.transition=button.inert?'none':''
    button.style.transform='translate('+d*155+'px,'+d*d*6+'px) rotate('+d*4+'deg)'
    button.style.opacity=button.inert?0:1-Math.abs(d)*.32
    button.ariaPressed=!d
    button.textContent=actionsView.title(i);button.title=d?'选择 '+button.textContent:'点击改名或删除'
  }
}
function setupStrip(){
  const track=$('#strip div')
  track.onclick=e=>{const b=e.target.closest('button');if(b)+b.dataset.index===current?editAction(b):actionsView.go(+b.dataset.index)}
  track.onwheel=wheel.onwheel
  let x
  track.onpointerdown=e=>{x=e.clientX}
  track.onpointermove=e=>{
    if(!e.buttons||x==null||Math.abs(e.clientX-x)<50)return
    track.setPointerCapture(e.pointerId)
    spin(Math.sign(x-e.clientX));x=e.clientX
  }
  track.onpointerup=track.onpointercancel=()=>x=null
  $('#newAction').onclick=()=>nameEntry(true)
}
function showOverlay(page){
  overlay.dataset.page=page
  overlay.innerHTML='<div class="sheetHead"><h2>'+(page==='library'?'配置库':'设置')+'</h2><button data-close aria-label="关闭">×</button></div><section></section>'
  const icon=document.querySelector('#profiles #'+page+' .pixel')
  if(icon)overlay.querySelector('h2').prepend(icon.cloneNode(true))
  if(page==='library')paintLibrary()
  else paintSettings()
  overlay.showModal()
}
function paintLibrary(){
  const list=overlay.querySelector('section')
  const label=(items,side,i)=>items?.length?items.map(id=>escapeText(portText(side,id,i))).join('、'):'—'
  list.innerHTML=profileLibrary.sidebar()+'<main><div><h3>行为库 · '+escapeText(layers.current()?.name||'基础层')+'</h3><button data-create="action">＋ 添加行为</button></div>'+
    '<p>深色文字为当前绑定，浅色文字为常用候选。点击行为名可编辑名称和别名，点击两侧进入映射。</p>'+
    '<div class="rows"><div><b>输入</b><b>行为</b><b>输出</b></div>'+actionsView.catalog().all.map(i=>{
      const cell=side=>{
        const ids=profile().bindings[i]?.[side]||[]
        const more=memory(i)[side].filter(v=>!ids.includes(v))
        return '<span>'+label(ids,side,i)+(more?.length?'<small>常用　'+label(more,side,i)+'</small>':'')+'</span>'
      }
      return '<button data-pick="'+i+'" aria-pressed="'+(current===i)+'">'+cell('in')+'<b>'+escapeText(actionsView.title(i))+'</b>'+cell('out')+'</button>'
    }).join('')+'</div></main>'
  queueMicrotask(()=>{
    const selected=list.querySelector('.profileTag[aria-pressed=true]')
    if(!selected||!overlay.open)return
    const controls=list.querySelector('.profileCommands')
    controls?.scrollIntoView({block:'nearest'})
    selected.scrollIntoView({block:'nearest'})
  })
}
function mouseKeyIcon(i){
  const key=['M2 5H3V3H5V2H7V10H2Z','M7 3H11V10H7Z','M11 2H13V3H15V5H16V10H11Z'][i]
  return `<svg viewBox="0 0 18 22" class="pixel" aria-hidden="true">
    <path fill-rule="evenodd" d="M5 0H13V1H15V3H17V5H18V17H17V19H15V21H13V22H5V21H3V19H1V17H0V5H1V3H3V1H5Z
      M5 2V3H3V5H2V17H3V19H5V20H13V19H15V17H16V5H15V3H13V2Z"/>
    <path d="M2 10H16V12H2Z M8 2H10V10H8Z M6 4H12V9H6Z"/>
    <path d="${key}" fill="var(--marker)" stroke="currentColor" stroke-width="1"/>
  </svg>`
}
function paintSettings(){
  overlay.removeAttribute('data-diagnostic')
  const roles=[...mouseRoles()]
  const mouseFields=mouseNames.map((name,i)=>`<label>
    <span>${mouseKeyIcon(i)}${name}</span>
    <select data-mouse="${i}">${Object.entries(roleNames).map(([key,label])=>
      `<option value="${key}" ${roles[i]===key?'selected':''}>${label}</option>`).join('')}</select>
  </label>`).join('')
  const sensors=!deviceLibrary.source()&&inputKind()==='通用 HID'?['触摸板','陀螺仪'].map(name=>
    `<label><input type="checkbox" data-hid-sensor="${name}" ${board().sensors?.includes(name)?'checked':''}>${name}</label>`).join(''):''
  overlay.querySelector('section').innerHTML=`<main class="settingsPanel">
    <div class="settingLine"><h3>外观</h3>
      <label><input type="checkbox" id="showGhost" ${db.noGhost?'':'checked'}>显示背景行为字</label>
    </div>
    <div class="mouseRoles"><h3>鼠标操作</h3>${mouseFields}</div>
    <div class="settingLine"><h3>截取按键表</h3><label>采集快捷键　<select id="captureKey">${Array.from({length:12},(_,i)=>'<option value="'+(i+1)+'" '+((db.captureKey||8)===i+1?'selected':'')+'>F'+(i+1)+'</option>').join('')}</select></label></div>
    <div class="layoutSample attached">
      <h3>${activeInput?'当前输入设备':'配置手柄'}</h3>${toolsForInput()}
      ${behaviorLink?'<label class="hideController" title="修改后从下次启动映射生效"><input type="checkbox" id="hideController" '+(db.hideController===false?'':'checked')+'>启动映射时隐藏实体手柄（HidHide）</label>':''}
      ${sensors?'<div class="sensorChoices">'+sensors+'</div>':''}
      ${window.orbitSources?'<div class="sourceState"><span>'+escapeText(sourceSession.state||'正在查找手柄')+'</span><button data-reconnect>重新连接</button></div>':''}
    </div>
    <div data-session-gyro hidden><div class="settingLine"><h3>陀螺仪</h3><button data-recalibrate>重新校准</button></div><p role="status"></p></div>
    <div class="diagnostics">
      <div class="settingLine"><h3>诊断</h3><div class="diagnosticActions">${behaviorLink?'<button data-drivers>驱动管理</button>':''}<button data-inspect>查看详情 →</button></div></div>
      <dl><div><dt>显示区域</dt><dd data-window-size></dd></div>
        <div><dt>配置</dt><dd>${new Set(db.profiles.map(p=>p.libraryId||p)).size}</dd></div>
        <div><dt>行为</dt><dd>${db.names.length}</dd></div></dl>
    </div>
    ${desktopUpdates.row()}
    <div><div class="settingLine"><h3>项目地址</h3>
      <div class="diagnosticActions">
        <a target="_blank" rel="noopener noreferrer" href="https://github.com/SHUxBUTTERFLY/FreeInput">FreeInput ↗</a>
        <a target="_blank" rel="noopener noreferrer" href="https://github.com/SHUxBUTTERFLY/FreeHid">FreeHid ↗</a>
      </div>
    </div><p data-project-error role="status" hidden></p></div></main>`
  desktopUpdates.connect()
  refreshWindowSize()
  overlay.querySelector('[data-inspect]').onclick=diagnosticPanel.open
  if(behaviorLink)overlay.querySelector('[data-drivers]').onclick=deviceMaintenance.open
  deviceMaintenance.displaySensor()
  for(const el of overlay.querySelectorAll('[data-hid-sensor]'))el.onchange=()=>{
    const sensors=new Set(board().sensors)
    if(el.checked)sensors.add(el.dataset.hidSensor)
    else sensors.delete(el.dataset.hidSensor)
    board().sensors=[...sensors]
    clearBuild()
    rebuildBoard()
  }
  for(const el of overlay.querySelectorAll('[data-mouse]'))el.onchange=()=>{
    const i=+el.dataset.mouse,j=roles.indexOf(el.value)
    ;[roles[i],roles[j]]=[roles[j],roles[i]]
    db.mouseRoles=roles;save();clearBuild();rebuildBoard()
    for(const field of overlay.querySelectorAll('[data-mouse]'))field.value=roles[field.dataset.mouse]
  }
  if(behaviorLink)$('#hideController').onchange=e=>{db.hideController=e.target.checked;save()}
  $('#showGhost').onchange=e=>{db.noGhost=!e.target.checked;save();drawGhost()}
  $('#captureKey').onchange=e=>{db.captureKey=+e.target.value;save()}
}
function refreshWindowSize(){
  const size=overlay.querySelector('[data-window-size]')
  if(size)size.textContent=innerWidth+' × '+innerHeight
}
window.addEventListener('resize',refreshWindowSize)
window.chrome?.webview?.addEventListener('message',({data})=>{
  if(data?.type!=='project-link-error')return
  const error=overlay.querySelector('[data-project-error]')
  if(!error)return
  error.textContent='未能打开浏览器，请复制链接　'+data.url
  error.hidden=false
})
overlay.onclick=e=>{
  const button=e.target.closest('button')
  if(!button)return
  const d=button.dataset
  if('close' in d)overlay.close()
  if('reconnect' in d)sourceSession.request(sourceSession.selected)
  if(d.profileAction)return profileLibrary.run(d.profileAction)
  if('convertInput' in d)deviceLibrary.preview()
  if(d.profile!==undefined){deviceLibrary.select(+d.profile);paintLibrary()}
  if(d.pick!==undefined){
    current=+d.pick
    if(!actionsView.list().includes(current))actionsView.scope(false)
    if(e.target.closest('b')){render();editAction(e.target.closest("b"));return}
    overlay.close();changeMode('both')
  }
  if(d.create)nameEntry(d.create==='action')

}
