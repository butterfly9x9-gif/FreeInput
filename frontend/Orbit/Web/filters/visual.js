// The editor owns only the display and normalized parameters. Script execution
// and live readings always come from the backend's observer session.
const scriptVisual=(()=>{
  const style=new URL('visual.css',document.currentScript.src).href
  const clamp=(n,l=0,h=1)=>Math.min(h,Math.max(l,n))
  const round=n=>+n.toFixed(6)
  const fmt=n=>String(+n.toFixed(3))
  function element(parent,tag,props={},label){
    const node=document.createElementNS('http://www.w3.org/2000/svg',tag)
    for(const [key,value] of Object.entries(props))node.setAttribute(key,value)
    if(label!=null)node.textContent=label
    parent.append(node)
    return node
  }
  function mount({key,spec:v,name,parameters,get,edit,live},begin,disabled,next){
    const host=document.createElement('div')
    host.className='scriptVisual'
    host.key=key
    const root=host.attachShadow({mode:'open'})
    root.innerHTML='<link rel="stylesheet"><header><b></b><output></output></header><svg viewBox="0 0 640 308" preserveAspectRatio="none" tabindex="0" role="group"><g></g><g class="readout"></g></svg><footer hidden></footer>'
    root.querySelector('link').href=style
    const title=root.querySelector('b'),meter=root.querySelector('output'),svg=root.querySelector('svg')
    const [layer,point]=svg.children,footer=root.querySelector('footer')
    title.textContent=v.title||name
    svg.setAttribute('aria-label',title.textContent)
    if(next){
      const b=document.createElement('button')
      b.textContent='切换图表 ›';b.onclick=next
      title.before(b)
    }
    for(const event of ['pointerdown','mousedown','click','dblclick','contextmenu','wheel'])
      host.addEventListener(event,e=>{e.stopPropagation();if(event==='contextmenu')e.preventDefault()})
    const scale=v.scale??1,base=v.base??0,xUnit=v.xUnit||'',yUnit=v.yUnit||''
    const curve=v.type==='curve',region=v.type==='region',rotate=v.type==='vector3'
    if(!curve&&v.type!=='trace')svg.setAttribute('preserveAspectRatio','xMidYMid meet')
    let reading,drag,hover,selected,span,angle=.65
    const trace=[]
    const text=(x,y,s,anchor='middle',css='')=>element(layer,'text',{x,y,'text-anchor':anchor,class:css},s)
    const path=(d,css)=>element(layer,'path',{d,class:css})
    const line=(x,y,u,w,css='grid')=>path('M'+x+' '+y+'L'+u+' '+w,css)
    const read=()=>get(v.parameter)
    const start=()=>v.start?get(v.start):0
    const extent=()=>v.maximum?get(v.maximum)-base:1
    const x=n=>74+544*n/scale,y=n=>269-241*(n-base)/span
    const at=n=>[x(start()+n.x*(scale-start())),y(base+n.y*extent())]
    function handle(a,b,id){
      if(id===selected)element(layer,'rect',{x:a-11,y:b-11,width:22,height:22,class:'pick'})
      element(layer,'rect',{x:a-6,y:b-6,width:12,height:12,class:'knob'})
      element(layer,'rect',{x:a-14,y:b-14,width:28,height:28,class:'handle','data-id':id})
    }
    function setNumber(key,n){
      const p=parameters.find(p=>p.key===key),step=p.step||1
      const value=round(clamp(p.min+Math.round((n-p.min)/step)*step,p.min,p.max))
      if(get(key)!==value)edit(key,value)
    }
    function save(c){
      if(!monotone(c.nodes))c.inverse=false
      edit(v.parameter,c)
    }
    const monotone=nodes=>responseCurve.increasing(nodes)&&nodes.every((n,i)=>n.y-(nodes[i-1]?.y||0)>=.00001&&n.y<=.99999)
    function tool(label,run){
      const b=document.createElement('button')
      b.textContent=label
      b.onclick=()=>{begin();selected=null;hover=null;run(structuredClone(read()))}
      footer.append(b)
      return b
    }
    let smooth,invert,reset
    if(curve){
      footer.hidden=false
      smooth=tool('自动平滑',c=>{c.smooth=!c.smooth;save(c)})
      invert=tool('反转曲线',c=>{c.nodes=c.nodes.map(responseCurve.swap);c.inverse=!c.inverse;save(c)})
      tool('回归线性',()=>save({nodes:[],smooth:false,inverse:false}))
      reset=tool('恢复原曲线',()=>save(structuredClone(parameters.find(p=>p.key===v.parameter).default)))
      host.hint='拖动方点调节　·　双击加点　·　右键删点'
    }else if(region)host.hint='拖动边界调整范围'
    else if(rotate)host.hint='左右拖动旋转视角'
    else host.hint='脚本实时读数'
    if(disabled){
      footer.inert=true
      host.hint='已绕过整形　·　参数保留'
    }
    if((curve||region||rotate)&&!disabled)svg.classList.add('editable')
    function graph(){
      const c=read(),startX=x(start()),top=extent()
      if(!drag||!span){
        const step=10**Math.floor(Math.log10(top||1))
        span=v.maximum?Math.ceil((top||.1)*1.16/step*4)*step/4:1
      }
      for(let i=0;i<=4;i++){
        const a=scale*i/4
        line(x(a),28,x(a),269)
        text(x(a),297,fmt(a)+xUnit)
      }
      const ticks=Math.abs(span/10**Math.floor(Math.log10(span))-6)<1e-6?6:4
      for(let i=0;i<=ticks;i++){
        const b=base+span*i/ticks
        line(74,y(b),618,y(b))
        text(63,y(b)+5,fmt(b)+yUnit,'end')
      }
      if(startX>74)line(startX,28,startX,269,'axes')
      let d='M74 269L'+startX+' 269'
      for(const s of responseCurve.segments(c.nodes,c.smooth,c.inverse,true)){
        d+=s.c?'C'+at(s.c)+' '+at(s.d)+' '+at(s.b):'L'+at(s.b)
      }
      path(d+'L618 269Z','area');path(d,'stroke')
      if(top>0)c.nodes.forEach((n,i)=>handle(...at(n),i))
      if(v.start)handle(startX,269,'start')
      if(v.maximum)handle(618,y(base+top),'maximum')
      smooth.ariaPressed=String(!!c.smooth)
      invert.disabled=!monotone(c.nodes)
      invert.title=invert.disabled?'反转需要各节点的纵坐标依次增大':'交换曲线的横纵坐标'
      reset.title='保留其他参数，恢复脚本内置曲线'
    }
    const project=({x,y=0,z=0})=>{
      const k=124/scale
      if(!rotate)return [320+x*k,154-y*k]
      const u=Math.sin(angle),w=Math.cos(angle)
      return [320+(x*w-z*u)*k,154+((x*u+z*w)*.38-y*.8)*k]
    }
    function scope(){
      if(v.type==='number'){
        text(320,171,reading?fmt(reading.x)+xUnit:'—','middle','large')
      }else if(v.type==='trace'){
        for(let i=0;i<=4;i++){
          line(74,30+62*i,618,30+62*i)
          text(64,35+62*i,fmt(scale*(1-i/2))+xUnit,'end')
        }
        if(trace.length)path(trace.map((n,i)=>(i?'L':'M')+(618-(trace.length-1-i)*4)+' '+(154-clamp(n/scale,-1,1)*124)).join(''),'stroke')
      }else{
        for(const k of rotate?['x','y','z']:['x','y']){
          const end=project({x:0,[k]:scale})
          line(...project({x:0,[k]:-scale}),...end,'axes')
          text(end[0]+14,end[1],k.toUpperCase())
        }
        if(region){
          const r=124*read()/scale
          element(layer,'circle',{cx:320,cy:154,r,class:'area',stroke:'var(--pink)','stroke-width':2})
          handle(320+r,154,'radius')
        }
      }
    }
    function renderReading(){
      const livePoint=reading?.active&&!drag?reading:hover||reading
      const active=!!livePoint?.active
      meter.classList.toggle('on',active)
      point.classList.toggle('on',active)
      point.replaceChildren()
      if(!livePoint){meter.textContent='';return}
      const {x:a,y:b=0,z=0}=livePoint
      meter.textContent=fmt(a)+xUnit+(['trace','number'].includes(v.type)?'':'    '+fmt(b)+yUnit)+(rotate?'    '+fmt(z):'')
      if(['trace','number'].includes(v.type))return
      const [px,py]=curve?[x(clamp(a,0,scale)),y(clamp(b,base,base+span))]:project(livePoint)
      if(livePoint===hover&&drag)return
      element(point,'path',{d:curve?'M'+px+' 269V'+py+'H74':'M320 154L'+px+' '+py})
      element(point,'rect',{x:px-6,y:py-6,width:12,height:12})
    }
    host.refresh=()=>{
      layer.replaceChildren()
      if(curve)graph();else scope()
      renderReading()
    }
    host.read=value=>{
      if(!live||disabled||reading===value)return
      const same=reading&&value&&['x','y','z','active'].every(k=>value[k]===reading[k])
      reading=value
      if(v.type==='trace'&&reading){
        trace.push(reading.x)
        if(trace.length>137)trace.shift()
      }else if(same)return
      if(['trace','number'].includes(v.type))host.refresh();else renderReading()
    }
    function coords(e){
      const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(svg.getScreenCTM().inverse())
      return [p.x,p.y]
    }
    const norm=(a,b)=>({x:round(clamp((a-x(start()))/(618-x(start())))),y:round(clamp((269-b)*span/(241*extent())))})
    function move(a,b){
      if(rotate){angle=drag.angle+(a-drag.a)/100;host.refresh();return}
      if(region){setNumber(v.parameter,scale*Math.hypot(a-320,b-154)/124);return}
      if(selected==='start')setNumber(v.start,(a-74)*scale/544)
      else if(selected==='maximum')setNumber(v.maximum,base+(269-b)*span/241)
      else if(typeof selected==='number'&&extent()>0){
        const c=structuredClone(read()),n=norm(a,b)
        n.x=round(clamp(n.x,(c.nodes[selected-1]?.x??0)+.0001,(c.nodes[selected+1]?.x??1)-.0001))
        c.nodes[selected]=n
        save(c)
      }
      const n=selected==='start'?{x:0,y:0}:selected==='maximum'?{x:1,y:1}:read().nodes[selected]
      if(n)hover={x:start()+n.x*(scale-start()),y:base+n.y*extent()}
      renderReading()
    }
    function remove(id){
      if(!curve||!Number.isInteger(id))return
      begin()
      const c=structuredClone(read())
      c.nodes.splice(id,1);selected=null;hover=null;save(c)
    }
    if(!disabled){
      svg.onpointerdown=e=>{
        if(e.button||drag)return
        const id=e.target.dataset.id
        if(!id&&!rotate&&!region)return
        selected=id&&/^\d+$/.test(id)?+id:id
        begin()
        svg.focus({preventScroll:true});svg.setPointerCapture(e.pointerId)
        drag={angle,a:coords(e)[0],pointer:e.pointerId}
        svg.classList.add('dragging')
        if(region)move(...coords(e));else host.refresh()
      }
      svg.onpointermove=e=>{
        const [a,b]=coords(e)
        if(drag){if(drag.pointer===e.pointerId)move(a,b);return}
        if(!curve||reading?.active)return
        const c=read(),u=clamp((a-74)/544)*scale
        const t=clamp((u-start())/(scale-start()))
        hover={x:u,y:base+extent()*responseCurve.value(c.nodes,c.smooth,c.inverse,t,true)}
        renderReading()
      }
      svg.onpointerleave=()=>{if(!drag&&hover){hover=null;renderReading()}}
      svg.onlostpointercapture=()=>{drag=hover=null;svg.classList.remove('dragging');host.refresh()}
      svg.oncontextmenu=e=>remove(Number(e.target.dataset.id))
      svg.ondblclick=e=>{
        if(!curve||e.button||e.target.dataset.id||!extent())return
        const c=structuredClone(read()),n=norm(...coords(e))
        if(c.nodes.length>=12||n.x<.0001||n.x>.9999||c.nodes.some(p=>Math.abs(p.x-n.x)<.0001))return
        begin()
        c.nodes.push(n);c.nodes.sort((a,b)=>a.x-b.x);selected=c.nodes.indexOf(n)
        hover=null;save(c)
      }
      svg.onkeydown=e=>{
        if(e.key==='Delete'||e.key==='Backspace'){e.preventDefault();remove(selected)}
      }
    }
    host.refresh()
    return host
  }
  return mount
})()
