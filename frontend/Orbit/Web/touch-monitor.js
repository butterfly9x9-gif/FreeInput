// A raw contact and a mapped position use the same meter. Only the fill is
// clamped to the track. A coordinate outside a region may exceed 100%.
function touchCoordinateRows(){
  return '<div class="tpCoordinates">'+['X','Y'].map(axis=>
    '<div class="tpCoordRow"><b>'+axis+'</b><i></i><output>—</output></div>').join('')+'</div>'
}
function updateTouchCoordinates(rows,x,y){
  const values=[x,y]
  for(let i=0;i<2;i++){
    const line=rows.children[i],value=values[i]
    const text=value==null?'—':Math.round(value)+'%'
    if(line.lastElementChild.textContent===text)continue
    line.lastElementChild.textContent=text
    line.style.setProperty('--level',value==null?'0%':Math.max(0,Math.min(100,value))+'%')
  }
}

// Keep a finger's display number when a report reorders the contacts.
// The monitor consumes device coordinates before any region calibration.
function touchMonitor(placeholderRows=2){
  // Placeholders are just the empty view. More fingers allocate their own rows.
  const slots=[]
  let signals=null
  function mount(rail){
    rail.setAttribute('aria-label','最近 3 秒的触摸与按压')
    signals=touchSignals(rail)
  }
  function reset(){
    slots.length=placeholderRows
    slots.fill(null)
    signals?.reset()
  }
  reset()
  function sample(points){
    const ids=new Set(points.map(p=>p[2]))
    for(let i=0;i<slots.length;i++)if(slots[i]&&!ids.has(slots[i].id))slots[i]=null
    for(const [x,y,id] of points){
      let finger=slots.find(p=>p?.id===id)
      if(!finger){
        const index=slots.indexOf(null)
        finger={id,path:[]}
        slots[index<0?slots.length:index]=finger
      }
      if(finger.x!==x||finger.y!==y){
        finger.path.push([x,y])
        if(finger.path.length>56)finger.path.shift()
      }
      finger.x=x;finger.y=y
    }
  }
  const number=i=>String(i+1).padStart(2,'0')
  function meters(root){
    if(root.childElementCount!==slots.length){
      root.innerHTML=slots.map((_,i)=>'<section class="tpContact"><div class="tpLine"><b>触点 '+number(i)+'</b><span></span></div>'+
        touchCoordinateRows()+'</section>').join('')
    }
    slots.forEach((p,i)=>{
      const row=root.children[i]
      row.classList.toggle('tracking',!!p)
      const status=row.firstElementChild.lastElementChild
      const text=p?'接触中':'未接触'
      if(status.textContent!==text)status.textContent=text
      updateTouchCoordinates(row.lastElementChild,p?.x,p?.y)
    })
  }
  function draw(root,px,py,down){
    if(root){
      meters(root)
      signals.update(slots.some(Boolean),down)
    }
    let art=''
    slots.forEach((p,i)=>{
      if(!p)return
      const x=px(p.x),y=py(p.y)
      const beside=q=>q>50?-1:1
      const dx=beside(p.x)*24,dy=beside(p.y)*22
      const path=p.path.map(([u,v])=>px(u)+','+py(v)).join(' ')
      art+='<g class="tpContactMark"><polyline class="tpTrace" points="'+path+'"/>'+
        '<path class="tpGuide" d="M'+px(0)+' '+y+'H'+px(100)+'M'+x+' '+py(0)+'V'+py(100)+'"/>'+
        '<circle class="tpFinger" cx="'+x+'" cy="'+y+'" r="'+(down?12:9)+'"/>'+
        '<g transform="translate('+(x+dx)+' '+(y+dy)+')"><rect x="-14" y="-11" width="28" height="22"/>'+
        '<text text-anchor="middle" y="5">'+number(i)+'</text></g></g>'
    })
    return art
  }
  return {mount,sample,draw,reset}
}

// Record edges only. A stationary contact and a mechanical click are independent.
function touchSignals(rail){
  const channels=[
    {name:'手指接触',status:'tpTouchState',off:'未接触',on:'接触中'},
    {name:'实体按压',status:'tpPressState',off:'未按下',on:'已按下'}
  ]
  rail.innerHTML=channels.map(({name,status})=>
    '<div class="tpSignal"><b>'+name+'</b><svg viewBox="0 0 420 32" preserveAspectRatio="none" aria-hidden="true">'+
    '<path/></svg><span class="'+status+'"></span></div>').join('')
  const paths=rail.querySelectorAll('path'),lights=rail.querySelectorAll('.tpSignal span')
  const windowMs=3000
  const edges=[]
  let frame
  function reset(){
    cancelAnimationFrame(frame);frame=null
    edges.length=0
    edges.push({at:0,value:[false,false]})
    lights.forEach((light,i)=>{
      light.textContent=channels[i].off
      light.classList.remove('down')
      paths[i].setAttribute('d','M0 26H420')
    })
  }
  reset()
  function trace(){
    const start=performance.now()-windowMs
    while(edges.length>1&&edges[1].at<=start)edges.shift()
    paths.forEach((path,i)=>{
      const level=edge=>edge.value[i]?6:26
      let d='M0 '+level(edges[0])
      for(let j=1;j<edges.length;j++){
        if(level(edges[j])!==level(edges[j-1]))
          d+='H'+Math.round((edges[j].at-start)*420/windowMs)+'V'+level(edges[j])
      }
      path.setAttribute('d',d+'H420')
    })
    frame=edges.length>1?requestAnimationFrame(trace):null
  }
  function update(contact,press){
    const value=[contact,!!press],prev=edges.at(-1).value
    if(value.every((v,i)=>v===prev[i]))return
    edges.push({at:performance.now(),value})
    lights.forEach((light,i)=>{
      light.textContent=value[i]?channels[i].on:channels[i].off
      light.classList.toggle('down',value[i])
    })
    if(frame==null)trace()
  }
  return {update,reset}
}
