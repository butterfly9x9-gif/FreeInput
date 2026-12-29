// One draft per capture. All edits remain local until the player commits a batch.
const tableImport=(()=>{
  const bridge=window.chrome?.webview,type='capture-table'
  let batch=null,dialog=null,capturing=false
  const entry=document.getElementById('captureTable')
  entry.onclick=start
  function paintEntry(){
    const pending=batch?.owner===profile()&&batch.rows.length
    entry.querySelector('span').textContent=pending?'继续核对':'截取按键表'
    entry.title=pending?'打开上次未完成的按键表':'切回游戏后按 F'+(db.captureKey||8)+' 框选按键表'
  }
  const post=cmd=>bridge?.postMessage({type,cmd,id:batch.id,key:db.captureKey||8,count:batch.rows.length})
  const word=r=>JSON.stringify([r.group,actionsView.normalize(r.name)])
  const existing=r=>r.action?db.actionIds.indexOf(r.action):-1
  const label=id=>id?partLabel(id):'指定按键'
  function associate(r){
    const remembered=profile().gameWords?.[word(r)]
    const known=remembered?db.actionIds.indexOf(remembered):-1
    const ids=actionsView.lookup(r.name)
    if(known>=0&&(!ids.length||ids.includes(known)))r.action=remembered
    else if(known<0&&ids.length===1)r.action=db.actionIds[ids[0]]
    else if(ids.length||remembered)r.uncertain=true
    const ports=profile().bindings[existing(r)]?.out||[]
    r.port=ports.find(p=>r.out?.includes(p))||r.port
    r.recognitionUncertain=r.uncertain
    if(ports.length&&r.port&&!ports.includes(r.port))r.uncertain=true
    r.checked=!r.uncertain
    return r
  }
  function rebuild(){
    const previous=new Map(batch.rows.map(r=>[r.origin,r]))
    const raw=gameTable.pages(batch.shots)
    const sets=gameTable.directions(raw)
    for(const {members,port} of sets){
      const first=members[0]
      if(batch.expanded.has(first.origin)||members.some(m=>previous.get(m.origin)?.edited||actionsView.lookup(m.name).length))continue
      for(const m of members)if(m!==first)raw.splice(raw.indexOf(m),1)
      Object.assign(first,{raw:members.map(m=>m.raw).join(' / '),name:'移动',port,out:[port],members})
    }
    const seen=new Map()
    batch.rows=raw.map(row=>{
      const old=previous.get(row.origin)
      if(old?.edited||old?.done)return old
      const r=associate(row)
      const key=r.action||actionsView.normalize(r.name)
      if(seen.has(key)){
        const other=seen.get(key)
        r.uncertain=true;r.checked=false
        if(other.port!==r.port||other.group!==r.group){other.uncertain=true;other.checked=false}
      }
      seen.set(key,r)
      return r
    }).concat(batch.rows.filter(r=>!r.shot))
  }
  function begin(){
    batch={id:crypto.randomUUID(),owner:profile(),device:activeInput?.key,sequence:0,shots:[],rows:[],expanded:new Set()}
  }
  function start(){
    if(capturing)return
    if(!batch||batch.owner!==profile())begin()
    if(batch.rows.length)return preview()
    capture()
  }
  function capture(){
    if(!behaviorLink||!bridge)return preview()
    if(dialog?.open)dialog.close()
    if(overlay.open)overlay.close()
    batch.offset=batch.shots.at(-1)?.page??0
    capturing=true
    post('start')
  }
  function add(payload,page){
    const img=new Image()
    img.src='data:image/png;base64,'+payload.image
    batch.shots.push({...payload,img,index:batch.sequence++,page:page??batch.shots.length,width:payload.width||Math.max(1,...payload.rows.flat().map(c=>c.x+c.w))})
    batch.shots.sort((a,b)=>a.page-b.page)
    rebuild()
  }
  bridge?.addEventListener('message',({data})=>{
    if(!batch||data?.type!==type||batch.id!==data.id)return
    if(data.cmd==='page'){add(data.value.payload,batch.offset+data.value.page);post('count');return}
    capturing=false
    if(data.cmd==='preview'||data.cmd==='cancel'&&batch.rows.length)preview()
    else if(data.cmd==='cancel'){batch=null;paintEntry();quickPair.resume()}
  })
  function error(r){
    if(!r.name.trim())return '缺少行为名'
    if(r.action&&existing(r)<0)return '行为已删除'
    if(!r.action&&actionsView.lookup(r.name).length)return '请选择行为'
    if(!r.port&&!r.none)return '缺少按键'
    if(batch.libraryOnly)return ''
    const ports=profile().bindings[existing(r)]?.out||[]
    if(r.port&&ports.length&&!ports.includes(r.port)&&!ports.includes(r.replace))return '保留现有输出'
    if(r.port&&keyDirections.isGroup(r.port)&&layout().keyGroups?.some(g=>g!==r.port&&keyDirections.ports(g).some(k=>keyDirections.ports(r.port).includes(k))))return '方向组重叠'
    return ''
  }
  function unchanged(r){
    const i=existing(r)
    if(i<0)return false
    if(batch.libraryOnly)return !r.port||memory(i).out.includes(r.port)
    return (!r.port||profile().bindings[i]?.out.includes(r.port))&&profile().gameWords?.[word(r)]===r.action
  }
  function selected(){
    return batch.rows.filter(r=>r.checked&&!r.done&&!error(r)&&!unchanged(r))
  }
  function preview(){
    if(dialog?.open)return
    if(overlay.open)overlay.close()
    const d=dialog=document.createElement('dialog')
    d.className='studioDialog tableDialog'
    d.id='importKeys'
    d.innerHTML='<header><h3>导入按键表</h3><span></span><button data-dismiss>×</button></header>'+
      '<div class="tableTools"><select aria-label="导入到" data-destination><option>应用到本配置</option><option>只存入行为库</option></select><button data-more>＋ 继续截取</button><button data-pop>撤销上一屏</button><button data-new>＋ 补一行</button><label><input type="checkbox" data-only> 只看待核对</label></div>'+
      '<div class="line heading"><span></span><b>游戏原文</b><b>行为</b><b>输出</b></div><section></section>'+
      '<div class="proof"><canvas title="点击原图重新划分名称与按键列"></canvas><span></span></div>'+
      '<footer><span role="status"></span><button data-undo hidden>撤销导入</button><button data-view hidden>查看本配置</button><button data-confirm class="primary">确认导入</button></footer>'
    const q=s=>d.querySelector(s)
    q('header span').textContent=batch.owner.name
    q('[data-destination]').selectedIndex=batch.libraryOnly?1:0
    q('[data-destination]').onchange=e=>{
      batch.libraryOnly=e.target.selectedIndex===1
      for(const r of batch.rows){
        if(r.edited||r.done||r.recognitionUncertain||!r.port)continue
        const ports=profile().bindings[existing(r)]?.out
        if(ports?.length&&!ports.includes(r.port)){
          r.uncertain=!batch.libraryOnly
          r.checked=batch.libraryOnly
        }
      }
      paint()
    }
    q('[data-more]').disabled=!behaviorLink
    q('[data-more]').onclick=capture
    q('[data-pop]').onclick=()=>{batch.shots.pop();rebuild();paint()}
    q('[data-only]').onchange=()=>paint()
    q('[data-dismiss]').onclick=()=>{batch=null;d.close()}
    q('[data-new]').onclick=()=>{
      batch.rows.push({origin:crypto.randomUUID(),raw:'',name:'',group:'',labels:[],uncertain:true,edited:true})
      paint();q('section').lastElementChild.querySelector('input[type=text]').focus()
    }
    q('[data-confirm]').onclick=async()=>{
      const rows=selected()
      if(d.inert)return
      if(batch.owner!==profile()||batch.device!==activeInput?.key){
        q('footer span').textContent='手柄或配置已变更，请切回原配置'
        return
      }
      const seen=new Set()
      for(const row of rows){
        const id=row.action||actionsView.normalize(row.name)
        if(seen.has(id)){q('footer span').textContent='同一行为有多行，请保留一行或分别命名';return}
        seen.add(id)
      }
      if(!rows.length)return
      d.inert=true
      const applyLocal=async()=>{
        const before=mappingBatch.snap()
        for(const r of rows){
          const i=r.action?existing(r):actionsView.add(r.name.trim())
          if(batch.libraryOnly){
            if(r.port)mappingBatch.rememberOutput(i,r.port)
            continue
          }
          if(r.replace){
            const b=profile().bindings[i]
            b.out=b.out.filter(id=>id!==r.replace)
          }
          if(r.port){
            if(keyDirections.isGroup(r.port)){
              const groups=layout().keyGroups??=[]
              if(!groups.includes(r.port))groups.push(r.port)
            }
            mappingBatch.attach(i,'out',r.port)
          }
          for(const p of db.profiles)if(p===profile()||profile().libraryId&&p.libraryId===profile().libraryId)
            (p.gameWords??={})[word(r)]=db.actionIds[i]
          actionsView.matched(i,r.name)
        }
        return mappingBatch.commit(before)
      }
      const ok=behaviorLink?await mappingBatch.execute({
        op:'table',libraryOnly:!!batch.libraryOnly,directions:false,
        rows:rows.map(({name,action,port,replace,group,none})=>({name,action,port,replace,group,nameOnly:!!none,checked:true}))
      }):await applyLocal()
      if(ok){
        batch.last=rows
        for(const r of rows)r.done=true
      }
      d.inert=false
      render();paint()
      q('footer span').textContent=ok?(batch.libraryOnly?'已存入行为库 ':'已导入 ')+rows.length+' 项':'未保存，请检查配置'
      q('[data-view]').textContent=batch.libraryOnly?'查看行为库':'查看本配置'
      q('[data-view]').hidden=q('[data-undo]').hidden=!ok
    }
    q('[data-view]').onclick=()=>{
      const all=batch.libraryOnly
      d.close()
      if(!batch.rows.some(r=>!r.done&&!unchanged(r)))batch=null
      actionsView.scope(!all,true);changeMode('both')
    }
    q('[data-undo]').onclick=async()=>{
      if(!await mappingBatch.undo()){q('footer span').textContent='配置已变化，无法撤销';return}
      q('[data-view]').hidden=q('[data-undo]').hidden=true
      for(const r of batch.last)r.done=false
      paint()
    }
    function status(){
      const n=selected().length,review=batch.rows.filter(r=>!r.done&&(r.uncertain||error(r))).length
      const same=batch.rows.filter(r=>!r.done&&unchanged(r)).length
      q('footer span').textContent='已选 '+n+' 项　待核对 '+review+' 项'+(same?'　无变化 '+same+' 项':'')
      q('[data-confirm]').disabled=!n
      q('[data-confirm]').textContent=n?'导入 '+n+' 项':'确认导入'
      q('[data-pop]').disabled=!batch.shots.length||batch.rows.some(r=>r.done)
    }
    function proof(r){
      const canvas=q('canvas'),ctx=canvas.getContext('2d')
      const img=r.shot?.img,cell=r.cells?.[0]
      q('.proof span').textContent=[r.group,r.labels.join(' / ')].filter(Boolean).join(' · ')||'手动补充'
      canvas.hidden=!img
      if(!img)return
        if(!img.complete){img.onload=()=>proof(r);return}
        if(!img.naturalWidth){canvas.hidden=true;return}
      const top=Math.max(0,cell.y-5)
      canvas.width=img.width;canvas.height=cell.h+10
      ctx.drawImage(img,0,-top)
      canvas.onclick=e=>{
        if(r.done)return
        r.shot.split=e.offsetX*img.width/canvas.clientWidth
        rebuild();paint()
      }
    }
    function paint(){
      const body=q('section'),scroll=body.scrollTop
      body.replaceChildren()
      let first
      for(const r of batch.rows){
        if(q('[data-only]').checked&&(!r.uncertain&&!error(r)||r.done))continue
        first??=r
        const row=document.createElement('div')
        row.className='line'
        row.innerHTML='<input type="checkbox"><input type="text" aria-label="游戏原文"><select aria-label="行为"></select><div class="outputCell"><button class="pickKey"></button></div>'
        const [check,name,select,cell]=row.children
        const key=cell.firstChild
        check.disabled=!!unchanged(r)
        check.checked=!!r.checked&&!r.done&&!check.disabled;name.value=r.name;name.title=r.raw
        const special=r.action&&existing(r)>=0?profile().bindings[existing(r)]?.out||[]:[]
        select.add(new Option('＋ 新建行为',''))
        db.names.forEach((n,i)=>select.add(new Option(actionsView.title(i),db.actionIds[i])))
        if(r.action)select.value=r.action
        const accept=()=>{
          r.edited=true;r.uncertain=false;r.checked=check.checked=true
          row.classList.toggle('review',!!error(r));row.title=error(r)
          status()
        }
        check.onchange=()=>{r.checked=check.checked;r.edited=true;r.uncertain=false;status()}
        name.onchange=()=>{
          r.replace=null
          r.name=name.value.trim()
          const matches=actionsView.lookup(r.name)
          r.action=matches.length===1?db.actionIds[matches[0]]:null
          r.edited=true;r.checked=true;r.uncertain=matches.length>1
          if(r.uncertain)r.checked=false
          paint()
        }
        select.onchange=()=>{r.action=select.value||null;r.replace=null;accept();paint()}
        key.textContent=r.port?label(r.port):r.none?'只建行为':r.labels[0]||'指定按键'
        function pick(id){
          if(!id)return
          r.port=id;r.none=false;r.replace=null
          accept();paint()
        }
        key.onclick=()=>{
          key.textContent='请按键…';key.focus()
          key.onkeydown=e=>{e.preventDefault();e.stopPropagation();if(e.key==='Escape')paint();else pick(outputKey.keyboard(e))}
          key.onpointerdown=e=>{e.preventDefault();pick(outputKey.mouse(e))}
          key.onwheel=e=>{e.preventDefault();pick('鼠标 / 滚轮'+(e.deltaY<0?'上':'下'))}
          key.oncontextmenu=e=>e.preventDefault()
          key.onblur=()=>{key.onpointerdown=key.onkeydown=key.onwheel=null;key.textContent=r.port?label(r.port):'指定按键'}
        }
        function extra(title,click){
          const b=document.createElement('button')
          b.textContent=title;b.onclick=click;cell.append(b)
        }
        for(const id of r.out||[])if(id&&id!==r.port)extra(label(id),()=>pick(id))
        if(r.members)extra('展开',()=>{batch.expanded.add(r.origin);rebuild();paint()})
        if(!batch.libraryOnly&&special.length&&r.port&&!special.includes(r.port)){
          const replace=document.createElement('select')
          replace.add(new Option('保留原键',''))
          special.forEach(id=>replace.add(new Option('替换 '+label(id),id)))
          replace.value=r.replace||''
          replace.onchange=()=>{r.replace=replace.value;accept()}
          cell.append(replace)
        }
        row.classList.toggle('review',!!r.uncertain||!!error(r));row.title=error(r)
        row.onfocusin=row.onmouseenter=()=>proof(r)
        if(r.done){row.inert=true;row.classList.add('done')}
        body.append(row)
      }
      if(!first)body.textContent='没有待处理的行'
      else proof(first)
      body.scrollTop=scroll;status()
    }
    d.oncancel=e=>{if(d.inert)e.preventDefault()}
    d.onclose=()=>{d.remove();if(dialog===d)dialog=null;paintEntry()}
    document.body.append(d);d.showModal();paint()
  }
  return {start,preview,begin,add,paintEntry,get capturing(){return capturing},get draft(){return batch}}
})()
