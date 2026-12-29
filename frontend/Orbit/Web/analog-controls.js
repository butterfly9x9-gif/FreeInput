// Use the original field inputs for clamping, persistence and plot feedback.
const analogControls=(()=>{
  function wrap(node,cls){
    const box=document.createElement('div')
    box.className=cls
    node.before(box)
    box.append(node)
    return box
  }
  function drum(field,change){
    const slider=field.querySelector('input[type=range]')
    const name=field.querySelector('span').textContent
    const box=wrap(field.querySelector('label'),'aoDrum')
    box.insertAdjacentHTML('beforeend','<div class="aoRoll"><svg aria-hidden="true" viewBox="108 -1 20 28" shape-rendering="crispEdges"></svg></div>'+
      '<button type="button" aria-label="增加'+name+'"></button><button type="button" aria-label="减少'+name+'"></button>')
    const wheel=box.querySelector('.aoRoll')
    drawInstrumentWheel(wheel.querySelector('svg'),(svg,d,fill)=>{
      const line=document.createElementNS(svg.namespaceURI,'path')
      line.setAttribute('d',d)
      line.setAttribute('fill',fill)
      svg.append(line)
    })
    const step=+slider.step
    const adjust=value=>{
      slider.value=value
      change(slider)
    }
    const bump=sign=>adjust(slider.valueAsNumber+sign*step)
    if(!field.querySelector('.focusDial')){
      wheel.append(slider)
      slider.setAttribute('aria-label',name+'滚轮')
      slider.onkeydown=e=>{
        if(!['ArrowUp','ArrowDown','ArrowLeft','ArrowRight'].includes(e.key))return
        e.preventDefault()
        bump(e.key==='ArrowUp'||e.key==='ArrowRight'?1:-1)
      }
    }
    wheel.title='上下拖动或滚轮调节，Shift 精调'
    wheel.onpointerdown=e=>{
      if(e.button||!e.isPrimary)return
      e.preventDefault()
      slider.focus({preventScroll:true})
      wheel.setPointerCapture(e.pointerId)
      const start=slider.valueAsNumber
      const scale=wheel.getBoundingClientRect().height/wheel.offsetHeight
      wheel.onpointermove=m=>{
        if(!wheel.hasPointerCapture(m.pointerId))return
        const ticks=Math.trunc((e.clientY-m.clientY)/(scale*4))
        // Keep short movements exact. Accelerate long drags over large calibrations.
        const extra=m.shiftKey||step<1?0:Math.max(0,Math.abs(ticks)-5)**2
        adjust(start+ticks*step+Math.sign(ticks)*extra)
      }
    }
    box.onwheel=e=>{
      e.preventDefault();e.stopPropagation()
      if(box.contains(document.activeElement)&&document.activeElement.type==='number')document.activeElement.blur()
      bump(-Math.sign(e.deltaY))
    }
    box.querySelectorAll('button').forEach((btn,i)=>btn.onclick=()=>bump(i?-1:1))
  }
  function switchCap(btn){
    btn.classList.add('outputSwitch')
    btn.prepend(document.createElement('i'))
  }
  function selector(list){
    const box=wrap(list,'aoSpaceSelect')
    const dial=document.createElement('div')
    box.prepend(dial)
    const buttons=[...list.querySelectorAll('button')]
    const selected=()=>buttons.findIndex(btn=>btn.ariaPressed==='true')
    const last=buttons.length-1
    dial.className='aoSelector'
    const select=i=>{
      i=Math.max(0,Math.min(i,last))
      if(i!==selected())buttons[i].click()
    }
    dial.innerHTML='<canvas aria-hidden="true"></canvas><input type="range" min="0" step="1">'
    const slider=dial.querySelector('input')
    slider.max=last
    slider.setAttribute('aria-label',list.getAttribute('aria-label')+'旋钮')
    const angle=i=>-78+156*i/last
    const stops=buttons.map((btn,i)=>{
      const rad=angle(i)*Math.PI/180
      const mark=document.createElement('i')
      mark.style.transform='rotate('+angle(i)+'deg) translateY(var(--detent-offset,-60px))'
      const label=document.createElement('button')
      label.type='button'
      label.textContent=btn.textContent.replace(/^本地/,'')
      label.onclick=()=>select(i)
      label.tabIndex=-1
      label.style.left='calc(50% + var(--dial-span,90%) * '+Math.sin(rad)+')'
      label.style.top=(46-85*Math.cos(rad))+'%'
      dial.append(mark,label)
      return label
    })
    slider.oninput=e=>{e.stopPropagation();select(slider.valueAsNumber)}
    slider.onpointerdown=e=>{
      if(e.button||!e.isPrimary)return
      e.preventDefault()
      slider.focus({preventScroll:true})
      slider.setPointerCapture(e.pointerId)
      const start=selected(),scale=slider.getBoundingClientRect().height/slider.offsetHeight
      slider.onpointermove=m=>{
        if(!slider.hasPointerCapture(m.pointerId))return
        const dx=m.clientX-e.clientX,dy=e.clientY-m.clientY
        select(start+Math.round((Math.abs(dx)>Math.abs(dy)?dx:dy)/(24*scale)))
      }
    }
    slider.onwheel=e=>{
      e.preventDefault();e.stopPropagation()
      select(selected()-Math.sign(e.deltaY))
    }
    dial.sync=()=>{
      const i=selected(),rad=angle(i)*Math.PI/180
      slider.value=i
      slider.setAttribute('aria-valuetext',buttons[i].textContent)
      stops.forEach((label,j)=>label.ariaPressed=String(j===i))
      paintFocusDial(dial.querySelector('canvas'),true,Math.cos(rad),Math.sin(rad))
    }
    dial.sync()
  }
  function fader(field){
    field.classList.add('aoFader')
    if(field.dataset.track==='x')return
    const ticks=field.dataset.track?['0','25','50','75','100']:field.dataset.field==='limit'?['1','25','50','75','100']:['−100','−50','0','50','100']
    field.insertAdjacentHTML('beforeend','<div class="aoScale" aria-hidden="true">'+ticks.map(v=>'<span>'+v+'</span>').join('')+'</div>')
  }
  // Both rails use the same grip and scale. The owner supplies the values
  // for the tick marks and retains its own input-to-value conversion.
  function mountRail(field,vertical){
    const rail=field.querySelector('input[type=range]')
    rail.className='motionRail'
    const scale=document.createElement('div')
    scale.className=vertical?'railScale':'aoScale'
    scale.ariaHidden='true'
    if(vertical){
      rail.setAttribute('aria-orientation','vertical')
      wrap(rail,'speedTravel').append(scale)
    }else field.append(scale)
    return stops=>scale.replaceChildren(...stops.map(n=>{
      const mark=document.createElement('span')
      mark.textContent=Math.abs(n)>=1000?n/1000+'k':n
      return mark
    }))
  }
  function verticalFader(field,stops){
    mountRail(field,true)(stops)
  }
  // The LCD keeps the full range even when the offset plot is zoomed in.
  function motionFader(field,change){
    const speed=field.dataset.field==='speed'
    const source=field.querySelector('input[type=number]')
    const rail=field.querySelector('input[type=range]')
    field.classList.add('motionField')
    const markScale=mountRail(field,speed)
    // Give the low-speed end more physical travel, with a labelled stop
    // at every change in sensitivity. Offsets use the live plot bounds.
    let stops
    function setScale(cap){
      stops=speed?[+source.min,1000,3000,10000,+source.max]:[-cap,-cap/2,0,cap/2,cap]
      rail.min=0
      rail.max=speed?4000:cap*2
      markScale(stops)
    }
    rail.oninput=e=>{
      e.stopPropagation()
      const t=4*rail.valueAsNumber/rail.max,i=Math.min(3,Math.floor(t))
      source.value=Math.round(stops[i]+(t-i)*(stops[i+1]-stops[i]))
      change(source)
    }
    rail.sync=cap=>{
      if(!stops||(!speed&&stops[4]!==cap))setScale(cap)
      const n=source.valueAsNumber,i=stops.findIndex(stop=>n<=stop)
      const t=i>0?i-1+(n-stops[i-1])/(stops[i]-stops[i-1]):0
      rail.value=t*rail.max/4
      rail.ariaValueText=n+(speed?' count/s':' count')
    }
  }
  function mount(panel,type,mode,change){
    panel.dataset.mode=mode
    panel.dataset.output=type
    if(mode==='raw')return
    const fields=panel.querySelectorAll('.poseParam')
    const row=fields.length&&!panel.querySelector('.aoAdjust')?wrap(fields[0],'aoAdjust'):null
    for(const f of fields){
      row?.append(f)
      const k=f.dataset.field
      if(type==='stick'&&k!=='full')fader(f)
      else if(type==='mouse'&&mode!=='angle')motionFader(f,change)
      else if(mode==='angle'&&k!=='counts'){
        f.classList.add('aoRotary')
        mountFocusDial(f,change,true)
      }
      else drum(f,change)
      // Keep the complete axis + parameter name on the inputs and step buttons.
      if(type==='stick'&&f.dataset.track)f.querySelector('span').textContent=f.dataset.track.toUpperCase()
    }
    const list=panel.querySelector('.aoSpaces')
    if(list)selector(list)
    const tools=panel.querySelector('.aoTools')
    if(tools)tools.append(tools.querySelector('[data-ao=linear]'))
    panel.querySelectorAll('.aoFlags button').forEach(switchCap)
    for(const key of panel.querySelectorAll('.aoPresets button')){
      const i='↑→↓←'.indexOf(key.textContent)
      if(i<0)continue
      key.setAttribute('aria-label','向'+'上右下左'[i])
      key.innerHTML='<svg aria-hidden="true" width="18" height="18" viewBox="0 0 18 18" style="transform:rotate('+i*90+'deg)"><path fill="currentColor" d="M7 1h4v2h2v2h2v2h2v2h-6v8H7V9H1V7h2V5h2V3h2z"/></svg>'
    }
  }
  return {mount,verticalFader,selector,syncSpace:panel=>panel.querySelector('.aoSelector').sync()}
})()
