// Same channel order as the compiled plan. Only the native recorder can
// produce output events. This view never predicts, repeats or holds a key.
const mappingTrace=(()=>{
  const type='freeinput-trace'
  let observe=null
  function open(report){
    if(observe)return
    const {version,channels}=report,web=window.chrome.webview
    const send=(cmd,values)=>web.postMessage({type,version,cmd,values})
    const dlg=document.createElement('dialog')
    dlg.id='mappingTrace'
    dlg.className='studioDialog tracePanel'
    dlg.innerHTML='<header><h3>映射试运行</h3><button aria-label="关闭">×</button></header>'+
      '<main><p>操作手柄或下方控件。只记录输出，不向游戏发送。</p>'+
      '<section aria-label="输入控件"></section><div class="traceScreen"><div><span>时间 / ms</span><span>输出控件</span><span>事件</span></div>'+
      '<ol role="log" aria-label="输出记录"><li>等待输入</li></ol></div>'+
      '<footer><span>本机核心</span><button>释放全部</button></footer></main>'
    const log=dlg.querySelector('ol'),grid=dlg.querySelector('section')
    let base=null,previous='',hadDevice=false
    const manual=channels.map(()=>0),hardware=manual.slice()
    function flush(){
      const values=manual.map((value,i)=>value||hardware[i])
      const key=values.join(',')
      if(key===previous)return
      previous=key
      grid.querySelectorAll('[data-channel]').forEach((el,i)=>{
        const val=values[i]
        if(el.tagName==='BUTTON')el.ariaPressed=String(!!val)
        else {
          el.querySelector('input').value=val/100
          el.querySelector('output').textContent=Math.round(val/100)+'%'
        }
      })
      send('sample',values)
    }
    function release(reason='reset'){
      send(reason)
      manual.fill(0);hardware.fill(0)
      previous=''
      grid.querySelectorAll('button').forEach(el=>el.ariaPressed='false')
      grid.querySelectorAll('input').forEach(el=>{el.value=0;el.nextElementSibling.value='0%'})
    }
    for(const [i,channel] of channels.entries()){
      const axis=channel.type!==0
      const el=document.createElement(axis?'label':'button')
      el.dataset.channel=channel.id
      if(axis){
        el.innerHTML='<span></span><input type="range" max="100" step="0.01"><output></output>'
        el.querySelector('span').textContent=partLabel(channel.id)
        const input=el.querySelector('input')
        input.min=channel.type===1?0:-100
        input.oninput=()=>{manual[i]=Math.round(+input.value*100);flush()}
      }else{
        el.textContent=partLabel(channel.id)
        const down=value=>{manual[i]=value;flush()}
        el.onpointerdown=e=>{if(e.button===0){el.setPointerCapture(e.pointerId);down(1)}}
        el.onlostpointercapture=el.onpointercancel=()=>down(0)
        el.onkeydown=e=>{if(e.key===' '||e.key==='Enter'){e.preventDefault();down(1)}}
        el.onkeyup=e=>{if(e.key===' '||e.key==='Enter')down(0)}
        el.onblur=()=>{if(manual[i]&&!el.matches(':active'))down(0)}
      }
      grid.append(el)
    }
    function onEvent({data}){
      if(data?.type!==type||data.version!==version)return
      if(base==null){base=data.events[0].atUs;log.replaceChildren()}
      for(const e of data.events){
        const row=document.createElement('li')
        const label=e.notches?(e.notches>0?'↑ ':'↓ ')+Math.abs(e.notches)+' 格':
          e.x||e.y?[e.x,e.y].map(n=>+n.toFixed(3)).join(', '):e.down?'按下':'松开'
        row.dataset.high=String(!!e.notches||e.down)
        for(const text of [((e.atUs-base)/1000).toFixed(1),partLabel(e.target),label]){
          const cell=document.createElement('span')
          cell.textContent=text
          row.append(cell)
        }
        log.append(row)
        if(log.childElementCount>120)log.firstElementChild.remove()
      }
      log.scrollTop=log.scrollHeight
    }
    observe=sample=>{
      // The native monitor and recording host both gate on WPF activation.
      // WebView's document may lack keyboard focus while the window is active.
      if(!sample||(!sample.native&&!document.hasFocus())){
        if(hadDevice)release('device-lost')
        hadDevice=false
        return
      }
      hadDevice=true
      // The desktop recorder consumes the full native frame (including IMU
      // and contact IDs). Sending scalar samples too would duplicate edges.
      if(sample.native&&window.orbitSources&&activeInput?.order)return
      channels.forEach(({id,type},i)=>{
        if(type===0)hardware[i]=(sample.travel?.[id]!=null?sample.travel[id]>=.5:sample.keys[id])?1:0
        else {
          const v=type===1?sample.travel?.[id]:sample.axes[id.startsWith('HidAxis')?Number(id.slice(7))-1:stickAxes.indexOf(id)]
          hardware[i]=Math.round(Math.max(-1,Math.min(1,v||0))*10000)
        }
      })
      flush()
    }
    web.addEventListener('message',onEvent)
    const blur=()=>release('focus-lost')
    window.addEventListener('blur',blur)
    dlg.querySelector('header button').onclick=()=>dlg.close()
    dlg.querySelector('footer button').onclick=()=>release()
    dlg.onclose=()=>{
      observe=null
      send('stop')
      window.removeEventListener('blur',blur)
      web.removeEventListener('message',onEvent)
      dlg.remove()
    }
    document.body.append(dlg)
    dlg.showModal()
    send('start')
    flush()
  }
  return {open,observe:sample=>observe?.(sample)}
})()
