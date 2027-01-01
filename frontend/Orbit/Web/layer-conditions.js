// A local draft shared by the profile editor and the capture table. It never
// samples hardware or changes the active layer. The SDK owns recognition.
const layerConditions=(()=>{
  const read=l=>l?.conditions??(l?[{port:l.port,event:l.mode,threshold:l.threshold??20}]:[])
  const held=l=>[...new Set(read(l).filter(c=>c.port&&c.event==='hold').map(c=>c.port))]
  const isHeld=(layer,port)=>layer?.conditions?
    layer.conditions.some(c=>!c.system&&c.port===port&&c.event==='hold'):layer?.mode==='hold'&&layer.port===port
  const cursor='@system/cursor'
  const source=c=>c.system==='cursor'?cursor:c.port
  const title=c=>source(c)===cursor?'鼠标光标':partLabel(c.port)
  const cursorRule=exit=>exit?{system:'cursor',state:'hidden',event:'press',exit:true}:
    {system:'cursor',state:'visible',event:'hold'}
  const directions={any:'任意方向',up:'↑ 上',upRight:'↗ 右上',right:'→ 右',downRight:'↘ 右下',
    down:'↓ 下',downLeft:'↙ 左下',left:'← 左',upLeft:'↖ 左上'}
  const groups=['扳机','按键','摇杆与双轴','单轴','触摸板','陀螺仪','系统状态']
  function category(port){
    if(port===cursor)return 6
    if(port==='触摸板')return 4
    if(port==='陀螺仪')return 5
    if(sticks.includes(port))return 2
    const bundle=board(inputKind()).bundles?.find(b=>b.id===port)
    if(bundle)return bundle.shape==='trigger'?bundle.asButton?1:0:bundle.shape==='bipolar'?3:2
    if(triggerIds.includes(port))return digitalTrigger(port)?1:0
    return axisSource(port)?3:1
  }
  function choices(){
    const available=deviceLibrary.source()?.ports
    const fallback=inputKind()==='通用 HID'?[...hidKeys,...hidAxes]:
      [...triggerIds,'LB','RB',...faces,'L3','R3',...arrows,'View','Menu','M1',...backKeys,...sticks,...stickAxes,'触摸板','陀螺仪']
    const ports=new Set(available||fallback)
    for(const k of sticks)if(ports.has(k+' X')&&ports.has(k+' Y'))ports.add(k)
    if(!available&&mode==='in')for(const s of inputSources())ports.add(s.id)
    for(const b of board(inputKind()).bundles||[])if(b.members?.some(Boolean))ports.add(b.id)
    return [...ports].map(port=>({port,kind:category(port),name:partLabel(port)})).sort((a,b)=>a.kind-b.kind)
      .concat({port:cursor,kind:category(cursor),name:'鼠标光标'})
  }
  const opt=(value,text,selected)=>'<option value="'+escapeText(value)+'"'+(value===selected?' selected':'')+'>'+escapeText(text)+'</option>'
  const select=(field,title,items,value)=>'<select data-prop="'+field+'" aria-label="'+title+'">'+
    Object.entries(items).map(([k,name])=>opt(k,name,value)).join('')+'</select>'
  const pick=(c,ports)=>'<select data-prop="port" aria-label="条件控件" required>'+
    (!ports.some(p=>p.port===source(c))?opt(source(c),title(c)+' · 不可用',source(c)):'')+
    groups.map((name,n)=>{
      const group=ports.filter(p=>p.kind===n)
      return group.length?'<optgroup label="'+name+'">'+group.map(p=>opt(p.port,p.name,source(c))).join('')+'</optgroup>':''
    }).join('')+'</select>'
  function events(c){
    if(c.system==='cursor')return c.exit?
      {'press:visible':'光标出现','press:hidden':'光标消失'}:
      {'hold:visible':'显示期间生效','hold:hidden':'隐藏期间生效','press:visible':'出现后保持','press:hidden':'消失后保持'}
    const k=category(c.port),touch=k===4&&!c.click
    const [on,off,down]=k===5?(c.action?['启用','停用','启用期间']:['开始上报','停止上报','上报期间']):touch?['落指','抬手','触摸期间']:
      [0,2,3].includes(k)?['进入范围','离开范围','范围内生效']:['按下','松开','按住生效']
    const timing={long:k===5?c.action?'持续启用':'持续上报':touch?'长触':[0,2,3].includes(k)?'停留':'长按',
      double:k===5?c.action?'两次启用':'两次开始上报':touch?'双击':[0,2,3].includes(k)?'两次进入':'双击'}
    if(c.exit)return {press:on,release:off,...timing}
    return {hold:down,delay:timing.long+'后临时生效',toggle:on+'切换',
      press:on+'后保持',release:off+'后保持',long:timing.long+'后保持',double:timing.double+'后保持'}
  }
  const event=c=>c.system==='cursor'?c.event+':'+c.state:c.event==='hold'&&c.ms?'delay':c.event
  function summary(layer){
    const list=read(layer),c=list[0]
    if(!c)return '未设置条件'
    if(list.length>1){
      const exits=list.filter(x=>x.exit).length
      return (list.length-exits)+' 条进入 · '+(exits?exits+' 条退出':'自动退出')
    }
    return title(c)+' · '+(events(c)[event(c)]||'未设置')
  }
  const numeric=(field,name,min,max,value,unit)=>'<span class="conditionNumber"><input type="number" data-prop="'+field+
    '" aria-label="'+name+'" min="'+min+'" max="'+max+'" step="1" required value="'+Number(value)+'">'+unit+'</span>'
  function travel(c,kind){
    const marks=(k,name)=>'<span class="gateGrip"><svg viewBox="-25 -18 32 39" aria-hidden="true">'+rangeGripArt+
      '</svg><input type="range" data-grip="'+k+'" aria-label="'+name+'推子" min="1" max="100"></span>'
    return '<div class="gateTravel">'+numeric('threshold','起点',1,100,c.threshold??(kind===2?50:20),'%')+
      '<span class="gateRail">'+marks('threshold','起点')+marks('max','终点')+'</span>'+numeric('max','终点',1,100,c.max??100,'%')+'</div>'
  }
  function mountRange(row,c){
    const rail=row.querySelector('.gateRail')
    const ends=['threshold','max'].map(k=>({
      k,input:row.querySelector('[data-prop="'+k+'"]'),slider:row.querySelector('[data-grip="'+k+'"]')
    }))
    const sync=()=>{
      for(const {k,input,slider} of ends){
        slider.value=input.value
        rail.style.setProperty('--'+k,(slider.valueAsNumber-1)/99*100+'%')
      }
    }
    for(const {k,input,slider} of ends){
      input.oninput=sync
      slider.oninput=()=>{
        const value=slider.valueAsNumber
        c[k]=k==='threshold'?Math.min(value,+ends[1].input.value):Math.max(value,+ends[0].input.value)
        input.value=c[k]
        sync()
      }
      slider.onpointerdown=e=>{
        if(e.button||!e.isPrimary)return
        e.preventDefault()
        slider.setPointerCapture(e.pointerId)
        const start=slider.valueAsNumber,width=rail.getBoundingClientRect().width
        slider.onpointermove=m=>{
          if(!slider.hasPointerCapture(m.pointerId))return
          slider.value=start+(m.clientX-e.clientX)*99/width
          slider.oninput()
        }
      }
    }
    sync()
  }
  function edit(form,initial){
    const ports=choices(),rows=structuredClone(read(initial))
    const editor=form.querySelector('.gateEditor'),name=form.elements.name
    const base=layers.base()
    const sensors=Object.fromEntries(db.actionIds.flatMap((id,i)=>base.bindings[i]?.in?.includes('陀螺仪')&&base.bindings[i].out?.length?
      [[id,'基础层 · '+actionsView.primary(i)]]:[]))
    function add(exit){
      const candidate=ports.find(p=>!rows.some(c=>source(c)===p.port))||ports[0]
      if(!candidate)return
      if(candidate.port===cursor){rows.push(cursorRule(exit));return}
      const item={port:candidate.port,event:exit?'press':'hold'}
      if(item.port==='陀螺仪'&&Object.keys(sensors).length)item.action=Object.keys(sensors)[0]
      if(exit)item.exit=true
      rows.push(item)
    }
    if(!rows.length)add(false)
    function extras(c){
      if(c.system)return ''
      const kind=category(c.port)
      let html=''
      if(kind===2||kind===3)html+=select('direction','方向',kind===2?directions:
        {any:'双向',positive:'正向',negative:'负向'},c.direction||'any')
      if([0,2,3].includes(kind)){
        html+='行程'+travel(c,kind)
      }else if(kind===4)html+=select('click','触摸板状态',{contact:'手指接触',click:'实体按压'},c.click?'click':'contact')
      else if(kind===5){
        const list={'':'传感器有数据',...sensors}
        if(c.action&&!sensors[c.action])list[c.action]='原行为不可用'
        html+=select('action','监看陀螺仪',list,c.action||'')
      }
      if(c.ms!=null)html+=(c.event==='double'?'最长间隔':'持续时间')+numeric('ms','毫秒',1,c.event==='double'?3000:60000,c.ms,'ms')
      return html?'<div class="gateDetails">'+html+'</div>':''
    }
    function section(exit){
      const items=rows.filter(c=>!!c.exit===exit)
      const label=exit?'退出':'进入'
      const desc=exit?(items.length?'任一条件触发即退出':'可添加额外的退出条件'):'任一条件满足即可'
      let html='<section class="gateGroup"><div class="gateTitle"><strong>'+label+'</strong><small>'+desc+
        '</small><button type="button" data-append="'+label+'" '+(rows.length>=32?'disabled':'')+'>＋ 添加'+label+'</button></div>'
      for(const c of items){
        const i=rows.indexOf(c)
        html+='<div class="gateRow" data-row="'+i+'">'+pick(c,ports)+select('event','触发方式',events(c),event(c))+
          '<button type="button" data-drop aria-label="移除'+label+'条件" '+(!exit&&items.length===1?'disabled':'')+'>×</button>'+
          extras(c)+'</div>'
      }
      return html+'</section>'
    }
    function refresh(){
      const has=event=>rows.some(c=>!c.exit&&c.event===event)
      const sticky=rows.some(c=>!c.exit&&!['hold','toggle'].includes(c.event))
      const need=sticky&&!has('toggle')&&!rows.some(c=>c.exit)
      const notes=[]
      if(need)notes.push('已选择「保持」，请添加退出条件。')
      else if(rows.length===1){
        const c=rows[0],kind=category(source(c))
        if(c.system)notes.push(c.state==='visible'?'光标消失时自动退出。':'光标出现时自动退出。')
        else if(has('toggle'))notes.push('再次触发同一条件时退出。')
        else notes.push(kind===5?c.action?'基础层陀螺仪停用或断流时退出。':'传感器停止上报时退出。':
          kind===4&&!c.click?'最后一根手指抬起时退出。':[0,2,3].includes(kind)?'离开所选范围时退出。':'松开按键时退出。')
      }else{
        if(has('hold')){
          const controls=rows.filter(c=>c.event==='hold')
          if(controls.length===1){
            const c=controls[0],kind=category(source(c))
            const end=kind===5?'停用或断流':kind===4&&!c.click?'抬手':[0,2,3].includes(kind)?'离开范围':'松开'
            if(c.system)notes.push('临时进入时，光标'+(c.state==='visible'?'消失':'出现')+'即退出。')
            else notes.push('由 '+title(c)+' 临时进入时，'+end+'即退出。')
          }else notes.push('临时进入时，所有临时条件解除后退出。')
        }
        if(sticky||has('toggle'))notes.push('保持状态下，'+(has('toggle')?'再次切换'+(rows.some(c=>c.exit)?'或':''):'')+
          (rows.some(c=>c.exit)?'触发退出条件':'')+'即可退出。')
      }
      if(rows.some(c=>c.system))notes.push('切换窗口或回到桌面时，系统光标的显隐变化也会触发。')
      editor.innerHTML=section(false)+section(true)+'<p class="gateNote" role="status">'+escapeText(notes.join(''))+'</p>'
      for(const rail of editor.querySelectorAll('.gateRail')){
        const row=rail.closest('[data-row]')
        mountRange(row,rows[+row.dataset.row])
      }
      form.querySelector('[type=submit]').disabled=need||!ports.length
      name.placeholder=rows[0]?title(rows[0]).slice(0,10)+' 操作层':'操作层名称'
    }
    function validate(){
      const note=editor.querySelector('.gateNote')
      const warn=text=>{note.textContent=text;note.scrollIntoView({block:'nearest'})}
      for(const c of rows){
        if(!ports.some(p=>p.port===source(c))||c.action&&!sensors[c.action]){
          return warn('请替换不可用的控件或行为。')
        }
        if((c.threshold??1)>(c.max??100)){
          return warn('行程起点不能超过终点。')
        }
      }
      const result=rows.map(c=>{
        const item={...c}
        if([0,2,3].includes(category(source(c))))item.threshold??=category(c.port)===2?50:20
        else {delete item.threshold;delete item.max}
        return item
      })
      return result
    }
    editor.onclick=e=>{
      const b=e.target.closest('button')
      if(!b)return
      if(b.hasAttribute('data-drop'))rows.splice(+b.closest('[data-row]').dataset.row,1)
      else add(b.dataset.append==='退出')
      refresh()
      if(b.dataset.append)editor.querySelector('[data-row="'+(rows.length-1)+'"] select')?.focus()
    }
    editor.oninput=e=>{
      if(e.target.type==='number')rows[+e.target.closest('[data-row]').dataset.row][e.target.dataset.prop]=e.target.valueAsNumber
    }
    editor.onchange=e=>{
      const el=e.target
      if(el.tagName!=='SELECT')return
      const i=+el.closest('[data-row]').dataset.row,c=rows[i],k=el.dataset.prop,v=el.value
      if(k==='port'&&v===cursor){
        rows[i]=cursorRule(c.exit)
      }else if(k==='port'){
        rows[i]={port:v,event:c.event}
        if(v==='陀螺仪'&&Object.keys(sensors).length)rows[i].action=Object.keys(sensors)[0]
        if(c.exit)rows[i].exit=true
        if(c.ms)rows[i].ms=c.ms
      }else if(k==='event'&&c.system==='cursor'){
        const [event,state]=v.split(':')
        Object.assign(c,{event,state})
      }else if(k==='event'){
        c.event=v==='delay'?'hold':v
        if(v==='double')c.ms=250
        else if(v==='long'||v==='delay')c.ms=400
        else delete c.ms
      }else if(k==='click')c.click=v==='click'
      else if(!v||v==='any')delete c[k]
      else c[k]=v
      refresh()
      editor.querySelector('[data-row="'+i+'"] [data-prop="'+k+'"]')?.focus({preventScroll:true})
    }
    refresh()
    return validate
  }
  return {edit,held,isHeld,summary}
})()
