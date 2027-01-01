// Local illustration of a single entry and its optional follow rotation.
// No device is sampled here. The input editor owns all travel thresholds.
function createDirectionScope({line,label,handle,paint}){
  const max=300,rad=Math.PI/180,progress=t=>1-(1-t)**2
  const cx=139,cy=161,radius=104,chart={left:350,right:602,top:64,bottom:258}
  const at=(angle,r)=>[cx+Math.sin(angle*rad)*r,cy-Math.cos(angle*rad)*r]
  const X=ms=>chart.left+(chart.right-chart.left)*ms/max
  const Y=t=>chart.bottom+(chart.top-chart.bottom)*t
  const signed=a=>((a+540)%360)-180
  const degrees=a=>Math.round(a*10)/10+'°'
  const ms=v=>v>0&&v<.1?'<0.1 ms':Math.round(v*10)/10+' ms'
  // Match TurnTiming before applying horizontal view gain.
  const scale=(a,flags)=>a?Math.pow(Math.abs(a)/180,flags.timeExponent):0
  const duration=(a,flags)=>Math.round(flags.turnMs*scale(a,flags)*1e6)/1e6
  let entry=90,stick=90,motion,animation
  function stop(){
    cancelAnimationFrame(animation)
    motion=null
    stick=entry
  }
  function reset(){entry=90;stop()}
  function start(angle,slow){
    entry=angle
    stop()
    motion={start:performance.now(),speed:slow?0.2:1,turned:0,tail:[],tracking:!slow}
    tick()
  }
  function tick(){
    cancelAnimationFrame(animation)
    paint()
    if(motion?.running)animation=requestAnimationFrame(tick)
  }
  function position(now,span){
    if(!motion)return {view:entry,elapsed:span}
    const m=motion,elapsed=Math.min((now-m.start)*m.speed,span)
    let sweep=0
    for(const step of m.tail){
      const t=Math.min(1,(now-step.at)/64)
      if(t===1)m.turned+=step.delta
      else sweep+=t*step.delta
    }
    m.tail=m.tail.filter(step=>now-step.at<64)
    m.running=elapsed<span||m.tail.length>0
    return {view:entry*(span?progress(elapsed/span):1)+m.turned+sweep,elapsed}
  }
  function hit(x,y){
    if(Math.hypot(x-cx,y-cy)<=132)return 'bearing'
    if(x>=chart.left&&x<=chart.right&&y>=chart.top&&y<=chart.bottom)return 'turnMs'
  }
  function point(x,y,flags){
    if(Math.hypot(x-cx,y-cy)<9)return
    const angle=Math.round(Math.atan2(x-cx,cy-y)/rad)
    const next=angle===-180?180:angle
    if(!motion?.tracking){start(next,false);return}
    if(flags.followTurn){
      const delta=signed(next-stick)
      const direct=Math.min(1,Math.max(0,(Math.abs(delta)*rad-.02)/.02))
      motion.turned+=delta*direct
      if(delta&&direct<1)motion.tail.push({delta:delta*(1-direct),at:performance.now()})
    }
    stick=next
    tick()
  }
  function release(){
    if(!motion?.tracking)return
    const m=motion
    m.tracking=false
    const now=performance.now()
    for(const step of m.tail)m.turned+=step.delta*Math.min(1,(now-step.at)/64)
    m.tail=[]
    tick()
  }
  function timeAt(x,flags){
    // The pink handle represents the selected angle's actual duration.
    const ratio=scale(entry,flags)||1
    return Math.round(max*Math.min(1,Math.max(0,(x-chart.left)/(chart.right-chart.left)/ratio)))
  }
  function compass(view){
    let svg=scopeArt.ring(cx,cy,radius,radius,'grid')
    for(let i=0;i<72;i++){
      const major=i%9===0
      svg+=scopeArt.trace([at(i*5,major?111:117),at(i*5,122)],major?'brightTick':'edge')
    }
    svg+=label(cx,22,'前')+label(cx,315,'后')
    svg+=line(cx,cy,cx,cy-radius,'guide')
    const n=Math.ceil(Math.min(360,Math.abs(view)))
    const arc=Array.from({length:n+1},(_,i)=>at(n?i*Math.sign(view)*Math.min(360,Math.abs(view))/n:0,84))
    if(arc.length>1){
      svg+='<path fill="var(--signal)" opacity=".11" d="M'+[cx,cy]+'L'+arc.join('L')+'Z"/>'
      svg+=scopeArt.trace(arc)
    }
    const pin=at(stick,radius)
    svg+=line(cx,cy,...pin,'guide')+scopeArt.trace([[cx,cy],at(view,77)])
    svg+='<g transform="translate('+at(view,80)+') rotate('+view+')"><path class="turnArrow" d="M0 -10L10 9L0 5L-10 9Z"/></g>'
    svg+='<rect x="'+(cx-5)+'" y="'+(cy-5)+'" width="10" height="10" fill="var(--signal)"/>'
    svg+='<g data-point="bearing" transform="translate('+pin+')"><path class="turnStick" d="M-8 -13h16v4h5V9H8v4H-8V9h-5V-9h5Z"/><rect x="-5" y="-5" width="10" height="10" fill="var(--ink)"/></g>'
    svg+='<circle data-point="bearing" cx="'+cx+'" cy="'+cy+'" r="132" fill="transparent"/>'
    return svg
  }
  function draw(flags,gain){
    const span=duration(entry,flags)
    const {view,elapsed}=position(performance.now(),span)
    let svg=compass(view*gain)
    svg+=label(69,351,'摇杆 '+degrees(stick),'middle','turnInput')+
         label(213,351,'视角 '+degrees(view*gain),'middle','turnOutput')
    for(let i=0;i<=3;i++){
      const x=X(i*100)
      svg+=line(x,Y(0),x,Y(1))+label(x,Y(0)+26,i*100+(i===3?' ms':''))
    }
    for(let i=0;i<=4;i++){
      const y=Y(i/4)
      svg+=line(X(0),y,X(max),y)+label(chart.left-12,y+5,i*25+'%','end')
    }
    const curve=time=>Array.from({length:81},(_,i)=>[X(time*i/80),Y(progress(i/80))])
    const reference=flags.turnMs
    const end=entry?span:reference
    const compare=entry&&end!==reference
    if(compare)svg+=scopeArt.trace(curve(reference),'reference')
    svg+=line(X(end),Y(0),X(end),Y(1),'guide')+scopeArt.trace(curve(end),entry?'response':'reference')+
      handle(X(end),Y(1),'turnMs')
    if(motion?.running&&elapsed<span){
      const x=X(elapsed),y=Y(progress(elapsed/span))
      svg+=line(x,Y(0),x,y,'guide')+'<rect x="'+(x-6)+'" y="'+(y-6)+'" width="12" height="12" fill="var(--marker)"/>'
    }
    const pct=span?Math.round(100*progress(elapsed/span)):100
    svg+=label(chart.left,351,'转向进度','start','turnInput')+
         label(chart.right,351,pct+'%','end','turnOutput')
    if(compare||!entry)svg+=label(chart.right,28,'灰线　180° · '+ms(reference),'end')
    return [svg,'首次转向 '+degrees(entry)+'　'+ms(span)]
  }
  return {max,draw,timeAt,hit,point,release,stop,reset,play:()=>start(entry,true)}
}
