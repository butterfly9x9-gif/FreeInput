// Both entry points edit the same profile-scoped layer. The chip shows the
// editing context. Activating hardware never navigates the user's editor.
const layerUI=(()=>{
  const icon='<svg width="20" height="20" viewBox="0 0 20 20" aria-hidden="true" shape-rendering="crispEdges"><path fill="currentColor" d="M8 1h4v2h4v2h3v2h-3v2h-4v2H8V9H4V7H1V5h3V3h4zM1 9h3v2h4v2h4v-2h4V9h3v3h-3v2h-4v2H8v-2H4v-2H1zM1 14h3v2h4v2h4v-2h4v-2h3v2h-3v2h-4v2H8v-2H4v-2H1z"/></svg>'
  const gateName=layerConditions.summary
  let switching=false
  async function turn(button,step){
    if(switching||!layers.list().length)return
    switching=true
    try{
      const base=layers.base(),was=layers.id()
      const saved=behaviorLink?await behaviorLink.drain():await detail.flushGyro?.()
      if(saved===false)return mappingChip.notice('参数尚未保存，请重试',{})
      if(base!==layers.base()||was!==layers.id()||!button.isConnected)return
      padDefaults.leave()
      layers.collect()
      const ids=['',...layers.list().map(l=>l.id)]
      layers.select(ids[(ids.indexOf(was)+step+ids.length)%ids.length])
      render()
    }finally{switching=false}
  }
  function installArrows(nav){
    for(const step of [-1,1]){
      const arrow=document.createElement('button')
      arrow.type='button'
      arrow.dataset.step=step
      arrow.innerHTML='<span class="fiLayerCap" aria-hidden="true">'+(step<0?'‹':'›')+'</span>'
      arrow.ariaLabel=step<0?'上一个操作层':'下一个操作层'
      arrow.title=arrow.ariaLabel
      arrow.onclick=()=>turn(arrow,step)
      if(step<0)nav.prepend(arrow)
      else nav.append(arrow)
    }
  }
  function paint(){
    const selected=layers.current()
    for(const button of document.querySelectorAll('.fiLayerKey')){
      const title=selected?.name||'基础层'
      const nav=button.parentElement
      if(!nav.querySelector('[data-step]'))installArrows(nav)
      for(const arrow of nav.querySelectorAll('[data-step]'))arrow.disabled=!layers.list().length
      nav.dataset.custom=!!selected
      if(button.textContent!==title)button.innerHTML='<span class="fiLayerCap">'+icon+'<b>'+escapeText(title)+'</b></span>'
      button.title='管理操作层 · '+title+(selected?' · '+gateName(selected):' · 点击新建操作层')
      button.ariaLabel=button.title
      button.onclick=()=>open(button)
    }
  }
  function attach(){
    const host=detail.querySelector('.gyroDesk')
    if(!host)return
    host.insertAdjacentHTML('beforeend','<div class="fiLayerNav"><button type="button" class="fiLayerKey" aria-haspopup="dialog"></button></div>')
    paint()
  }
  async function open(button,draft=null){
    const base=layers.base()
    // Finish pending edits before changing layers.
    const saved=behaviorLink?await behaviorLink.drain():await detail.flushGyro?.()
    if(saved===false)return mappingChip.notice('参数尚未保存，请重试',{})
    if(base!==layers.base()||!button.isConnected)return
    layers.collect()
    const selected=layers.current()
    const dialog=document.createElement('dialog')
    dialog.className='fiLayers'
    dialog.ariaLabel='操作层'
    document.body.append(dialog)
    const get=s=>dialog.querySelector(s)
    const click=(s,fn)=>{get(s).onclick=fn}
    function header(title){
      return '<header>'+icon+'<strong>'+title+'</strong><button type="button" data-close aria-label="关闭">×</button></header>'
    }
    function show(markup){
      dialog.classList.toggle("editing",markup.includes("gateEditor"))
      dialog.innerHTML=markup
      click('[data-close]',()=>dialog.close())
      if(!dialog.open)dialog.showModal()
    }
    function apply(id,update){
      if(base!==layers.base())return dialog.close()
      const creating=id&&!layers.list().some(l=>l.id===id)
      padDefaults.leave()
      update?.()
      layers.select(id)
      dialog.close()
      if(creating){save();render();actionManager.add(true);return}
      if(update)save()
      render()
    }
    function list(){
      const all=layers.list()
      let html=header('管理操作层')+'<section class="layerList">'
      html+='<p>左右箭头切换编辑层。运行时，满足条件的操作层同时生效。没有其他层生效时，才使用基础层。</p>'
      for(const [i,l] of all.entries()){
        html+='<div><button data-edit="'+i+'" aria-label="编辑 '+escapeText(l.name)+'" data-current="'+(l===selected)+'"><i></i><b>'+escapeText(l.name)+'</b><small>'+escapeText(gateName(l))+'</small>编辑</button></div>'
      }
      html+='</section>'
      if(selected){
        html+='<aside><button type="button" class="outputSwitch" role="switch" aria-checked="false" data-base><i></i>显示基础层</button><small>仅供对照</small></aside>'+
          '<section class="layerReference" hidden aria-label="基础层映射"></section>'
      }
      html+='<footer><button data-add '+(all.length>=16?'disabled':'')+'>＋ 新建操作层</button></footer>'
      show(html)
      dialog.querySelectorAll('[data-edit]').forEach(b=>b.onclick=()=>form(all[+b.dataset.edit]))
      if(selected)click('[data-base]',()=>{
        const panel=get('.layerReference')
        panel.hidden=!panel.hidden
        get('[data-base]').setAttribute('aria-checked',String(!panel.hidden))
        if(panel.hidden||panel.childElementCount)return
        for(const [i,row] of Object.entries(base.bindings)){
          if(!row.in?.length&&!row.out?.length)continue
          const ports=side=>(row[side]||[]).map(id=>portText(side,id,+i,base.params[i+'|'+side+'|'+id]||{})).join('、')||'—'
          const line=document.createElement('div')
          const title=document.createElement('b'),pair=document.createElement('small')
          title.textContent=db.names[i]
          pair.textContent=ports('in')+' → '+ports('out')
          line.append(title,pair)
          panel.append(line)
        }
        if(!panel.childElementCount)panel.textContent='基础层暂无映射'
      })
      click('[data-add]',()=>form())
    }
    function form(initial){
      const all=draft?[...layers.list(),...draft.layers]:layers.list()
      const fields=header(initial?'编辑操作层':'新建操作层')+
        '<form><div class="gateMeta"><label>名称<input maxlength="14" name="name" autocomplete="off" value="'+escapeText(initial?.name||'')+'"></label>'+
        (initial&&all.length>1?'<label>显示顺序<select name="order">'+all.map((_,i)=>'<option value="'+i+'">第 '+(i+1)+' 位'+'</option>').join('')+'</select></label>':'')+
        '</div><div class="gateEditor"></div>'+
        '<footer>'+(initial?'<button type="button" data-remove>删除</button>':'')+'<button type="button" data-back>取消</button><button type="submit">'+(initial?'完成':draft?'添加到按键表':'创建并编辑')+'</button></footer></form>'
      show(fields)
      const f=get('form'),c=f.elements
      const validate=layerConditions.edit(f,initial)
      if(c.order)c.order.value=all.indexOf(initial)
      c.name.oninput=()=>c.name.setCustomValidity('')
      click('[data-back]',draft?()=>dialog.close():list)
      if(initial)click('[data-remove]',()=>{
        show(header('删除操作层')+'<p>删除「'+escapeText(initial.name)+'」和本层的调整？基础层会保留。</p><footer><button data-back>取消</button><button data-confirm>确认删除</button></footer>')
        click('[data-back]',list)
        click('[data-confirm]',()=>apply(initial===selected?null:selected?.id,()=>all.splice(all.indexOf(initial),1)))
      })
      f.onsubmit=e=>{
        e.preventDefault()
        const name=c.name.value.trim()||c.name.placeholder
        if(name==='基础层'||all.some(l=>l!==initial&&l.name===name)){
          c.name.setCustomValidity('请换一个名称');c.name.reportValidity();return
        }
        const conditions=validate()
        if(!conditions)return
        const layer={...initial,id:initial?.id||crypto.randomUUID(),name,conditions,rows:initial?.rows||{}}
        const previous=initial||db.profiles.flatMap(p=>p.behaviorLayers||[]).find(l=>l.name===name)
        if(previous)layer.libraryKey=libraryKey(previous)
        if(all.some(l=>l!==initial&&libraryKey(l)===libraryKey(layer)))layer.libraryKey=layer.id
        for(const key of ['mode','port','threshold'])delete layer[key]
        if(draft){
          dialog.close()
          draft.add(layer)
          return
        }
        apply(layer.id,()=>{
          if(initial)all.splice(all.indexOf(initial),1)
          all.splice(c.order?+c.order.value:0,0,layer)
          base.behaviorLayers=all
        })
      }
    }
    dialog.onclose=()=>dialog.remove()
    dialog.onkeydown=e=>e.stopPropagation()
    dialog.onclick=e=>{if(e.target===dialog)dialog.close()}
    if(draft)form()
    else list()
  }
  return {paint,attach,createDraft:(button,layers,add)=>open(button,{layers,add})}
})()
