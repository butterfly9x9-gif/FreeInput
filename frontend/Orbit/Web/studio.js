function popup(content){
  const d=document.createElement('dialog')
  d.className='studioDialog'
  d.innerHTML='<button type="button" class="dismiss" aria-label="关闭">×</button>'+content
  d.querySelector('.dismiss').onclick=()=>d.close()
  d.onclose=()=>d.remove()
  document.body.append(d)
  d.showModal()
  return d
}

// Render only the large readout on the pixel grid. Keep long names as readable text.
function pixelText(node,text,em,height,limit){
  if(node.dataset.value===text)return
  node.dataset.value=text
  const canvas=document.createElement('canvas')
  const ctx=canvas.getContext('2d')
  const font='bold '+em+'px '+'"Microsoft YaHei", sans-serif'
  ctx.font=font
  canvas.width=Math.ceil(ctx.measureText(text).width)+4
  canvas.height=em+6
  const width=Math.min(limit,canvas.width*height/canvas.height)
  if(width/canvas.width<1){
    node.textContent=text
    node.parentElement.style.setProperty('--size','25px')
    return
  }
  ctx.font=font
  ctx.textBaseline='middle'
  ctx.fillStyle='#191820'
  ctx.fillText(text,2,canvas.height/2)
  const image=ctx.getImageData(0,0,canvas.width,canvas.height)
  for(let i=3;i<image.data.length;i+=4)image.data[i]=image.data[i]>102?255:0
  ctx.putImageData(image,0,0)
  canvas.style.width=width+'px'
  canvas.textContent=text
  node.replaceChildren(canvas)
}
function paintReel(){
  const hub=$('#hub'),name=actionsView.primary(current)
  if(!hub.firstChild)hub.innerHTML='<button id="actionTitle" title="点击改名或删除"><strong></strong><span></span></button>'
  const button=hub.firstChild
  const items=actionsView.list()
  const index=actionsView.pinned?'':String(items.indexOf(current)+1).padStart(2,'0')+' / '+String(items.length).padStart(2,'0')
  pixelText(button.firstChild,name,26,76,320)
  button.lastChild.textContent=[actionsView.alias(current),index].filter(Boolean).join('  ')
  button.ariaLabel=name+'，点击改名或删除'
}

// Action indices also prefix the parameter keys saved by each profile and memory.
function removeAction(index){
  function shift(records){
    const next={}
    for(const [key,value] of Object.entries(records||{})){
      const m=/^(\d+)(\||$)/.exec(key)
      if(!m||+m[1]<index)next[key]=value
      else if(+m[1]>index)next[(+m[1]-1)+key.slice(m[1].length)]=value
    }
    return next
  }
  for(const p of db.profiles){
    const uid=db.actionIds?.[index]
    for(const layer of p.behaviorLayers||[])delete layer.rows[uid]
    delete p.gameNames?.[uid]
    for(const [word,id] of Object.entries(p.gameWords||{}))if(id===uid)delete p.gameWords[word]
    p.bindings=shift(p.bindings)
    p.params=shift(p.params)
  }
  db.history=shift(db.history)
  for(const h of Object.values(db.history))if(h.settings)h.settings=shift(h.settings)
  db.names.splice(index,1)
  delete db.aliases?.[db.actionIds[index]]
  delete db.libraryOutputs?.[db.actionIds[index]]
  delete db.layerSuggestions?.[db.actionIds[index]]
  db.actionIds?.splice(index,1)
  if(layers.current())layers.select(layers.current().id)
  if(!db.names.length){db.names.push('未命名行为');db.actionIds?.push(crypto.randomUUID())}
  current=Math.min(index,db.names.length-1)
}
function inlineName(anchor,value,apply,remove){
  const host=anchor.closest('dialog')||document.body
  const editor=document.createElement('div')
  editor.className='inlineName'
  quickPair.suspend()
  editor.innerHTML='<input autocomplete="off" aria-label="名称"><div class="nameCommands"><button data-save>保存</button><button data-cancel>取消</button>'+(remove?'<button data-del>删除行为</button>':'')+'</div><small role="status"></small>'
  const fields=document.createElement('div')
  fields.className='aliasFields'
  const alias=actionsView.aliasInput(fields,current),originalAlias=alias.value
  const buttons=editor.querySelector('.nameCommands')
  buttons.before(fields)
  if(remove&&layers.list().length){
    const manage=document.createElement('button')
    manage.type='button'
    manage.dataset.layers=''
    manage.textContent='操作层 · '+(layers.current()?.name||'基础层')+'　›'
    manage.onclick=()=>{
      const i=current
      if(input.value!==value||alias.value!==originalAlias){submit();if(editor.isConnected)return}
      else close()
      actionManager.manage(i)
    }
    buttons.before(manage)
  }
  host.append(editor)
  const input=editor.firstChild,r=(anchor.querySelector('strong')||anchor).getBoundingClientRect(),box=editor.getBoundingClientRect()
  anchor.style.visibility='hidden'
  editor.style.top=(Math.max(8,Math.min(innerHeight-box.height-48,r.top+r.height/2-input.offsetHeight*windowScale()/2-12))-box.top)/windowScale()+'px'
  function windowScale(){return box.width/editor.offsetWidth||1}
  editor.style.left=(Math.min(innerWidth-box.width-8,Math.max(8,r.left+(r.width-box.width)/2))-box.left)/windowScale()+'px'
  input.maxLength=remove?16:12
  input.value=value
  function close(){
    document.removeEventListener('pointerdown',outside,true)
    window.removeEventListener('resize',close)
    anchor.style.visibility=''
    editor.remove()
    quickPair.resume()
  }
  function submit(){
    const v=input.value.trim()
    if(!v||apply(v,alias.value)===false){editor.lastChild.textContent='请输入非空且不重复的名称';input.focus();return}
    close()
  }
  function outside(e){if(!editor.contains(e.target)){if(!input.disabled&&input.value.trim()&&(input.value.trim()!==value||alias.value!==originalAlias))submit();else close()}}
  document.addEventListener('pointerdown',outside,true)
  window.addEventListener('resize',close)
  editor.onkeydown=e=>{
    e.stopPropagation()
    if(e.isComposing)return
    if(e.key==='Escape'){e.preventDefault();close()}
    if(e.key==='Enter'&&e.target.matches('input')){e.preventDefault();submit()}
  }
  editor.onpointerdown=editor.onclick=e=>e.stopPropagation()
  editor.querySelector('[data-save]').onclick=submit
  editor.querySelector('[data-cancel]').onclick=close
  if(remove)editor.querySelector('[data-del]').onclick=()=>{
    buttons.innerHTML='<button data-del>确认删除</button><button>取消</button>'
    editor.lastChild.textContent=remove.warning
    input.disabled=alias.disabled=true
    buttons.firstChild.onclick=()=>{close();remove.run()}
    buttons.lastChild.onclick=close
    // The original button was replaced. Keep Escape inside the editor.
    buttons.lastChild.focus({preventScroll:true})
  }
  input.focus();input.select()
}
function editAction(anchor){
  const index=current
  const count=actionsView.usage(index).length
  function finish(){save();render();if(overlay.open)paintLibrary()}
  inlineName(anchor,actionsView.primary(index),(next,aliases)=>{
    if(actionsView.rename(index,next,aliases)===false)return false
    finish()
  },{
    warning:'将删除所有操作层中的该行为和记忆'+(count?'，\n并移除 '+count+' 个配置中的关联设置。':'。')+
      (db.names.length===1?'保留一个空白行为。':''),
    run:()=>{removeAction(index);finish()}
  })
}
