// Direction indices follow the instrument's X / Y / Z rows, not the order
// of the backend enum. Bind by explicit source name when exporting.
const gesturePanel=(()=>{
  let routes=[],selected=0,plot,editor,lastAction
  const samples=Array.from({length:6},()=>({steps:[],sum:0,held:false,flash:0}))
  const axes=['俯仰','偏航','横滚']
  function reset(k){
    Object.assign(samples[k],{steps:[],sum:0,held:false,flash:0})
  }
  function update({routes:list,selected:k}){
    if(action!==lastAction) samples.forEach((_,i)=>reset(i))
    for(const [i,r] of list.entries()){
      if(JSON.stringify(r.params)!==JSON.stringify(routes[i]?.params))reset(i)
    }
    lastAction=action;routes=list;selected=k
    paint()
  }
  function mount(body){
    plot=null;editor=null
    const r=rigState()
    if(r.mode!=='姿态')samples.forEach((_,i)=>reset(i))
    send('state',{action,motion:{mode:r.mode,selected:r.selected}})
    if(r.mode!=='姿态'||r.selected!=='project')return
    editor=document.createElement('section')
    editor.className='poseEditor'
    editor.innerHTML='<header><b></b><small></small></header>'+
      '<div class="poseStyle"><button>点按</button><button>保持</button></div>'
    const fields=[['threshold','触发角度',1,90,'°'],['release','反向回位',1,90,'°'],['window','检测时间',1,5,'s']]
    for(const [key,label,min,max,unit] of fields){
      const line=document.createElement('div')
      line.className='poseParam'
      line.dataset.param=key
      line.innerHTML='<b>'+label+'</b><input type="range" aria-label="'+label+'推子"><label><input type="number" aria-label="'+label+'"><span>'+unit+'</span></label>'
      for(const input of line.querySelectorAll('input')){
        input.min=min;input.max=max;input.step=key==='window'?.1:1
        input.oninput=()=>{if(input.type==='range')edit(key,input.valueAsNumber)}
        input.onchange=()=>edit(key,Number.isFinite(input.valueAsNumber)?Math.max(min,Math.min(max,input.valueAsNumber)):routes[selected].params[key])
        input.onkeydown=e=>{if(e.key==='Enter')input.blur()}
      }
      editor.append(line)
    }
    editor.querySelectorAll('button').forEach((b,i)=>b.onclick=()=>edit('hold',!!i))
    body.append(editor)
    plot=document.createElement('div')
    plot.slot='plot'
    plot.className='posePlot'
    for(const [i,label] of axes.entries()){
      const row=document.createElement('div')
      row.innerHTML='<div class="poseAxis"><b>'+ 'XYZ'[i] +' / '+label+'</b><output></output></div>'
      for(const sign of [1,0]){
        const j=i*2+sign
        const b=document.createElement('button')
        b.dataset.direction=j
        b.innerHTML='<strong></strong><span></span><em class="poseWindow" title="左右拖动调整检测时间"></em>'+
          '<i class="poseTracks" aria-hidden="true"><i class="outbound"></i><i class="returning"></i></i>'+
          '<small><b></b><b></b></small>'
        b.onclick=e=>{
          if(b.dataset.plotted){delete b.dataset.plotted;return}
          if(e.target.closest('.poseTracks,small b,.poseWindow'))return
          send('pick',{action,k:j})
        }
        // Measure each leg in its own direction, including the mirrored half.
        const bar=b.querySelector('.poseTracks')
        let drag
        b.onpointerdown=e=>{
          if(e.button!==0||!e.isPrimary||!routes[j])return
          const labels=b.querySelector('small').children
          const fromLabel=e.target.closest('small b')
          if(!fromLabel&&!e.target.closest('.poseTracks,.poseWindow'))return
          const time=e.target.closest('.poseWindow')
          const p=routes[j].params
          const cut=bar.firstChild.getBoundingClientRect().bottom+3
          const back=p.hold&&(fromLabel?fromLabel===labels[1]:e.clientY>cut)
          const key=time?'window':back?'release':'threshold'
          drag={key,reversed:!time&&!!sign!==back,x:e.clientX,relative:fromLabel||time||e.shiftKey,params:{...p},prior:selected}
          selected=j
          b.setPointerCapture(e.pointerId)
          b.classList.add('adjusting')
          paint()
          move(e)
        }
        function move(e){
          if(!drag||!b.hasPointerCapture(e.pointerId))return
          const {key,reversed,x,relative,params}=drag
          const box=bar.getBoundingClientRect()
          const fraction=(e.clientX-box.left)/box.width
          const value=relative?params[key]+(e.clientX-x)*(reversed?-1:1)*(e.shiftKey?.25:1):
            90*(reversed?1-fraction:fraction)
          const next=key==='window'?Math.min(5,Math.max(1,Math.round((params.window+(e.clientX-x)/(e.shiftKey?300:60))*10)/10)):
            Math.max(1,Math.min(90,Math.round(value)))
          if(routes[j].params[key]===next)return
          routes[j].params[key]=next
          reset(j);paint()
        }
        b.onpointermove=move
        b.onpointerup=e=>{
          if(!drag)return
          move(e)
          const {key}=drag
          drag=null
          b.classList.remove('adjusting')
          b.dataset.plotted='1'
          setTimeout(()=>delete b.dataset.plotted,0)
          send('plotAdjust',{action,k:j,key,value:routes[j].params[key]})
        }
        b.onlostpointercapture=()=>{
          if(!drag)return
          routes[j].params=drag.params
          selected=drag.prior;drag=null
          b.classList.remove('adjusting')
          paint()
        }
        row.append(b)
      }
      plot.append(row)
    }
    document.querySelector('#motion-focus').append(plot)
    paint()
  }
  function edit(key,value){
    const params=routes[selected].params
    params[key]=value
    reset(selected)
    send('adjust',{action,k:selected,params})
    paint()
  }
  function paint(){
    if(!plot||!routes.length)return
    const r=routes[selected]
    editor.querySelector('header b').textContent=r.name
    const badge=editor.querySelector('header small')
    badge.classList.toggle('assigned',!!r.owners.length)
    badge.textContent=r.owners.join('、')||'未绑定'
    badge.title=badge.textContent
    editor.querySelectorAll('button').forEach((b,i)=>b.ariaPressed=String(r.params.hold===!!i))
    for(const line of editor.querySelectorAll('[data-param]')){
      const key=line.dataset.param
      for(const el of line.querySelectorAll('input')){
        el.disabled=key==='release'&&!r.params.hold
        if(document.activeElement!==el||el.type==='range')el.value=r.params[key]
      }
    }
    for(const b of plot.querySelectorAll('button')){
      const i=+b.dataset.direction,v=routes[i]
      b.ariaPressed=String(selected===i)
      b.classList.toggle('assigned',!!v.owners.length)
      b.querySelector('strong').textContent=v.name.slice(-1)
      const names=v.owners.join('、')||'未绑定'
      b.querySelector('span').textContent=names
      b.setAttribute('aria-label',v.name+' '+names)
      const p=v.params
      b.querySelector('.poseWindow').textContent=p.window+' s'
      b.title=v.name+' · '+names+' · 触发 '+p.threshold+'° · '+(p.hold?'反向回位 '+p.release+'°':'点按')+' · '+p.window+' s'
      b.classList.toggle('tapOnly',!p.hold)
      b.style.setProperty('--trigger',p.threshold/90*100+'%')
      b.style.setProperty('--release',p.release/90*100+'%')
      drawTravel(b,p,samples[i])
    }
  }
  // Each leg starts at zero. Release measures reverse travel since the
  // trigger, not an absolute angle relative to the initial orientation.
  function drawTravel(b,p,s){
    b.classList.toggle('hit',s.held||s.flash>0)
    b.classList.toggle('held',s.held)
    const degrees=Math.min(s.sum,s.held?p.release:p.threshold)
    const travel=degrees/90*100+'%'
    if(b.style.getPropertyValue('--travel')!==travel)b.style.setProperty('--travel',travel)
    const [out,back]=b.querySelector('small').children
    const start=s.flash?'已触发':'触发 '+p.threshold+'°'
    const remaining=Math.ceil(Math.max(0,p.release-degrees-1e-9))
    const end=!p.hold?'点按':'回位 '+p.release+'°'+(s.held?' · 差 '+remaining+'°':'')
    if(out.textContent!==start)out.textContent=start
    if(back.textContent!==end)back.textContent=end
  }
  // Preview the body-axis rolling displacement and counter-rotation release.
  function advance(f,dt,observations){
    if(!routes.length||(!observations&&dt<=0))return
    let receipt=[]
    for(const [i,r] of routes.entries()){
      const s=samples[i],p=r.params,axis=i>>1
      if(!f.gate)reset(i)
      if(observations){
        const v=observations[i]
        s.held=!!v?.held
        s.sum=v?.travelDeg||0
        s.flash=v?.active&&!s.held?.16:Math.max(0,s.flash-dt)
      }else{
      const rate=(f.gate?f.raw[axis]:0)*180*(i%2?-1:1)*(s.held?-1:1)
      const amount=rate*dt
      if(s.steps.length||amount!==0){s.steps.push({amount,dt});s.sum+=amount}
      s.flash=Math.max(0,s.flash-dt)
      let excess=s.steps.reduce((n,e)=>n+e.dt,0)-p.window
      while(excess>1e-6&&s.steps.length){
        const head=s.steps[0],take=Math.min(head.dt,excess),part=head.amount*take/head.dt
        s.sum-=part;excess-=take;head.dt-=take;head.amount-=part
        if(head.dt<=0)s.steps.shift()
      }
      if(s.sum<0){s.sum=0;s.steps=[]}
      if(s.sum+1e-9>=(s.held?p.release:p.threshold)){
        s.sum=0;s.steps=[]
        if(p.hold)s.held=!s.held
        else s.flash=.16
      }
      }
      const hit=s.held||s.flash>0
      if(hit)receipt.push(...r.owners)
      if(plot){
        const b=plot.querySelector('[data-direction="'+i+'"]')
        drawTravel(b,p,s)
        if(!(i%2)){
          const output=plot.children[axis].querySelector('output')
          const text=((f.posture||f.raw)[axis]*180).toFixed(1)+' °/s'
          if(output.value!==text)output.value=text
        }
      }
    }
    f.postureReceipt=receipt.join(' + ')||'等待角度手势'
  }
  return {mount,update,advance,parameters:()=>Object.fromEntries(routes.map((r,i)=>[i,r.params])),reset:()=>samples.forEach((_,i)=>reset(i)),
    apply:()=>send('apply',{action,motion:settings(),params:routes[selected]?.params})}
})()