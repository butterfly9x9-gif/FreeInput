// Only the host can confirm runtime ownership. Saving, preparing a plan and
// replaying it locally are all independent of starting desktop output.
function installMappingChip(board,result,link){
  const bridge=link&&window.chrome.webview
  const tools=document.querySelector('#mappingTools')
  const label=board.querySelector('.chipLabel')
  const startHint=board.title
  let timer,drag,state='idle',version=0
  const busy=()=>['preparing','starting','stopping'].includes(state)
  const stoppable=()=>['active','paused','waiting'].includes(state)
  function paint(next){
    state=next
    const retry=state==='release'
    const engaged=stoppable()
    const text=retry?'重试释放':engaged?'停止映射':state==='stopping'?'停止中':busy()?'启动中':'启动映射'
    board.title=retry?'重试释放所有输出':engaged?
      (state==='waiting'?'正在等待手柄重连':'切回 FreeInput 自动暂停，切出后恢复')+'。单击或向右拔出停止映射。':startHint
    if(label.textContent!==text)label.textContent=text
    board.setAttribute('aria-label',text)
    board.setAttribute('aria-busy',String(busy()))
    board.toggleAttribute('data-powered',state==='active'||state==='paused')
    board.toggleAttribute('data-stoppable',engaged)
    board.toggleAttribute('data-busy',busy())
    board.toggleAttribute('data-release',retry)
    const locked=engaged||busy()||retry
    if(locked!==tools.hasAttribute('data-live')){
      tools.toggleAttribute('data-live',locked)
      quickPair.paint()
      if(locked)quickPair.suspend()
      else quickPair.resume()
    }
  }
  function dismiss(){
    clearTimeout(timer)
    result.hidden=true
  }
  function notice(text,report=null){
    dismiss()
    result.replaceChildren(text)
    result.hidden=false
    function action(title,run){
      const button=document.createElement('button')
      button.textContent=title
      button.onclick=run
      result.append(button)
    }
    if(report?.validated)action('试运行 ↗',()=>mappingTrace.open(report))
    if(report?.checks?.length||report?.partialInputs?.length)action('查看详情',()=>link.details(report.checks,report.partialInputs))
    if(report){
      const pending=db.names.flatMap((_,i)=>{
        const binding=profile().bindings[i]
        return !!binding?.in.length!==!!binding?.out.length?[i]:[]
      })
      if(pending.length)action('补全 '+pending.length+' 项 ↗',()=>{
        current=pending[0]
        render()
        if(!link?.choose())changeMode(profile().bindings[current].in.length?'out':'in')
      })
    }
    timer=setTimeout(dismiss,10000)
  }
  let launchReport=null,closeReview=null
  bridge?.addEventListener('message',({data})=>{
    if(data?.type!=='freeinput-live')return
    // A previous plan can expire while its replacement is still in flight.
    if(state==='preparing'&&data.state==='idle')return
    if(data.version&&data.version<version)return
    if(data.review||data.gravityReview){
      if(state!=='starting'||version!==data.version||closeReview)return
      const reply=accepted=>bridge.postMessage({type:'freeinput-live',cmd:'answer',
        version:data.version,requestId:data.requestId,accepted})
      dismiss()
      try{closeReview=data.gravityReview?quaternionReview(data.gravityReview,true,reply):mappingStartReview(data.review,reply)}
      catch(error){reply(false);throw error}
      return
    }
    closeReview?.()
    closeReview=null
    const report=launchReport
    if(data.state!=='starting')link.startingOutput(false)
    paint(data.state)
    if(state==='starting'||state==='stopping'){if(data.text?.includes('加速度计'))notice(data.text);return}
    launchReport=null
    notice(data.text,report)
  })
  function send(cmd){
    bridge.postMessage({type:'freeinput-live',cmd,version})
  }
  async function activate(){
    dismiss()
    if(stoppable()||state==='release'){
      paint('stopping')
      send('stop')
      return
    }
    if(deviceLibrary.mismatch()){
      showOverlay('library')
      deviceLibrary.preview()
      return
    }
    if(!link){
      notice('浏览器预览 · 请在桌面版启动映射',{})
      return
    }
    const target=profile().profileId,source=activeInput?.key
    paint('preparing')
    const report=await link.prepare()
    if(state!=='preparing')return
    if(!report){paint('idle');return} // The workspace already reported the failed transaction.
    if(!report.validated||!report.liveReady){
      paint('idle')
      return notice(report.validated?'请连接配置对应的手柄后启动':'没有可启动的映射',report)
    }
    if(target!==profile().profileId||!source||source!==activeInput?.key||deviceLibrary.mismatch()){
      paint('idle')
      return notice('配置或手柄已切换，请重新启动映射')
    }
    version=report.version
    launchReport=report
    paint('starting')
    link.startingOutput(true)
    send('start')
  }
  // Tap works in either state. A drag must move toward the socket to start
  // or away from it to stop, and may be pulled back before letting go.
  board.onpointerdown=e=>{
    if(e.button!==0||!e.isPrimary||busy())return
    const scale=board.getBoundingClientRect().width/board.offsetWidth
    const seat=parseFloat(getComputedStyle(board).getPropertyValue('--seat'))
    drag={x:e.clientX,y:e.clientY,scale,seat,out:stoppable(),moved:false,cancel:false}
    board.setPointerCapture(e.pointerId)
  }
  function slide(e){
    if(!drag||!board.hasPointerCapture(e.pointerId))return
    const dx=(drag.x-e.clientX)/drag.scale*(drag.out?-1:1)
    const dy=Math.abs(drag.y-e.clientY)/drag.scale
    if(!drag.moved&&Math.max(Math.abs(dx),dy)<5)return
    drag.moved=true
    drag.cancel=dx<10||dy>30
    const travel=dy>30?0:Math.max(0,Math.min(drag.seat,dx+drag.seat-10))
    board.setAttribute('data-dragging','')
    board.style.setProperty('--insertion',(drag.out?travel-drag.seat:-travel)+'px')
  }
  board.onpointermove=board.onpointerup=slide
  board.onlostpointercapture=()=>{
    board.removeAttribute('data-dragging')
    board.style.removeProperty('--insertion')
  }
  board.onpointercancel=()=>{drag=null}
  board.onclick=e=>{
    const cancelled=e.detail>0&&(!drag||drag.cancel||drag.out!==stoppable())
    drag=null
    if(cancelled||busy())return
    const previous=state
    activate().catch(error=>{
      launchReport=null
      link?.startingOutput(false)
      paint(previous)
      notice('映射请求失败 · '+error.message)
    })
  }
  return {dismiss,notice}
}
