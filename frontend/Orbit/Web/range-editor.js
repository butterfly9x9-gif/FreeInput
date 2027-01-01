// A hold band extends a slot's lifetime. It never moves its initial boundaries.
// Each instrument supplies its own list of selected slots and commit callback.
const rangeEditor=(()=>{
  const pair=s=>s.range||[s.lo,s.hi]
  const step=x=>Math.round(x*10)/10
  function contain(s){
    if(!s.holdBand)return
    const [a,b]=pair(s)
    s.holdBand=[Math.min(a,s.holdBand[0]),Math.max(b,s.holdBand[1])]
  }
  // Entry contains the active travel. Hold may only extend it. The plot,
  // numeric fields and both rails use the same constraints, including signed axes.
  function setEdge(s,key,x,[min,max]=[0,100]){
    const [a,b]=pair(s)
    const limit=(lo,hi)=>step(Math.max(lo,Math.min(hi,x)))
    if(key==='holdLo')s.holdBand=[limit(min,a),s.holdBand[1]]
    else if(key==='holdHi')s.holdBand=[s.holdBand[0],limit(b,max)]
    else{
      const v=key==='lo'?limit(min,b-1):limit(a+1,max)
      if(s.range)s.range[key==='lo'?0:1]=v
      else s[key]=v
      contain(s)
    }
  }
  // A hollow pixel grip marks the dashed limit. If two endpoints coincide,
  // move the hit target aside, keeping the true endpoint on the contour.
  function holdGrip([x,y],key,attrs,offset=[0,0]){
    const [dx,dy]=offset
    return '<g class="holdGrip" '+attrs+' data-dx="'+dx+'" data-dy="'+dy+'" transform="translate('+x+' '+y+')">'+
      '<title>'+(key==='holdLo'?'维持起点':'维持终点')+'</title>'+
      (dx||dy?'<path d="M0 0L'+dx+' '+dy+'" stroke="var(--memory)" stroke-width="1.5" pointer-events="none"/>':'')+
      '<g transform="translate('+dx+' '+dy+')" stroke="none"><rect x="-11" y="-11" width="22" height="22" fill="transparent"/>'+
      '<path fill="var(--fi-display)" d="M-8 -5H-5V-8H5V-5H8V5H5V8H-5V5H-8Z"/>'+
      '<path fill="var(--memory)" fill-rule="evenodd" d="M-6 -3H-3V-6H3V-3H6V3H3V6H-3V3H-6ZM-3 -3V3H3V-3Z"/></g></g>'
  }
  function rail(hold,ticks){
    const field='<div class="bandEndpoint"><span></span><label><input type="number" step="0.1">%</label></div>'
    const grip='<div class="grip47" role="slider" tabindex="0">'+
      '<svg aria-hidden="true" viewBox="-25 -18 32 39">'+rangeGripArt+'</svg></div>'
    return '<div class="travelScale '+(hold?'extraBand':'entryBand')+'"'+(hold?' hidden':'')+'>'+
      '<div class="bandNumbers'+(hold?'':' bandFields')+'">'+field+field+'</div>'+
      '<div class="range49"><div class="faderTrack"><i></i></div>'+grip+grip+'</div>'+
      (ticks?'<div class="scaleTicks" aria-hidden="true"><span>0</span><span>25</span><span>50</span><span>75</span><span>100</span></div>':'')+'</div>'
  }
  function panel({ticks=false,caption='行程'}={}){
    return '<div class="rangeBands" data-caption="'+caption+'">'+
      '<div class="rangeSwitch"><button type="button" class="outputSwitch" role="switch" aria-checked="false">'+
      '<i></i>动态范围</button></div>'+rail(false,ticks)+rail(true,ticks)+'</div>'
  }
  function hint(slots,min,max){
    const first=slots[0],[a,b]=pair(first),[c,d]=first.holdBand
    if(slots.some(s=>pair(s)[0]!==a||pair(s)[1]!==b||s.holdBand[0]!==c||s.holdBand[1]!==d))
      return '各方向的范围不同。进入实线范围生效，离开虚线范围停止。'
    if(a===min&&b===max)return '当前覆盖全程。先缩小上排范围，再调下排的停止位置。'
    if(b===max&&a>0&&c>=0)return '达到 '+a+'% 时生效，'+(c?'低于 '+c+'% 时':'回中时')+'停止。'
    if(a===min&&b<0&&d<=0)return '降到 '+b+'% 时生效，'+(d?'高于 '+d+'% 时':'回中时')+'停止。'
    return '进入 '+a+'% 至 '+b+'% 生效，离开 '+c+'% 至 '+d+'% 停止。'
  }
  function mount(root,items,{preview,commit,domain=[0,100],shiftStep=5,slide=true}){
    const [min,max]=domain
    const bounds=(slots,hold)=>[0,1].map(i=>(i?Math.max:Math.min)(...slots.map(s=>(hold?s.holdBand:pair(s))[i])))
    const keyFor=(i,hold)=>hold?(i?'holdHi':'holdLo'):(i?'hi':'lo')
    const update=()=>{preview();commit()}
    // Pointer capture belongs to the stationary scale. A native save can
    // refresh the whole inspector, so only commit after the last preview.
    let drag
    function finish(e){
      if(!drag||e?.pointerId!=null&&e.pointerId!==drag.id)return
      const {scale,id,dirty}=drag
      drag=null
      window.removeEventListener('blur',finish)
      if(scale.hasPointerCapture(id))scale.releasePointerCapture(id)
      if(dirty)commit()
    }
    function connectScale(scale,hold,select){
      scale.onpointerdown=e=>{
        if(e.button!==0||!e.isPrimary||drag)return
        const grip=e.target.closest('[data-edge]')
        const band=slide&&!hold&&e.target.closest('.faderTrack i,.bandRegion')
        if(select&&!grip&&!band)return
        e.preventDefault()
        document.activeElement?.blur()
        select?.()
        const slots=items()
        const {left,width}=scale.getBoundingClientRect()
        const at=x=>min+(max-min)*(x-left)/width
        const x=at(e.clientX)
        const isHold=hold||grip?.dataset.edge.startsWith('hold')
        const [lo,hi]=bounds(slots,isHold)
        const key=grip?.dataset.edge||keyFor(x>(lo+hi)/2,hold)
        const origin=key==='lo'||key==='holdLo'?lo:hi
        const initial=slots.map(s=>({start:pair(s).slice(),hold:s.holdBand}))
        let last=band?0:grip?origin:null
        function move(clientX){
          const v=at(clientX)
          const value=step(band?Math.max(min-lo,Math.min(max-hi,v-x)):grip?origin+v-x:v)
          if(value===last)return
          last=value
          let changed=false
          for(let i=0;i<slots.length;i++){
            const s=slots[i],{start,hold}=initial[i]
            if(hold&&!isHold)s.holdBand=hold
            if(band){
              const a=step(start[0]+value),b=step(start[1]+value)
              if(s.range)s.range=[a,b]
              else {s.lo=a;s.hi=b}
              contain(s)
            }else setEdge(s,key,value,domain)
            const [a,b]=pair(s)
            changed||=a!==start[0]||b!==start[1]||s.holdBand?.[0]!==hold?.[0]||s.holdBand?.[1]!==hold?.[1]
          }
          if(changed||drag.dirty)preview()
          drag.dirty=changed
        }
        drag={scale,id:e.pointerId,dirty:false,move}
        scale.setPointerCapture(e.pointerId)
        window.addEventListener('blur',finish)
        if(!grip&&!band)drag.move(e.clientX)
      }
      scale.onpointermove=e=>{
        if(drag?.scale===scale&&drag.id===e.pointerId)drag.move(e.clientX)
      }
      scale.onpointerup=scale.onpointercancel=scale.onlostpointercapture=e=>{
        if(drag?.scale===scale)finish(e)
      }
    }
    const pct=x=>100*(x-min)/(max-min)+'%'
    const toggle=root.querySelector('.rangeSwitch button')
    const caption=root.querySelector('.rangeBands').dataset.caption
    function connect(node,hold){
      const track=node.querySelector('.range49')
      const names=node.querySelectorAll('.bandEndpoint span')
      const fields=[...node.querySelectorAll('input')],handles=[...track.querySelectorAll('.grip47')]
      const read=s=>hold?s.holdBand:pair(s)
      function paint(slots,dynamic){
        node.hidden=hold&&!dynamic
        if(node.hidden)return
        const prefix=hold?'维持':dynamic?'激活':caption
        for(const i of [0,1]){
          const name=prefix+(i?'终点':'起点')
          if(names[i].textContent!==name){
            names[i].textContent=name
            fields[i].setAttribute('aria-label',name)
            handles[i].setAttribute('aria-label',name+'推子')
          }
          const values=slots.map(s=>read(s)[i])
          const value=(i?Math.max:Math.min)(...values)
          const bounds=slots.map(s=>pair(s)[hold?i:1-i])
          const lo=i?(hold?Math.max(...bounds):Math.max(...bounds)+1):min
          const hi=i?max:(hold?Math.min(...bounds):Math.min(...bounds)-1)
          const el=fields[i],knob=handles[i]
          el.min=lo;el.max=hi
          el.placeholder='不同'
          if(document.activeElement!==el)el.value=values.every(v=>v===value)?value:''
          knob.setAttribute('aria-valuenow',value)
          knob.setAttribute('aria-valuetext',value+'%')
          knob.setAttribute('aria-valuemin',lo)
          knob.setAttribute('aria-valuemax',hi)
          track.style.setProperty(i?'--end':'--start',pct(value))
        }
      }
      function change(index,x){
        if(!Number.isFinite(x))return sync()
        for(const s of items())setEdge(s,keyFor(index,hold),x,domain)
        update()
      }
      fields.forEach((el,i)=>{
        el.onchange=e=>{e.stopPropagation();change(i,el.valueAsNumber);el.blur();sync()}
        el.onkeydown=e=>{if(e.key==='Enter')el.blur()}
        handles[i].dataset.edge=keyFor(i,hold)
        handles[i].onkeydown=e=>{
          const delta={ArrowLeft:-1,ArrowDown:-1,ArrowRight:1,ArrowUp:1}[e.key]
          if(!delta&&e.key!=='Home'&&e.key!=='End')return
          e.preventDefault();e.stopPropagation()
          change(i,e.key==='Home'?min:e.key==='End'?max:read(items()[0])[i]+delta*(e.shiftKey?(hold ? .1 : shiftStep):1))
        }
      })
      connectScale(track,hold)
      return paint
    }
    const entry=connect(root.querySelector('.entryBand'),false)
    const hold=connect(root.querySelector('.extraBand'),true)
    function sync(){
      const slots=items()
      if(!slots.length)return
      const on=slots.every(s=>s.holdBand)
      toggle.setAttribute('aria-checked',String(on))
      root.classList.toggle('dynamicOn',on)
      entry(slots,on);hold(slots,on)
      toggle.title=on?hint(slots,min,max):'为同一段行程分别设置何时生效、何时停止。'
      return on?toggle.title:''
    }
    toggle.onclick=e=>{
      e.stopPropagation()
      const active=toggle.getAttribute('aria-checked')==='true'
      for(const s of items()){
        if(active)delete s.holdBand
        else if(!s.holdBand){
          const [a,b]=pair(s)
          s.holdBand=[Math.max(min,step(a-10)),Math.min(max,step(b+10))]
        }
      }
      update()
    }
    return {sync,finish,connectLane:(scale,select)=>connectScale(scale,false,select)}
  }
  return {panel,mount,contain,setEdge,holdGrip}
})()
