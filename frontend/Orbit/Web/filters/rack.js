async function pickScript(library,target,dimension,chain=[]){
  await library.list()
  const item=await library.open({dimension,target,chain})
  if(!item)return null
  const params=Object.fromEntries((item.parameters||[]).map(p=>[p.key,structuredClone(p.default)]))
  return {key:item.key,enabled:false,params}
}

// The tab belongs to a configured stage, never to the installed catalog.
function scriptEntry(host,{library,target,dimension,add,notify}){
  const button=document.createElement('button')
  button.type='button';button.className='scriptEntry'
  button.textContent=dimension===3?'自定义三维整形？':'自定义二维整形？'
  button.onclick=async()=>{
    if(button.disabled)return
    button.disabled=true
    try{
      const entry=await pickScript(library,target,dimension)
      if(entry&&button.isConnected)add(entry)
    }catch(e){notify(e.message)}
    finally{button.disabled=false}
  }
  host.append(button)
}

// Shared by angular-rate and normalized displacement stages. Only the host
// knows where this operation lives and how to commit its settings.
function mountScriptRack(body,{library,target,dimension,stage,disabled,commit,hint,notify,begin=()=>{},plot}){
  const rack=document.createElement('div')
  rack.className='customRack'
  rack.inert=disabled
  body.replaceChildren(rack)
  const expanded=new Set()
  const initial=library.items
  const title=dimension===3?'自定义三维整形':'自定义二维整形'
  let views=[],visual,current,latest
  function show(index){
    visual?.remove()
    visual=null
    const view=views[index]||views[0]
    if(!view||!plot||!plot.isConnected||!rack.isConnected||rack.closest('[hidden]'))return
    current=view.id
    visual=scriptVisual(view,begin,disabled,views.length>1?()=>show((views.indexOf(view)+1)%views.length):null)
    plot.append(visual)
    visual.read(latest?.[view.key])
  }
  function attach(host){
    plot=host
    show(views.findIndex(v=>v.id===current))
  }
  rack.attachPlot=attach
  rack.readPlot=data=>{
    latest=data?.[dimension]
    visual?.read(latest?.[visual.key])
  }
  Object.defineProperty(rack,'plotHint',{get:()=>visual?.hint})
  function button(label,run,locked=false){
    const b=document.createElement('button')
    b.type='button';b.textContent=label;b.disabled=locked
    b.onclick=e=>{e.stopPropagation();run()}
    return b
  }
  function toggle(name,on,run,locked=false){
    const label=document.createElement('label')
    label.className='scriptSwitch'
    label.innerHTML='<input type="checkbox"><i></i><span></span>'
    label.lastChild.textContent=name
    const input=label.firstChild
    input.checked=on;input.disabled=locked
    input.onchange=e=>{e.stopPropagation();run(input.checked)}
    return label
  }
  function render(){
    views=[]
    const entries=()=>Array.isArray(stage.customFilters)?stage.customFilters.filter(v=>typeof v?.key==='string'):[]
    const chain=entries()
    const top=body.scrollTop
    const change=fn=>{
      const rows=structuredClone(entries())
      fn(rows);begin();commit(rows)
      if(rack.isConnected)render()
    }
    const header=document.createElement('div')
    header.className='customHeading'
    const label=document.createElement('b');label.textContent=title
    async function pick(){
      const entry=await pickScript(library,target,dimension,chain)
      if(!rack.isConnected)return
      if(!entry)return render()
      change(rows=>rows.push(entry))
      body.scrollTop=body.scrollHeight
    }
    header.append(label,button('＋ 添加脚本',()=>pick().catch(e=>notify(e.message)),disabled))
    const note=document.createElement('p');note.textContent=hint
    rack.replaceChildren(header)
    if(chain.length>1||!library.items.some(v=>v.key===chain[0]?.key&&v.apiVersion>=2))rack.append(note)
    chain.forEach((entry,i)=>{
      const item=library.items.find(v=>v.key===entry.key&&library.supports(v,target,dimension))
      const field=document.createElement('fieldset')
      field.disabled=disabled
      const head=document.createElement('div')
      head.className='customLine'
      const power=toggle(item?item.name+'  ·  '+item.version:'未安装或不适用 · '+entry.key,!!item&&entry.enabled===true,on=>{
        if(on&&chain.filter(v=>v.enabled).length>=4){
          power.firstChild.checked=false
          return notify('每个阶段最多同时启用 4 个脚本')
        }
        change(rows=>rows[i].enabled=on)
      },!item)
      head.append(power)
      if(chain.length>1)for(const [text,step] of [['↑',-1],['↓',1]]){
        const b=button(text,()=>change(rows=>rows.splice(i+step,0,...rows.splice(i,1))),!chain[i+step])
        b.title=step===1?'下移，同一阶段稍后处理':'上移，同一阶段优先处理'
        head.append(b)
      }
      const remove=button('×',()=>change(rows=>rows.splice(i,1)))
      remove.title='从本阶段移除，保留已安装文件'
      head.append(remove);field.append(head);rack.append(field)
      if(!item)return
      if(item.apiVersion>=2){
        const names={deadzone:'死区前',reduction:'缩减前',acceleration:'加速前',filter:'滤波前',output:'整形末尾'}
        const points=Object.keys(names).filter(k=>item.stages.includes(k)).map(k=>names[k])
        const at=document.createElement('p')
        at.textContent=points.join(' → ');field.append(at)
      }
      if(item.description){
        const desc=document.createElement('p')
        desc.textContent=item.description;field.append(desc)
      }
      if(!entry.enabled)return
      const controls=document.createElement('div')
      controls.className='customParams'
      const parameters=item.parameters||[]
      const sync=new Map()
      const get=key=>entries()[i]?.params?.[key]??parameters.find(p=>p.key===key)?.default
      function edit(key,value){
        if(disabled||!rack.isConnected)return
        const rows=structuredClone(entries())
        if(rows[i]?.key!==entry.key)return
        ;(rows[i].params??={})[key]=value
        commit(rows,true)
        sync.get(key)?.(value)
        visual?.refresh()
      }
      function addView(spec,live){
        views.push({spec,key:entry.key,id:entry.key+'/'+(spec.parameter||''),name:item.name,
          parameters,get,edit,live})
      }
      if(item.apiVersion===3&&item.visualization)addView(item.visualization,true)
      for(const p of parameters){
        if(p.type==='curve'){
          if(item.visualization?.parameter!==p.key)addView({type:'curve',parameter:p.key,title:p.label},false)
          continue
        }
        if(p.advanced&&!expanded.has(entry.key))continue
        const value=Number.isFinite(entry.params?.[p.key])?entry.params[p.key]:p.default
        const set=(rows,v)=>{(rows[i].params??={})[p.key]=v}
        if(p.type==='toggle')controls.append(toggle(p.label,value===1,on=>change(rows=>set(rows,+on))))
        else if(p.type==='choice'){
          const box=document.createElement('div'),name=document.createElement('b')
          box.className='customChoices';name.textContent=p.label;box.append(name)
          p.options.forEach((text,j)=>{
            const b=button(text,()=>change(rows=>set(rows,j)))
            b.ariaPressed=String(j===value);box.append(b)
          })
          controls.append(box)
        }else{
          const field=document.createElement('div')
          field.className=p.control==='slider'?'customSlider':'customDial'
          field.innerHTML='<b></b><input type="range"><label><input type="number"><span></span></label>'
          field.firstChild.textContent=p.label;field.querySelector('span').textContent=p.unit||''
          const [s,n]=field.querySelectorAll('input')
          for(const el of [s,n]){
            Object.assign(el,{min:p.min,max:p.max,step:p.step||1,value})
            el.setAttribute('aria-label',p.label)
            el.addEventListener('pointerdown',begin)
            el.addEventListener('focus',begin)
          }
          function update(el){
            if(el===n&&Number.isFinite(n.valueAsNumber))s.value=n.value
            n.value=s.value
            field.querySelector('canvas')?.paint()
            edit(p.key,s.valueAsNumber)
          }
          sync.set(p.key,v=>{s.value=n.value=v;field.querySelector('canvas')?.paint()})
          s.oninput=()=>update(s);n.onchange=()=>update(n)
          n.onkeydown=e=>{if(e.key==='Enter')n.blur()}
          if(p.control!=='slider'){
            mountFocusDial(field,update)
            field.querySelector('canvas').paint()
          }
          controls.append(field)
        }
      }
      if(controls.childElementCount)field.append(controls)
      if(parameters.some(p=>p.advanced))field.append(toggle('高级参数',expanded.has(entry.key),on=>{
        if(on)expanded.add(entry.key);else expanded.delete(entry.key)
        render()
      }))
    })
    attach(plot)
    body.scrollTop=top
  }
  render()
  library.list().then(()=>{if(rack.isConnected&&stage.customFilters?.length&&initial!==library.items&&!rack.matches(':focus-within'))render()}).catch(e=>notify(e.message))
}
