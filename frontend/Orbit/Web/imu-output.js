// A shared camera for the output scope. Camera changes and test vectors never
// enter the binding. The plot uses the same reversal switches as the rack.
function createImuScope(plot,panel,paint){
  const canvas=document.createElement('canvas')
  canvas.width=630;canvas.height=360
  canvas.setAttribute('aria-hidden','true')
  const ctx=canvas.getContext('2d')
  const viewport=document.createElement('div')
  viewport.className='imuViewport'
  plot.before(viewport)
  viewport.append(canvas,plot)
  const motion=stickMotion(plot,{underlay:canvas,clipWidth:406,durationMs:scopeMotion.shape})
  plot.onclick=e=>{
    if(e.button!==0)return
    const which=e.target.closest('[data-axis]')?.dataset.axis
    if(which)panel.querySelector('[data-ao="reverse'+which+'"]').click()
  }
  const ink='#fffdf7',pink='#ff719a'
  const {referenceAxes44,arrow44}=createMotionArt((c,pts,color,width=1,dash=[])=>{
    c.beginPath()
    pts.forEach(([x,y],i)=>i?c.lineTo(x,y):c.moveTo(x,y))
    if(!dash.length&&width>=1.2){
      c.fillStyle=color
      scopeArt.raster(pts,(x,y)=>c.fillRect(x-1,y-1,2,2))
    }else{
      c.setLineDash(dash);c.strokeStyle=color;c.lineWidth=width;c.stroke();c.setLineDash([])
    }
  },()=>'#1c1b28')
  let mode,origin,right,up
  const view={}
  function reset(){
    const raw=mode==='raw'
    Object.assign(view,{yaw:raw ? -.65 : -.24,elevation:raw ? .45 : .46,zoom:1})
  }
  const dot=(a,b)=>a.reduce((v,k,i)=>v+k*b[i],0)
  const scaled=(v,k)=>v.map(n=>n*k)
  const point=v=>[origin[0]+dot(right,v),origin[1]-dot(up,v)]
  function vector(v,color,limit){
    const end=point(scaled(v,1/Math.max(limit,Math.hypot(...v))))
    arrow44(ctx,origin,end,color,3)
    ctx.fillStyle=color
    ctx.fillRect(Math.round(end[0])-4,Math.round(end[1])-4,9,9)
    return end
  }
  function begin(next){
    if(mode!==next){mode=next;reset()}
    ctx.clearRect(0,0,630,360)
    canvas.hidden=mode==='local'
    if(canvas.hidden)return
    const raw=mode==='raw',radius=140*view.zoom
    origin=[raw?315:202,180]
    const c=Math.cos(view.yaw),s=Math.sin(view.yaw),m=Math.cos(view.elevation),n=Math.sin(view.elevation)
    const basis=v=>scaled(raw?v:[v[1],v[0],-v[2]],radius)
    right=basis([c,0,s]);up=basis([s*n,m,-c*n])
    ctx.save();ctx.beginPath();ctx.rect(0,0,raw?630:406,360);ctx.clip()
    referenceAxes44(ctx,point)
    ctx.restore()
  }
  function rawData(values){
    begin('raw')
    const ends=[vector(values.slice(3),pink,1.25),vector(scaled(values.slice(0,3),1/180),ink,1)]
    panel.querySelectorAll('.imuMeter').forEach((row,i)=>{
      const input=row.querySelector('input')
      const v=values[i],amount=Math.abs(v)/input.max*50
      input.value=v
      input.style.setProperty('--from',(v<0?50-amount:50)+'%')
      input.style.setProperty('--to',(v<0?50:50+amount)+'%')
      row.querySelector('output').textContent=(v>=0?'+':'')+v.toFixed(i<3?1:2)+(i<3?' °/s':' g')
    })
    return ends.map(([x,y],i)=>'<circle data-point="'+(i?'omega':'acceleration')+'" cx="'+x+'" cy="'+y+'" r="14" fill="transparent"/>').join('')
  }
  function meters(values){
    const host=panel.querySelector('.aoMonitor')
    for(let i=0;i<6;i++){
      const name=i<3?'角速度':'加速度',axis='XYZ'[i%3],max=i<3?2000:4
      if(i%3===0)host.insertAdjacentHTML('beforeend','<h4>'+name+'<small>±'+max+(i<3?' °/s':' g')+'</small></h4>')
      host.insertAdjacentHTML('beforeend','<label class="imuMeter"><b>'+axis+'</b><input type="range" min="-'+max+'" max="'+max+'" step="0.01" aria-label="模拟'+name+axis+'"><output></output></label>')
      host.lastElementChild.querySelector('input').oninput=e=>{
        e.stopPropagation();values[i]=e.target.valueAsNumber;paint()
      }
    }
  }
  // Keep both halves clickable. Leave the origin clear where the axes cross.
  function axis(letter,reversed,[dx,dy],caption){
    const length=Math.hypot(dx,dy),gap=Math.min(12,length)
    const angle=Math.atan2(dy,dx)*180/Math.PI+(reversed?180:0)
    const name=letter==='H'?'水平':'垂直'
    return `<g data-axis="${letter}" class="imuAxis${reversed?' inverted':''}" aria-description="点击反转${name}方向">
      <g transform="translate(202 180) rotate(${angle})">
        <path class="imuAxisHit" d="M${-length} 0H${-gap}M${gap} 0H${length}"/>
        <path class="imuAxisLine" d="M${-length} 0H${length}"/>
        <path transform="translate(${length} 0)" d="M-8 -5L1 0L-8 5Z"/>
      </g>${caption}</g>`
  }
  function spatial(a,w,pitch,label){
    begin('spatial')
    const rad=pitch*Math.PI/180
    const h=[0,Math.cos(rad),-Math.sin(rad)],v=[1,0,0]
    ctx.save();ctx.beginPath();ctx.rect(0,0,406,360);ctx.clip()
    const plane=t=>point(h.map((x,i)=>x*Math.cos(t)+v[i]*Math.sin(t)))
    ctx.beginPath()
    for(let i=0;i<=96;i++)ctx.lineTo(...plane(i*Math.PI/48))
    ctx.fillStyle='#ff719a12';ctx.fill()
    ctx.strokeStyle='#ff719a88';ctx.stroke()
    let art=''
    for(const [unit,polarity,letter] of [[h,a.reverseH,'H'],[v,a.reverseV,'V']]){
      const d=[dot(unit,right),-dot(unit,up)]
      const sign=polarity?-1:1
      const title=point(scaled(unit,sign*1.06))
      // Separate the plane labels from the sphere's XYZ glyphs.
      const offset=letter==='H'?1:-1
      const len=Math.max(1,Math.hypot(...d))
      title[0]-=d[1]/len*offset*17
      title[1]+=d[0]/len*offset*17
      art+=axis(letter,polarity,d,label(Math.max(12,Math.min(392,title[0])),Math.max(16,Math.min(350,title[1]+5)),letter))
    }
    vector(w,ink,180)
    ctx.restore()
    return '<g class="imuPlane" clip-path="url(#imuBounds)"><clipPath id="imuBounds"><rect width="406" height="360"/></clipPath>'+art+'</g>'
  }
  function simulate(values,key,x,y){
    const omega=key==='omega',from=omega?0:3
    const scale=omega?180:1.25
    for(let i=0;i<3;i++){
      const value=((x-origin[0])*right[i]+(origin[1]-y)*up[i])/dot(right,right)
      values[from+i]=Math.round(scale*Math.max(-1,Math.min(1,value))*100)/100
    }
  }
  plot.oncontextmenu=e=>e.preventDefault()
  plot.onwheel=e=>{
    if(mode==='local')return
    motion.stop()
    e.preventDefault();e.stopPropagation()
    view.zoom=Math.max(.55,Math.min(1.85,view.zoom*Math.exp(-Math.sign(e.deltaY)*.1)))
    paint()
  }
  function rotate(start,x,y){
    view.yaw=start.yaw+(x-start.x)*.009
    view.elevation=Math.max(-1.48,Math.min(1.48,start.elevation+(y-start.y)*.009))
  }
  function keydown(e){
    if(e.key!=='0'||e.repeat||e.target.closest('input,textarea,[contenteditable=true]')||mode==='local')return
    motion.stop();reset();paint()
  }
  window.addEventListener('keydown',keydown)
  return {meters,rawData,spatial,axis,local:()=>begin('local'),simulate,rotate,
    transition:motion.change,stop:motion.stop,camera:(x,y)=>({...view,x,y}),
    dispose(){motion.stop();window.removeEventListener('keydown',keydown)}}
}
