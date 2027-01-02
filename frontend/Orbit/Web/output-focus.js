// Per-action output parameters are persisted. The preview never sends OS input.
function isOutputKey(b){
  if(b.closest('.tkl'))return true
  if(b.closest('.optical'))return b.matches('.mouse0,.mouse1,.mouse2,.mouse3,.mouse4,.mouse5,.mouse6')
  return !!b.closest('.pad')&&!b.matches('.stick,.travel,.gyro,.touch,.rail')
}
function isButtonPort(id){
  return id.includes(' / ')&&!keyDirections.isGroup(id)&&!touchModel.isPad(id)&&
    !analogOutput.portType(id)&&!id.startsWith('鼠标 / 滚轮')
}
function outputDescription(p){
  if(p.analogOutput)return analogOutput.describe(p.analogOutput)
  if(p.notches)return p.notches+' 格'+(p.repeat?' · '+p.hz+' Hz':'')
  return [p.latch?'切换保持':'',p.repeat?'连发 '+(p.hz??8)+' Hz':''].filter(Boolean).join(' · ')
}
function portSlider(field,label,min,max,unit,track,step=1){
  return `<div class="poseParam" data-field="${field}"${track?' data-track="'+track+'"':''}>
    <span>${label}</span><input type="range" min="${min}" max="${max}" step="${step}" aria-label="${label}推子">
    <label><input type="number" min="${min}" max="${max}" step="${step}" aria-label="${label}">${unit}</label></div>`
}
function portSwitch(key,label){
  return `<button class="outputSwitch" role="switch" data-opt="${key}"><i></i>${label}</button>`
}
function setupPortFocus(b){
  const id=b.dataset.id
  const name=partLabel(id)
  const scroll=b.matches('.mouse3,.mouse4')
  const type=scroll?'滚轮':b.stickBody?'摇杆按压':'按键'
  const controls=scroll?`<div class="aoBank" role="group" aria-label="滚动方式">
       <button data-once>${instrumentGlyph('once')}单次滚动</button>
       <button data-opt="repeat">${instrumentGlyph('repeat')}按住连滚</button>
     </div>
     <div class="wheelParams">${portSlider('notches','每次滚动',1,12,'格')}${portSlider('hz','连滚频率',1,20,'Hz')}</div>
     <p></p>`:
     `<div class="effectRow">${portSwitch('latch','切换保持')}<p></p></div>
     <div class="effectRow">${portSwitch('repeat','连发')}${portSlider('hz','频率',1,20,'Hz')}</div>`
  detail.classList.add('depthFocus','gyroFocus','buttonFocus','portFocus')
  detail.setAttribute('aria-label',(mode==='in'?'输入':'输出')+' · '+name)
  detail.innerHTML=`<div class="gyroDesk">
    <div class="gyroTitle" data-default="true"></div>
    <button id="bind"></button>
    <div class="gyroActions"><span>${scroll?'':type+' · '}${escapeText(name)}</span><button id="back">返回　Esc</button></div>
    <section class="buttonRig portRig${scroll?' scrollRig':''}" aria-label="${type}调参">
      <div class="keyScope">
        <div class="keyReadout"><h3>${scroll?(b.matches('.mouse3')?'向上滚动':'向下滚动'):'按键输出'}</h3><span class="portStatus"></span>
          <button class="keyPlay">演示</button></div>
        ${outputPlot(scroll)}
        <div class="keyFoot"><span role="status"></span></div>
      </div>
      <div class="keyControls">${controls}</div>
    </section>
  </div><button id="press" aria-label="测试 ${escapeText(name)}"></button>`
  if(scroll){
    detail.querySelector('.keyFoot').append(detail.querySelector('.keyPlay'))
    for(const slider of detail.querySelectorAll('.wheelParams input[type=range]')){
      const scale=document.createElement('div')
      scale.className='wheelScale'
      scale.ariaHidden='true'
      const interval=Number(slider.max)/4
      for(let i=Number(slider.min);i<=Number(slider.max);i++){
        const mark=document.createElement('span')
        if(i===Number(slider.min)||i%interval===0)mark.textContent=i
        scale.append(mark)
      }
      slider.after(scale)
    }
  }
}
function connectPortFocus(b,press,exit,fitKey){
  const id=b.dataset.id
  press.classList.toggle('mouseHit',b.matches('.mouseFocus'))
  const panel=detail.querySelector('.portRig'),link=$('#bind')
  const get=q=>panel.querySelector(q)
  const play=get('.keyPlay'),status=get('.portStatus'),note=get('.keyFoot span')
  const {detachFocus}=positionFocus(b.rocker||b.stickBody||b,press,232,fitKey)
  const detachDismiss=dismissOnBlank(detail,()=>exit())
  const p={}
  function storeField(field,value){
    p[field]=value
    rememberSettings(mode,id,{...settingsFor(mode,id),[field]:value})
    save()
    paint()
  }
  const preview=outputPreview(b,press,get,p,status,note,storeField)
  const sliders=[...panel.querySelectorAll('.poseParam')]
  const switches=[...panel.querySelectorAll('[role=switch]')]
  const once=get('[data-once]'),repeat=get('.aoBank [data-opt=repeat]')
  if(once){
    once.onclick=()=>{if(p.repeat)storeField('repeat',false)}
    repeat.onclick=()=>{if(!p.repeat)storeField('repeat',true)}
  }
  function paint(){
    for(const toggle of switches)toggle.ariaChecked=String(!!p[toggle.dataset.opt])
    if(once){
      once.ariaPressed=String(!p.repeat)
      repeat.ariaPressed=String(!!p.repeat)
      get('.wheelParams+p').textContent=p.repeat?'按住时每秒滚动 '+p.hz+' 次，松开即停。':'每次触发只滚动一次，按住不会重复。'
    }
    for(const line of sliders){
      const key=line.dataset.field
      for(const input of line.querySelectorAll('input')){
        input.disabled=key==='hz'&&!p.repeat
        if(document.activeElement!==input||input.type==='range')input.value=p[key]
      }
    }
    if(get('.effectRow p'))get('.effectRow p').textContent=p.latch?
      (p.repeat?'触发一次开始连发，再次触发停止。':'触发一次保持按下，再次触发松开。'):
      (p.repeat?'行为生效期间连续按下和松开。':'行为开始时按下，行为结束时松开。')
    preview.reset()
  }
  for(const toggle of switches)toggle.onclick=()=>{
    const key=toggle.dataset.opt
    storeField(key,!p[key])
  }
  for(const line of sliders){
    const [slider,num]=line.querySelectorAll('input')
    slider.oninput=()=>storeField(line.dataset.field,slider.valueAsNumber)
    num.onchange=()=>{
      if(Number.isFinite(num.valueAsNumber)){
        slider.value=Math.round(num.valueAsNumber)
        storeField(line.dataset.field,slider.valueAsNumber)
      }
      num.value=p[line.dataset.field]
    }
    num.onkeydown=e=>{if(e.key==='Enter')num.blur()}
  }
  setupStrip()
  press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
  $('#back').onclick=()=>exit()
  if(play)play.onclick=()=>preview.demo()
  link.onclick=()=>bind(mode,id)
  detail.refreshAction=()=>{
    const saved=settingsFor(mode,id)
    Object.assign(p,{repeat:saved.repeat??false,hz:saved.hz??8})
    if(b.matches('.mouse3,.mouse4'))p.notches=saved.notches??1
    else p.latch=!!saved.latch
    const bound=active()[mode].includes(id)
    link.ariaPressed=String(bound)
    link.textContent=(bound?'解除绑定':'绑定到')+'「'+db.names[current]+'」'
    link.title=link.textContent
    refreshKeys(equipment,mode)
    paint();drawStrip()
  }
  const cancel=()=>preview.reset()
  window.addEventListener('blur',cancel)
  detail.onclose=()=>{
    window.removeEventListener('blur',cancel)
    preview.reset();preview.destroy?.();detachDismiss();detachFocus()
    delete detail.refreshAction
    detail.classList.remove('depthFocus','gyroFocus','buttonFocus','portFocus')
    detail.replaceChildren()
  }
  detail.refreshAction()
  detail.focus({preventScroll:true})
}
function outputPlot(scroll){
  return `<div class="signalChart">
    <div class="traceLabels"><b>行为</b><b>${scroll?'滚动':'输出'}</b></div>
    <div class="traceGrid">
      <svg aria-hidden="true" viewBox="0 0 720 150" preserveAspectRatio="none">
        <path class="inWave"/><path class="outWave"/><path class="cursor"/>
      </svg>
      <div class="traceScale"><span>0</span><span>0.5</span><span>1.0</span><span>1.5</span><span>2 s</span></div>
      <button class="rateHandle" role="slider" aria-label="${scroll?'连滚':'连发'}频率" aria-valuemin="1" aria-valuemax="20" title="左右拖动调整频率"></button>
    </div>
  </div>`
}
// All times are milliseconds. Latching consumes rising edges only, then the
// repeat oscillator gates each active interval, starting on its leading edge.
function outputIntervals(input,p,end){
  if(!p.latch)return input.map(([a,b])=>[a,b??end])
  const held=[]
  for(let i=0;i<input.length;i+=2)held.push([input[i][0],input[i+1]?.[0]??end])
  return held
}
function outputPreview(b,press,get,p,status,note,storeField){
  const scroll=b.matches('.mouse3,.mouse4')
  const play=get('.keyPlay'),handle=get('.rateHandle'),chart=get('.traceGrid')
  const inWave=get('.inWave'),outWave=get('.outWave'),cursor=get('.cursor')
  const sample=[[140,830],[1300,1640]]
  let start,raf,source='',edges=[],held=false,until=0,drag
  const period=()=>1000/p.hz
  const time=()=>performance.now()-start
  function pulses(list,left){
    let d=''
    for(const [start,end] of list){
      const step=p.repeat?period():Infinity
      const first=p.repeat?Math.max(0,Math.ceil((left-start)/step)):0
      for(let at=p.repeat?start+first*step:start;at<end&&at<left+2000;at+=step){
        if(at<left)continue
        const x=Math.round((at-left)*.36)
        const dir=b.matches('.mouse3')?-1:1
        const tip=114+dir*(10+p.notches*1.8)
        d+='M'+x+' '+(114-dir*16)+'V'+tip+'m-10 '+(dir*-5)+'h5v'+(dir*2.5)+'h10v'+(dir*-2.5)+'h5'
      }
    }
    return d
  }
  function wave(list,y,left,blink){
    const x=t=>Math.round((t-left)*.36)
    let d='M0 '+y
    const step=blink?period():Infinity
    for(const [a,b] of list){
      if(b<=left||a>=left+2000)continue
      const n=blink?Math.max(0,Math.floor((left-a)/step)):0
      for(let t=blink?a+n*step:a;t<b&&t<left+2000;t+=step){
        const last=Math.min(t+step/2,b,left+2000)
        if(last<=left)continue
        d+='H'+Math.max(0,x(t))+'V'+(y-35)+'H'+x(last)+'V'+y
      }
    }
    return d+'H720'
  }
  function render(t=0){
    const idle=!source,example=idle||source==='demo'
    const left=Math.max(0,t-2000),all=example?sample:edges
    const input=all.map(([a,b])=>[a,b??t])
    const output=outputIntervals(all,p,example?2000:t)
    const active=all.filter(([a])=>a<=t)
    const last=active.at(-1)
    const on=!idle&&!!last&&(p.latch?active.length%2===1:last[1]==null||t<last[1])
    const high=on&&(scroll?(p.repeat?(t-last[0])%period()<Math.min(85,period()/2):t-last[0]<85):
      !p.repeat||(t-last[0])%period()<period()/2)
    b.classList.toggle('pressing',high)
    inWave.setAttribute('d',wave(input,56,left,false))
    outWave.setAttribute('d',scroll?pulses(output,left):wave(output,131,left,p.repeat))
    cursor.setAttribute('d',idle?'':'M'+Math.min(719,Math.round(t*.36))+' 0V150')
    status.textContent=idle?'示例':on?(p.repeat?'连发中':p.latch?'已保持':'按下'):'已松开'
    if(scroll){
      const n=active.reduce((total,[a,z])=>total+(p.repeat?Math.max(1,Math.ceil((Math.min(z??t,t)-a)/period())):1),0)
      status.textContent=idle?'每次 '+p.notches+' 格':'已滚动 '+n*p.notches+' 格'
    }
    status.classList.toggle('lit',scroll?high:on)
    play.textContent=idle?'演示':'停止'
    play.classList.toggle('playing',!idle)
    handle.hidden=!p.repeat||!idle
    handle.ariaValueNow=String(p.hz)
    handle.textContent=p.hz+' Hz'
    note.textContent=idle?(p.repeat?'拖动图中的频率调整连发速度，也可以按左侧按键试用。':'按左侧按键模拟行为，观察下方的输出变化。'):
      source==='demo'?'正在模拟两次触发':on&&p.latch?'再次按下左侧按键即可停止。':on?'松开左侧按键即可停止。':'再次按下可继续测试。'
    if(scroll)note.textContent=p.repeat?'按住左侧箭头试用 · 拖动图中频率调速':'按左侧箭头试用'
    if(!example){
      get('.traceScale').querySelectorAll('span').forEach((el,i)=>el.textContent=((left+i*500)/1000).toFixed(1)+(i===4?' s':''))
    }
  }
  function tick(){
    const t=time()
    if(source==='demo'&&t>=2000||source==='test'&&t>until&&!held&&!(p.latch&&edges.length%2))return reset()
    render(t)
    raf=requestAnimationFrame(tick)
  }
  function reset(){
    cancelAnimationFrame(raf);source='';held=false;edges=[]
    get('.traceScale').querySelectorAll('span').forEach((el,i)=>el.textContent=['0','0.5','1.0','1.5','2 s'][i])
    render()
  }
  function input(down){
    if(source==='demo')reset()
    if(held===down)return
    const fresh=!source
    if(fresh){source='test';start=performance.now()}
    held=down
    if(down)edges.push([time(),null])
    else{
      edges.at(-1)[1]=time()
      until=time()+850
    }
    if(fresh)tick()
    else render(time())
  }
  press.onpointerdown=e=>{
    if(e.button||!e.isPrimary)return
    press.setPointerCapture(e.pointerId);input(true)
  }
  press.onlostpointercapture=()=>{if(held)input(false)}
  press.onkeydown=press.onkeyup=e=>{
    if(![' ','Enter'].includes(e.key))return
    e.preventDefault()
    if(!e.repeat)input(e.type==='keydown')
  }
  handle.onpointerdown=e=>{
    if(e.button)return
    handle.setPointerCapture(e.pointerId)
    drag={x:e.clientX,hz:p.hz}
  }
  handle.onpointermove=e=>{
    if(!drag)return
    const v=Math.max(1,Math.min(20,drag.hz+Math.round((e.clientX-drag.x)*32/chart.getBoundingClientRect().width)))
    if(v!==p.hz)storeField('hz',v)
  }
  handle.onlostpointercapture=()=>{drag=null}
  handle.onkeydown=e=>{
    const next={ArrowLeft:p.hz-1,ArrowRight:p.hz+1,ArrowDown:p.hz-1,ArrowUp:p.hz+1,Home:1,End:20}[e.key]
    if(next==null)return
    e.preventDefault();e.stopPropagation();storeField('hz',Math.max(1,Math.min(20,next)))
  }
  return {reset,demo(){if(source)reset();else{source='demo';start=performance.now();tick()}}}
}
