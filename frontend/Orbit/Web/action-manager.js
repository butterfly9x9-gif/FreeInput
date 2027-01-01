// UI only. Native assignment owns reservation, materialization and any recall.
// Never stage a layer transfer by editing two halves of a browser draft.
const actionManager=(()=>{
  const title=l=>l?.name||'基础层'
  const key=l=>l?.id||''
  const member=(l,i)=>layerMember(layers.base(),l,i,db.actionIds[i])
  const all=()=>[null,...layers.list()]
  const activeDialog=()=>document.querySelector('dialog.actionManager[open]')
  const label=s=>escapeText(s)
  function open(heading){
    const owner=layers.base(),layer=layers.id()
    const d=document.createElement('dialog')
    d.className='fiLayers actionManager'
    d.innerHTML='<header><strong></strong><button data-close aria-label="关闭">×</button></header><main></main><small role="status"></small>'
    const q=s=>d.querySelector(s)
    q('strong').textContent=heading
    q('[data-close]').onclick=()=>d.close()
    d.onkeydown=e=>e.stopPropagation()
    d.onclose=()=>{
      d.remove()
      if(detail.open&&!actionsView.list().length&&!activeDialog())detail.querySelector('#back')?.click()
    }
    document.body.append(d)
    d.showModal()
    const note=text=>q('[role=status]').textContent=text
    async function apply(operation,select){
      if(d.inert||!d.open||layers.base()!==owner||layers.id()!==layer)return
      d.inert=true
      note('')
      try{
        if(!behaviorLink){
          if(operation.op!=='create')return note('请在桌面版中管理跨层映射')
          const index=actionsView.rename(null,operation.name,operation.aliases.join('，'))
          if(index===false)return note('已有同名行为，请从已有行为中添加')
          actionsView.selectNew(index)
        }else{
          if(!await behaviorLink.drain())return note('参数尚未保存，请重试')
          const ack=await behaviorLink.execute(operation)
          if(!ack)return note('未应用。请检查目标层的已有绑定和共用参数。')
          if(select)current=db.actionIds.indexOf(select)
        }
        d.close()
        actionsView.scope(true)
        if(overlay.open)paintLibrary()
      }finally{d.inert=false}
    }
    return {d,q,body:q('main'),note,apply}
  }
  function add(existing=false){
    if(activeDialog())return
    const target=layers.current()
    const {q,body,note,apply}=open('添加行为 · '+title(target))
    body.innerHTML='<nav><button data-new>新建行为</button><button data-existing>已有行为</button></nav>'+
      '<form><label>名称<input name="action" required maxlength="16" placeholder="行为名称" autocomplete="off"></label><div class="aliasFields"></div>'+
      '<footer><button type="submit">创建</button></footer></form>'+
      '<div class="existing"><div class="source"><select aria-label="来源操作层"></select><input type="search" placeholder="搜索名称或别名" aria-label="搜索行为"></div>'+
      '<section class="layerList"></section><label class="bring"><input type="checkbox"> 带入当前映射</label>'+
      '<footer><small></small><button data-move>移动到本层</button><button data-share data-confirm>共用到本层</button></footer></div>'
    const alias=actionsView.aliasInput(q('.aliasFields'))
    const form=q('form'),name=form.elements.action
    form.onsubmit=e=>{
      e.preventDefault()
      const text=name.value.trim()
      if(!text)return note('请填写行为名称')
      if(db.names.some((_,i)=>actionsView.normalize(actionsView.primary(i))===actionsView.normalize(actionsView.parts(text)[0]||''))){
        return note('已有同名行为，请从已有行为中添加')
      }
      const id=crypto.randomUUID()
      const aliases=[...new Set(alias.value.split(/[,，、／/]/).map(v=>v.trim()).filter(Boolean))]
      apply({op:'create',id,name:text,aliases,layer:key(target)},id)
    }
    const select=q('select'),search=q('[type=search]'),list=q('section'),carry=q('.bring input')
    const sources=all().filter(l=>key(l)!==key(target))
    for(const l of sources)select.add(new Option(title(l),key(l)))
    select.add(new Option('全部行为库','*'))
    const chosen=new Set()
    const source=()=>sources.find(l=>key(l)===select.value)
    const available=i=>!member(target,i)&&!target?.rows[db.actionIds[i]]
    function update(){
      const local=select.value!=='*'&&[...chosen].every(i=>member(source(),i))
      q('.existing footer small').textContent='已选 '+chosen.size+' 项'
      q('[data-share]').disabled=!chosen.size
      q('[data-share]').textContent=select.value==='*'?'加入本层':'共用到本层'
      q('[data-move]').hidden=select.value==='*'
      q('[data-move]').disabled=!chosen.size||!local
      q('.bring').hidden=!source()||![...chosen].some(i=>member(source(),i))
    }
    function paint(){
      const from=source(),text=actionsView.normalize(search.value)
      const items=from===undefined?db.names.map((_,i)=>i):layerCatalog(db,layers,from).all
      list.replaceChildren()
      for(const i of items){
        if(!available(i)||!actionsView.names(i).some(s=>actionsView.normalize(s).includes(text)))continue
        const b=document.createElement('button')
        b.type='button'
        b.dataset.item=db.actionIds[i]
        b.ariaPressed=chosen.has(i)
        const row=layers.base().bindings[i],patch=from?.rows[db.actionIds[i]]
        const pair=['in','out'].map(s=>(patch?.[s]??row?.[s]??[]).map(partLabel).join('、')||'—')
        const detail=from===undefined?all().filter(l=>member(l,i)).map(title).join('、'):
          member(from,i)?pair.join(' → '):'行为库'
        b.innerHTML='<i></i><b>'+label(actionsView.title(i))+'</b><small>'+label(detail)+'</small>'
        b.title=actionsView.title(i)+'　'+detail
        b.onclick=()=>{
          if(chosen.has(i))chosen.delete(i);else chosen.add(i)
          b.ariaPressed=chosen.has(i);update()
        }
        list.append(b)
      }
      if(!list.children.length)list.innerHTML='<p>'+(text?'没有匹配的行为':'没有可添加的行为')+'</p>'
      update()
    }
    search.oninput=paint
    select.onchange=()=>{chosen.clear();carry.checked=false;paint()}
    function assign(mode){
      const actions=[...chosen].map(i=>db.actionIds[i])
      const from=source(),library=from===undefined
      apply({op:'assign',mode,from:key(from),targets:[key(target)],actions,
        library,carry:!library&&(!from||carry.checked)},actions[0])
    }
    q('[data-share]').onclick=()=>assign('share')
    q('[data-move]').onclick=()=>assign('move')
    function tab(useExisting){
      note('')
      form.hidden=useExisting;q('.existing').hidden=!useExisting
      q('[data-existing]').ariaPressed=useExisting
      q('[data-new]').ariaPressed=!useExisting
      if(useExisting){paint();search.focus()}else name.focus()
    }
    q('[data-new]').onclick=()=>tab(false)
    q('[data-existing]').onclick=()=>tab(true)
    tab(existing&&!!behaviorLink)
  }
  function manage(i){
    const origin=layers.current(),id=db.actionIds[i],local=member(origin,i)
    const {q,body,apply}=open('操作层 · '+actionsView.title(i))
    body.innerHTML='<section class="layerList"></section><label class="bring"><input type="checkbox"> 带入当前映射</label>'+
      '<p></p><footer><button data-remove>从本层移除</button><button data-move>移动</button><button data-share data-confirm>共用</button></footer>'
    const chosen=new Set(),carry=q('input')
    q('.bring').hidden=!origin||!local
    q('[data-remove]').hidden=!local
    function update(){
      q('[data-move]').disabled=!local||chosen.size!==1
      q('[data-share]').disabled=!chosen.size
      q('p').textContent=chosen.size?'移动会带走本层映射。共用优先采用目标层自己的记忆。':'选择一个层移动，或选择多个层共用。'
    }
    for(const l of all()){
      const b=document.createElement('button')
      b.dataset.target=key(l)
      const here=key(l)===key(origin)
      b.disabled=here||member(l,i)||!!l?.rows[id]
      b.dataset.current=here
      b.ariaPressed=!here&&member(l,i)
      b.innerHTML='<i></i><b>'+label(title(l))+'</b><small>'+(here?'当前层':b.disabled?'已设置':'')+'</small>'
      b.onclick=()=>{
        if(chosen.has(key(l)))chosen.delete(key(l));else chosen.add(key(l))
        b.ariaPressed=chosen.has(key(l));update()
      }
      q('section').append(b)
    }
    update()
    const submit=mode=>apply({op:'assign',mode,from:key(origin),actions:[id],
      targets:mode==='remove'?[]:[...chosen],carry:local&&(!origin||carry.checked)})
    q('[data-share]').onclick=()=>submit('share')
    q('[data-move]').onclick=()=>submit('move')
    q('[data-remove]').onclick=()=>{
      q('p').textContent='移除本层的映射，保留历史记忆和其他层的设置。'
      q('footer').innerHTML='<button data-cancel>取消</button><button data-confirm>确认移除</button>'
      q('[data-cancel]').onclick=()=>q('[data-close]').click()
      q('[data-confirm]').onclick=()=>submit('remove')
    }
  }
  function chooseLayers(options,initial,done){
    const {q,body,d}=open('选择操作层')
    const checked=new Set(initial)
    body.innerHTML='<section class="layerList"></section><p>每层生成一行，可以分别修改输出和参数。</p><footer><button data-confirm>确定</button></footer>'
    for(const l of [null,...options]){
      const b=document.createElement('button')
      b.dataset.target=key(l)
      b.innerHTML='<i></i><b>'+label(title(l))+'</b>'
      b.ariaPressed=checked.has(key(l))
      b.onclick=()=>{
        if(checked.has(key(l)))checked.delete(key(l));else checked.add(key(l))
        b.ariaPressed=checked.has(key(l))
        q('[data-confirm]').disabled=!checked.size
      }
      q('section').append(b)
    }
    q('[data-confirm]').onclick=()=>{d.close();done([...checked])}
  }
  return {add,manage,chooseLayers}
})()
