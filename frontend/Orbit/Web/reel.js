// The cursor is measured in detents and stays continuous across the last / first seam.
const reel={position:0,goal:0,velocity:0,frame:0,stamp:0,drag:null}
const reduceWheel=matchMedia('(prefers-reduced-motion: reduce)')
function around(x,n){return x-n*Math.floor(x/n+.5)}
const tau=2*Math.PI
// Stretch the arc around the selected name. Drag uses the inverse projection.
function projectAngle(a){return a+.14*Math.sin(a)}
function unproject(x,y){
  const angle=Math.atan2(x,-y)
  let t=angle
  for(let i=0;i<3;i++)t-=(projectAngle(t)-angle)/(1+.14*Math.cos(t))
  return t
}
// The side arc uses a fixed pitch regardless of library size. Both sides share
// the same radius and mirror their angular coordinates around the active label.
const sideArc=(()=>{
  // In the original 180px button, 19px inset + half an 86px two-character face
  // place the visual centre 28px beyond the 486px transform radius.
  const baseRadius=486+28
  const design={
    angle:Math.PI/18, tilt:.86, gap:21, halfFace:43,
    major:[16,3.5], selected:[28,5], minor:[7,1.9], subdivisions:4,
    scale:[1,.8,.665,.55,.47], opacity:[1,.91,.60,.265,0],
    weight:[900,700,500,400,400], ticks:[1,.86,.62,.30,0]
  }
  const measure=document.createElement('canvas').getContext('2d')
  const ns='http://www.w3.org/2000/svg'
  const ink='#191820'
  const lerp=(a,b,t)=>a+(b-a)*t
  function smooth(t){
    t=Math.min(1,Math.max(0,t))
    return t*t*(3-2*t)
  }
  function curve(values,d){
    const i=Math.min(values.length-2,Math.floor(d))
    return lerp(values[i],values[i+1],smooth(d-i))
  }
  function createTrack(){
    const track=document.createElementNS(ns,'svg')
    track.setAttribute('viewBox','-630 -630 1260 1260')
    track.classList.add('side-marks')
    track.setAttribute('aria-hidden','true')
    return track
  }
  function fontSize(text){
    measure.font='900 33px "Microsoft YaHei"'
    const natural=measure.measureText(text).width
    return natural<=166?33:Math.max(16,Math.floor(33*163/natural))
  }
  function paint(){
    const {position,labels,count,track}=reel
    const sign=mode==='in'?1:-1
    const radius=baseRadius, step=design.angle
    function polar(a,r){return [-sign*r*Math.cos(a),r*Math.sin(a)]}
    const {halfFace,major,minor,selected,subdivisions}=design
    const gapRadius=radius+halfFace+design.gap
    let used=0
    function bar(a,r,len,width,alpha){
      if(alpha<=0)return
      let line=track.children[used++]
      if(!line){
        line=document.createElementNS(ns,'line')
        line.setAttribute('stroke-linecap','butt')
        track.append(line)
      }
      const [x1,y1]=polar(a,r),[x2,y2]=polar(a,r-len)
      for(const [attr,val] of Object.entries({x1,y1,x2,y2,stroke:ink,'stroke-width':width,opacity:alpha}))line.setAttribute(attr,val)
    }
    // A pair can slide between its two stops without wrapping. For a short
    // even list the wrap must fall between labels, never on a resting label.
    const finite=count<=2
    const center=count<8&&count%2===0 ? .5 : 0
    const visible=[]
    for(const [i,b] of labels.entries()){
      const offset=finite?position-i:center-around(i-position+center,count)
      const d=Math.abs(offset)
      const seam=finite?1:smooth((count/2-Math.abs(offset-center))/.35)
      const alpha=curve(design.opacity,d)*seam*smooth((3.52-d)/.52)
      b.inert=alpha<.07
      b.style.opacity=alpha
      if(!alpha)continue
      const lit=smooth(1-d)
      b.style.fontWeight=Math.round(curve(design.weight,d))
      b.style.setProperty('--lit',lit)
      visible.push({offset,d,b,lit,seam})
    }
    for(const {offset,d,b,lit,seam} of visible){
      const a=offset*step,scale=curve(design.scale,d)
      const width=b.firstChild.offsetWidth*scale
      const r=radius+halfFace-width/2-14*(1-scale)
      const [x,y]=polar(a,r)
      b.style.transform='translate('+x+'px,'+y+'px) translate(-50%,-50%) rotate('+(-sign*a*design.tilt)+'rad) scale('+scale+')'
      const opacity=curve(design.ticks,d)*seam*smooth((322-Math.abs(Math.sin(a)*(gapRadius+major[0])))/22)
      const length=lerp(major[0],selected[0],lit)
      const thick=lerp(major[1],selected[1],lit)
      bar(a,gapRadius+length,length,thick,opacity)
    }
    // The minor divisions move with the detents, including across the wrap.
    const extent=count<8?Math.max(0,...visible.map(item=>item.offset)):3.65
    const start=count<8?Math.min(0,...visible.map(item=>item.offset)):-3.65
    for(let j=-16;j<=16;j++){
      if(j%subdivisions===0)continue
      const offset=position-Math.round(position)+j/subdivisions
      const d=Math.abs(offset)
      if(offset>=extent||offset<=start)continue
      const a=offset*step
      const fade=smooth((320-Math.abs(Math.sin(a)*(gapRadius+major[0])))/28)
      const opacity=.48*curve(design.ticks,d)*fade*smooth(Math.min(extent-offset,offset-start)/.25)
      bar(a,gapRadius+major[0],minor[0],minor[1],opacity)
    }
    while(track.children.length>used)track.lastChild.remove()
  }
  return {createTrack,fontSize,paint}
})()

function drawMarks(){
  const {ctx,position,slots,divisions}=reel
  const total=slots*divisions
  ctx.clearRect(0,0,1260,1260)
  ctx.fillStyle='#191820'
  // One solid mark per tick, with the outer ends on a common radius.
  ctx.save()
  for(let i=0;i<total;i++){
    const offset=around(i/divisions-position,slots)
    const angle=offset*tau/slots
    const a=projectAngle(angle)
    const near=(1+Math.cos(angle))/2
    const peak=Math.exp(-((offset/.76)**2))
    const major=i%divisions===0
    const radius=624
    const length=major?22+9*near+12*peak:9+4*near
    const width=major?10:5
    ctx.globalAlpha=major? .40+.58*near : .16+.29*near
    const c=Math.cos(a),s=Math.sin(a)
    ctx.setTransform(c,s,-s,c,630,630)
    ctx.fillRect(-width/2,-radius,width,length)
  }
  ctx.restore()
}
function drawWheel(){
  const items=actionsView.list(),count=items.length,full=mode==='both',position=items.indexOf(current)
  const labels=$('#actions'),ticks=$('#ticks')
  const slots=full?Math.min(count,13):36
  const reset=reel.mode!==mode||reel.count!==count
  if(reset){
    cancelAnimationFrame(reel.frame)
    Object.assign(reel,{mode,count,position,goal:position,velocity:0,frame:0,drag:null,slots})
    const track=full?document.createElement('canvas'):sideArc.createTrack()
    ticks.replaceChildren(track)
    reel.track=track
    if(full){
      track.width=track.height=1260
      reel.ctx=track.getContext('2d')
      reel.divisions=Math.max(4,Math.round(48/slots))
    }else reel.ctx=null
    if(labels.children.length!==count){
      labels.innerHTML=items.map(i=>'<button data-action="'+i+'"><span></span></button>').join('')
    }
    reel.labels=[...labels.children]
  }
  reel.labels.forEach((b,j)=>{
    const i=items[j],name=actionsView.title(i)
    b.dataset.action=i
    if(reset||b.firstChild.textContent!==name){
      b.firstChild.textContent=actionsView.primary(i)
      if(actionsView.alias(i)){
        const small=document.createElement('small')
        small.textContent='（'+actionsView.alias(i)+'）'
        b.firstChild.append(small)
      }
      const size=full?Math.min(33,Math.max(16,Math.floor(100/Math.min(7,Array.from(name).length)))):sideArc.fontSize(name)
      b.style.fontSize=size+'px'
    }
    b.title=current===i?'点击改名或删除':name
    b.ariaPressed=i===current
  })
  if(full)paintReel()
  reel.goal=!full&&count<=2?position:reel.goal+around(position-reel.goal,count)
  if(reduceWheel.matches){reel.position=reel.goal;reel.velocity=0}
  paintWheel()
  if(!reel.drag&&reel.position!==reel.goal)settleWheel()
}
function paintWheel(){
  if(mode!=='both')return sideArc.paint()
  const {position,labels,count,slots}=reel
  const step=360/slots
  drawMarks()
  for(const [i,b] of labels.entries()){
    const d=around(i-position,count),distance=Math.abs(d)
    if(distance>=6.5){b.inert=true;b.style.opacity=0;continue}
    b.inert=false
    const angle=d*step
    const near=(1+Math.cos(angle*Math.PI/180))/2
    const peak=Math.exp(-((distance/.72)**2))
    const size=.59+.21*near+.22*peak+.30*peak**3
    const fade=count>13?Math.min(1,(6.5-distance)*2):1
    b.style.opacity=fade*(.52+.35*near+.13*peak)
    b.style.setProperty('--lit',Math.max(0,1-distance*1.55))
    const a=projectAngle(angle*Math.PI/180)
    const x=265*Math.sin(a),y=-265*Math.cos(a)
    b.style.transform='translate('+x+'px,'+y+'px) scale('+size+')'
    b.style.fontWeight=distance<.65?'900':near>.55?'700':'500'
  }
}
function settleWheel(){
  if(reel.frame)return
  reel.stamp=performance.now()
  function tick(now){
    reel.frame=0
    if(mode!==reel.mode||reel.drag)return
    const dt=Math.min(.06,Math.max(0,(now-reel.stamp)/1000))
    reel.stamp=now
    // Damped spring, solved analytically so a second wheel notch carries the previous velocity.
    const x=reel.position-reel.goal,w=11,decay=Math.exp(-14*dt)
    const a=(reel.velocity+14*x)/w,s=Math.sin(w*dt),c=Math.cos(w*dt)
    reel.position=reel.goal+decay*(x*c+a*s)
    reel.velocity=decay*((a*w-14*x)*c-(x*w+14*a)*s)
    const done=reduceWheel.matches||Math.abs(reel.position-reel.goal)<.001&&Math.abs(reel.velocity)<.04
    if(done){reel.position=reel.goal;reel.velocity=0}
    paintWheel()
    if(!done)reel.frame=requestAnimationFrame(tick)
  }
  reel.frame=requestAnimationFrame(tick)
}
function installWheel(){
  let nextStep=0
  wheel.onwheel=e=>{
    if(document.querySelector('.inlineName')||reel.drag)return
    e.preventDefault()
    const delta=Math.abs(e.deltaX)>Math.abs(e.deltaY)?e.deltaX:e.deltaY
    if(!delta||performance.now()<nextStep)return
    nextStep=performance.now()+(Math.abs(delta)>=80?60:135)
    spin(Math.sign(delta))
  }
  wheel.onpointerdown=e=>{
    if(e.button!==0||document.querySelector('.inlineName'))return
    const r=wheel.getBoundingClientRect()
    reel.drag={id:e.pointerId,x:e.clientX,y:e.clientY,cx:r.left,cy:r.top,active:false}
  }
  window.addEventListener('pointermove',e=>{
    const p=reel.drag
    if(!p||p.id!==e.pointerId||!e.buttons)return
    const dx=e.clientX-p.x,dy=e.clientY-p.y
    if(!p.active&&Math.hypot(dx,dy)<5)return
    if(!p.active){wheel.setPointerCapture(e.pointerId);p.active=true;reel.velocity=0}
    const x=p.x-p.cx,y=p.y-p.cy
    const scale=Math.min(innerWidth/1400,innerHeight/850)
    const delta=mode==='both'&&Math.hypot(x,y)>80*scale?-around(unproject(x+dx,y+dy)-unproject(x,y),tau)*reel.slots/tau:dy/(scale*82)
    p.x=e.clientX;p.y=e.clientY
    reel.position+=delta
    if(mode!=='both'&&reel.count<=2)reel.position=Math.max(0,Math.min(reel.count-1,reel.position))
    const advance=Math.round(reel.position-reel.goal)
    if(advance)spin(advance)
    else paintWheel()
  })
  function release(e){
    if(reel.drag?.id!==e.pointerId)return
    reel.drag=null
    settleWheel()
  }
  for(const event of ['pointerup','pointercancel','lostpointercapture'])window.addEventListener(event,release)
}

