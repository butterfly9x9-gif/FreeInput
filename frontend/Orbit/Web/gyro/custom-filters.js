// Build instruments only from the installed catalog, never from a profile.
const customFilters=(()=>{
  const library=parent.filterLibrary
  const expanded=new Set()
  const escape=value=>esc(value).replaceAll('"','&quot;')
  function tool(label,run,disabled=false){
    const b=document.createElement('button')
    b.type='button';b.textContent=label;b.disabled=disabled
    b.onclick=e=>{e.stopPropagation();run()}
    return b
  }
  function mount(body,r){
    const deck=body.querySelector('.filterdeck9')
    if(!deck||!library)return
    const stage=r.selected,m=r.stages[stage]
    const dimension=stage==='space'?3:2
    const path='stages.'+stage+'.customFilters'
    const chain=Array.isArray(m.customFilters)?m.customFilters.filter(v=>v&&typeof v.key==='string'):[]
    const rack=document.createElement('section')
    rack.className='customRack'
    deck.after(rack)
    const disabled=!m.on||stageDisabled(stage)
    function refresh(scroll=false){
      const top=body.scrollTop
      renderGyro()
      const b=$('.controlbody9')
      b.scrollTop=scroll?b.scrollHeight:top
    }
    function mutate(fn,scroll){
      const copy=structuredClone(chain)
      fn(copy);checkpoint();writeRig(path,copy);refresh(scroll)
    }
    const header=document.createElement('div')
    header.className='customHeading'
    header.innerHTML='<b>自定义滤波</b>'
    header.append(tool('＋ 添加滤波',async()=>{
      const item=await library.open({dimension,stage,chain})
      if(!rack.isConnected||rigState().stages[stage]!==m)return
      if(!item){refresh();return}
      const params=Object.fromEntries((item.parameters||[]).map(p=>[p.key,p.default]))
      mutate(entries=>entries.push({key:item.key,enabled:false,params}),true)
    },disabled))
    rack.append(header)
    chain.forEach((v,i)=>{
      const item=library.items.find(it=>it.key===v?.key&&it.dimensions.includes(dimension))
      const field=document.createElement('fieldset')
      field.disabled=disabled
      const head=document.createElement('div')
      head.className='customLine'
      function toggle(name,on,run,disabled=false){
        const box=document.createElement('span')
        box.innerHTML=rigToggle('',escape(name),on)
        const label=box.firstElementChild,input=label.querySelector('input')
        input.removeAttribute('data-rig')
        input.disabled=disabled
        input.onchange=e=>{e.stopPropagation();run(input.checked)}
        return label
      }
      const title=item?item.name+'  ·  '+item.version:'未安装 · '+(v?.key||'未知版本')
      const power=toggle(title,!!item&&v.enabled===true,enabled=>{
        if(enabled&&chain.filter(v=>v.enabled).length>=4){
          power.querySelector('input').checked=false
          return toast('每个阶段最多同时启用 4 个滤波器')
        }
        mutate(rows=>rows[i].enabled=enabled, enabled&&i===chain.length-1)
      },!item)
      power.classList.add('customPower')
      power.title=item?.description||'重新安装对应版本后可恢复'
      head.append(power)
      if(chain.length>1){
        for(const [label,step] of [['↑',-1],['↓',1]]){
          const b=tool(label,()=>mutate(rows=>rows.splice(i+step,0,...rows.splice(i,1))),!chain[i+step])
          b.title=step===1?'下移，稍后处理':'上移，优先处理'
          head.append(b)
        }
      }
      const remove=tool('×',()=>mutate(rows=>rows.splice(i,1)))
      remove.title='从本阶段移除，保留已安装文件';head.append(remove)
      field.append(head);rack.append(field)
      if(!item||!v.enabled)return
      const controls=document.createElement('div')
      controls.className='customParams'
      const id=stage+item.key
      const parameters=item.parameters||[]
      const change=(key,value)=>mutate(rows=>rows[i].params[key]=value)
      for(const p of parameters){
        if(p.advanced&&!expanded.has(id))continue
        if(!v.params||typeof v.params!=='object'||Array.isArray(v.params))v.params={}
        const key=p.key
        if(!Number.isFinite(v.params[key]))v.params[key]=p.default
        const value=v.params[key]
        const label=escape(p.label),unit=escape(p.unit||'')
        if(p.type==='toggle'){
          controls.append(toggle(p.label,value===1,on=>change(key,+on)))
        }else if(p.type==='choice'){
          const box=document.createElement('div')
          box.className='customChoices'
          box.innerHTML='<b>'+label+'</b>'
          for(const [j,title] of (p.options||['关闭','开启']).entries()){
            const b=tool(title,()=>change(key,j))
            b.setAttribute('aria-pressed',String(j===value));box.append(b)
          }
          controls.append(box)
        }else if(p.control==='slider'){
          const row=document.createElement('label');row.className='customSlider'
          row.innerHTML='<b>'+label+'</b><input type="range"><output></output>'
          const el=row.querySelector('input')
          Object.assign(el,{min:p.min,max:p.max,step:p.step||1,value})
          const display=()=>row.querySelector('output').textContent=el.value+' '+(p.unit||'')
          display()
          el.onpointerdown=()=>checkpoint()
          el.oninput=()=>{display();writeRig(path+'.'+i+'.params.'+key,+el.value)}
          el.onchange=()=>refresh()
          controls.append(row)
        }else{
          const markup=rigKnob(path+'.'+i+'.params.'+key,label,value,p.min,p.max,unit,p.step||1)
          controls.insertAdjacentHTML('beforeend',markup)
        }
      }
      if(controls.childElementCount)field.append(controls)
      if(parameters.some(p=>p.advanced))field.append(toggle('高级参数',expanded.has(id),()=>{
        if(expanded.has(id))expanded.delete(id);else expanded.add(id)
        refresh(expanded.has(id))
      }))
      if(stage==='flat'&&r.mode==='姿态'&&!item.dimensions.includes(1)){
        const p=document.createElement('p');p.textContent='此滤波器仅处理偏航和俯仰，横滚保持原值。';field.append(p)
      }
    })
  }
  if(library)library.list().then(()=>{
    if(document.querySelector('.customRack'))renderGyro()
  }).catch(e=>toast(e.message))
  return {mount}
})()
