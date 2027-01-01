// One draft per capture. All edits remain local until the player commits a batch.
const tableImport=(()=>{
  const bridge=window.chrome?.webview,type='capture-table'
  let batch=null,dialog=null,capturing=false
  const entry=document.getElementById('captureTable')
  entry.onclick=start
  function paintEntry(){
    const pending=batch?.owner===layers.base()&&batch.rows.length
    entry.querySelector('span').textContent=pending?'继续核对':'截取按键表'
    entry.title=pending?'打开上次未完成的按键表':'切回游戏后按 F'+(db.captureKey||8)+' 框选按键表'
  }
  const post=cmd=>bridge?.postMessage({type,cmd,id:batch.id,key:db.captureKey||8,count:batch.rows.length})
  const word=r=>JSON.stringify([r.group,actionsView.normalize(r.name)])
  const existing=r=>r.action?db.actionIds.indexOf(r.action):-1
  const destinations=()=>[...layers.list(),...batch.layers.filter(l=>!layers.list().some(s=>s.id===l.id))]
  function outputs(r){
    if(!r.action)return []
    if(!r.layer)return layers.base().bindings[existing(r)]?.out||[]
    const patch=layers.list().find(l=>l.id===r.layer)?.rows[r.action]
    return patch?.out||[]
  }
  const variants=r=>r.action&&r.port&&!batch.libraryOnly&&!outputs(r).includes(r.port)?
    bindingHistory.records(existing(r),'out',r.port,libraryKey(destinations().find(l=>l.id===r.layer))):[]
  function chosenVariant(r,records=variants(r)){
    if(r.variant!=null)return records.find(o=>o.variant===r.variant)
    const matches=bindingHistory.preferred(records)
    return matches.length===1?matches[0]:null
  }
  const label=id=>id?partLabel(id):'指定按键'
  function associate(r){
    r.layer??=batch.layer
    const remembered=profile().gameWords?.[word(r)]
    const known=remembered?db.actionIds.indexOf(remembered):-1
    const ids=actionsView.lookup(r.name)
    if(known>=0&&(!ids.length||ids.includes(known)))r.action=remembered
    else if(known<0&&ids.length===1)r.action=db.actionIds[ids[0]]
    else if(ids.length||remembered)r.uncertain=true
    const ports=outputs(r)
    r.port=ports.find(p=>r.out?.includes(p))||r.port
    r.recognitionUncertain=r.uncertain
    if(ports.length&&r.port&&!ports.includes(r.port))r.uncertain=true
    r.checked=!r.uncertain
    return r
  }
  const rowKey=r=>JSON.stringify([r.layer,r.action||actionsView.normalize(r.name)])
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
      const key=rowKey(r)
      if(seen.has(key)){
        const other=seen.get(key)
        other.duplicate=r.duplicate=true
        r.uncertain=true;r.checked=false
        if(other.port!==r.port||other.group!==r.group){other.uncertain=true;other.checked=false}
      }
      seen.set(key,r)
      return r
    }).concat(batch.rows.filter(r=>!r.shot||r.sharedCopy&&batch.shots.includes(r.shot)))
  }
  function begin(){
    batch={id:crypto.randomUUID(),owner:layers.base(),layer:layers.id(),layers:[],device:activeInput?.key,sequence:0,shots:[],rows:[],expanded:new Set()}
  }
  function start(){
    if(capturing)return
    if(!batch||batch.owner!==layers.base())begin()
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
    if(r.layer&&!destinations().some(l=>l.id===r.layer))return '操作层已删除，请重新选择'
    if(variants(r).length>1&&!chosenVariant(r))return '选择输出参数'
    const ports=outputs(r)
    if(r.port&&ports.length&&!ports.includes(r.port)&&!ports.includes(r.replace))return '保留现有输出'
    if(r.port&&keyDirections.isGroup(r.port)&&layout().keyGroups?.some(g=>g!==r.port&&keyDirections.ports(g).some(k=>keyDirections.ports(r.port).includes(k))))return '方向组重叠'
    return ''
  }
  function unchanged(r){
    const i=existing(r)
    if(i<0)return false
    if(batch.libraryOnly)return !r.port||bindingHistory.ports(i,libraryKey(layers.current())).out.includes(r.port)
    return (r.port?outputs(r).includes(r.port):!r.layer||layers.list().some(l=>l.id===r.layer&&l.rows[r.action]?.member))&&
      layers.base().gameWords?.[word(r)]===r.action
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
      '<div class="tableTools"><select aria-label="导入到" data-destination><option>应用到本配置</option><option>只存入当前层行为库</option></select><button data-more>＋ 继续截取</button><button data-pop>撤销上一屏</button><button data-new>＋ 补一行</button><label><input type="checkbox" data-only> 只看待核对</label></div>'+
      '<div class="line heading"><input type="checkbox" data-all aria-label="勾选可导入行"><b>游戏原文</b><b>行为</b><b>输出</b><div class="batchLayer"></div></div><section></section>'+
      '<div class="proof"><canvas title="点击原图重新划分名称与按键列"></canvas><span></span></div>'+
      '<footer><span role="status"></span><button data-undo hidden>撤销导入</button><button data-view hidden>查看本配置</button><button data-confirm class="primary">确认导入</button></footer>'
    const q=s=>d.querySelector(s)
    q('header span').textContent=batch.owner.name
    function layerSelector(r){
      const picker=document.createElement('select')
      picker.className='layerSelect'
      picker.ariaLabel=r?'操作层 · '+(r.name||'新行为'):'批量设置操作层'
      if(!r)picker.add(new Option('操作层 · 批量设置',''))
      const all=destinations()
      picker.add(new Option('基础层','base'))
      for(const l of all)picker.add(new Option(l.name,'layer:'+l.id))
      if(all.length)picker.add(new Option('共用到多层…','share'))
      if(all.length<16)picker.add(new Option('＋ 新建操作层','new'))
      const original=r?r.layer?'layer:'+r.layer:'base':''
      picker.value=original
      if(r&&picker.selectedIndex<0)picker.add(new Option('请选择操作层','',true,true))
      picker.onchange=()=>{
        const value=picker.value
        picker.value=original
        if(!value)return
        const targets=r?[r]:batch.rows.filter(row=>row.checked&&!row.done&&!unchanged(row))
        function assign(id){
          for(const item of targets){
            item.layer=id;item.replace=null;item.variant=null;item.edited=true
            if(r){item.checked=true;item.uncertain=false}
          }
          // The OCR reader flagged both rows when one name had two keys.
          // Once split, clear only that warning, never a user's own choice.
          for(const row of batch.rows){
            if(!row.duplicate||row.edited||row.done||row.recognitionUncertain||error(row))continue
            if(!batch.rows.some(other=>other!==row&&rowKey(other)===rowKey(row))){
              row.duplicate=false;row.uncertain=false;row.checked=true
            }
          }
          paint()
        }
        if(value==='share'){
          return actionManager.chooseLayers(all,r?[r.layer]:[batch.layer],ids=>{
            for(const item of targets){
              const offset=batch.rows.indexOf(item)
              const copies=ids.map((layer,n)=>({...item,layer,edited:true,checked:true,
                origin:n?crypto.randomUUID():item.origin,sharedCopy:!!n||!!item.sharedCopy,
                variant:null,replace:null,uncertain:r?false:item.uncertain}))
              batch.rows.splice(offset,1,...copies)
            }
            paint()
          })
        }
        if(value==='new'){
          layerUI.createDraft(picker,batch.layers,layer=>{
            batch.layers.push(layer)
            assign(layer.id)
          })
        }else assign(value==='base'?'':value.slice(6))
      }
      return picker
    }
    q('[data-all]').onchange=e=>{
      for(const row of batch.rows)if(!row.done&&!unchanged(row)&&
        (!q('[data-only]').checked||row.uncertain||error(row))){
        row.checked=e.target.checked;row.edited=true
      }
      paint()
    }
    q('[data-destination]').selectedIndex=batch.libraryOnly?1:0
    q('[data-destination]').onchange=e=>{
      batch.libraryOnly=e.target.selectedIndex===1
      for(const r of batch.rows){
        if(r.edited||r.done||r.recognitionUncertain||!r.port)continue
        const ports=outputs(r)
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
      batch.rows.push({layer:batch.layer,origin:crypto.randomUUID(),raw:'',name:'',group:'',labels:[],uncertain:true,edited:true})
      paint();q('section').lastElementChild.querySelector('input[type=text]').focus()
    }
    q('[data-confirm]').onclick=async()=>{
      const rows=selected()
      if(d.inert)return
      if(batch.owner!==layers.base()||batch.device!==activeInput?.key){
        q('footer span').textContent='手柄或配置已变更，请切回原配置'
        return
      }
      const seen=new Set()
      for(const row of rows){
        const id=batch.libraryOnly?row.action||actionsView.normalize(row.name):rowKey(row)
        if(seen.has(id)){q('footer span').textContent='同一操作层内行为重复，请调整操作层或取消勾选';return}
        seen.add(id)
      }
      if(!rows.length)return
      const pendingLayers=batch.libraryOnly?[]:batch.layers.filter(l=>!layers.list().some(x=>x.id===l.id)&&rows.some(r=>r.layer===l.id))
      d.inert=true
      const applyLocal=async()=>{
        const before=mappingBatch.snap()
        const original=layers.id()
        if(pendingLayers.length)(layers.base().behaviorLayers??=[]).unshift(...structuredClone(pendingLayers).reverse())
        for(const r of rows){
          const i=r.action?existing(r):actionsView.lookup(r.name)[0]??actionsView.add(r.name.trim())
          if(batch.libraryOnly){
            if(r.port)mappingBatch.rememberOutput(i,r.port)
            continue
          }
          layers.select(r.layer)
          if(r.layer){
            layers.include(db.actionIds[i])
            if(!outputs(r).length&&r.port)profile().bindings[i].out=[]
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
            mappingBatch.attach(i,'out',r.port,chosenVariant(r)?.settings)
          }
          layers.collect()
          for(const p of db.profiles)if(p===layers.base()||profile().libraryId&&p.libraryId===profile().libraryId)
            (p.gameWords??={})[word(r)]=db.actionIds[i]
          actionsView.matched(i,r.name)
        }
        layers.select(original)
        return mappingBatch.commit(before)
      }
      const ok=behaviorLink?await mappingBatch.execute({
        op:'table',libraryOnly:!!batch.libraryOnly,directions:false,layer:batch.layer,
        layers:pendingLayers,
        rows:rows.map(({name,action,port,replace,group,none,layer,variant})=>({
          name,action,port,replace,group,nameOnly:!!none,checked:true,
          ...(!batch.libraryOnly?{layer,variant}:{} )
        }))
      }):await applyLocal()
      if(ok){
        batch.last=rows
        for(const r of rows)r.done=true
        if(!batch.libraryOnly)for(const r of batch.rows)if(!r.done&&!r.action){
          const ids=actionsView.lookup(r.name)
          if(ids.length===1)r.action=db.actionIds[ids[0]]
        }
      }
      d.inert=false
      render();paint()
      q('footer span').textContent=ok?(batch.libraryOnly?'已存入行为库 ':'已导入 ')+rows.length+' 项':'未保存，请检查配置'
      q('[data-view]').textContent=batch.libraryOnly?'查看行为库':'查看本配置'
      q('[data-view]').hidden=q('[data-undo]').hidden=!ok
    }
    q('[data-view]').onclick=()=>{
      const all=batch.libraryOnly
      const target=new Set(batch.last.map(r=>r.layer))
      if(!all&&target.size===1)layers.select(batch.last[0].layer)
      d.close()
      if(!batch.rows.some(r=>!r.done&&!unchanged(r)))batch=null
      actionsView.scope(!all,true);changeMode('both')
    }
    q('[data-undo]').onclick=async()=>{
      if(!await mappingBatch.undo()){q('footer span').textContent='配置已变化，无法撤销';return}
      q('[data-view]').hidden=q('[data-undo]').hidden=true
      for(const r of batch.last)r.done=false
      for(const r of batch.rows)if(r.action&&existing(r)<0)r.action=null
      paint()
    }
    function status(){
      const n=selected().length,review=batch.rows.filter(r=>!r.done&&(r.uncertain||error(r))).length
      const same=batch.rows.filter(r=>!r.done&&unchanged(r)).length
      q('footer span').textContent='已选 '+n+' 项　待核对 '+review+' 项'+(same?'　无变化 '+same+' 项':'')
      const checked=batch.rows.filter(r=>!r.done&&r.checked&&!unchanged(r))
      const all=q('[data-all]')
      all.checked=checked.length>0&&checked.length===batch.rows.filter(r=>!r.done&&!unchanged(r)).length
      all.indeterminate=!!checked.length&&!all.checked
      const bulk=q('.batchLayer select')
      if(bulk)bulk.disabled=!checked.length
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
      d.classList.toggle('withLayers',!batch.libraryOnly)
      q('.batchLayer').replaceChildren(...(batch.libraryOnly?[]:[layerSelector()]))
      let first
      for(const r of batch.rows){
        if(q('[data-only]').checked&&(!r.uncertain&&!error(r)||r.done))continue
        first??=r
        const row=document.createElement('div')
        row.className='line'
        row.innerHTML='<input type="checkbox"><input type="text" aria-label="游戏原文"><select aria-label="行为"></select><div class="outputCell"><button class="pickKey"></button></div>'
        const [check,name,select,cell]=row.children
        if(!batch.libraryOnly)row.append(layerSelector(r))
        const key=cell.firstChild
        check.disabled=!!unchanged(r)
        check.checked=!!r.checked&&!r.done&&!check.disabled;name.value=r.name;name.title=r.raw
        const special=outputs(r)
        const shared=!r.action&&!batch.libraryOnly&&batch.rows.some(other=>other!==r&&
          other.layer!==r.layer&&!other.action&&actionsView.normalize(other.name)===actionsView.normalize(r.name))
        select.add(new Option(shared?'＋ 跨层共用新行为':'＋ 新建行为',''))
        db.names.forEach((n,i)=>select.add(new Option(actionsView.title(i),db.actionIds[i])))
        if(r.action)select.value=r.action
        const accept=()=>{
          r.edited=true;r.uncertain=false;r.checked=check.checked=true
          row.classList.toggle('review',!!error(r));row.title=error(r)
          status()
        }
        check.onchange=()=>{
          r.checked=check.checked;r.edited=true;r.uncertain=false
          row.classList.toggle('review',!!error(r));row.title=error(r)
          status()
        }
        name.onchange=()=>{
          r.replace=null;r.variant=null
          r.name=name.value.trim()
          const matches=actionsView.lookup(r.name)
          r.action=matches.length===1?db.actionIds[matches[0]]:null
          r.edited=true;r.checked=true;r.uncertain=matches.length>1
          if(r.uncertain)r.checked=false
          paint()
        }
        select.onchange=()=>{r.action=select.value||null;r.replace=null;r.variant=null;accept();paint()}
        key.textContent=r.port?label(r.port):r.none?'只建行为':r.labels[0]||'指定按键'
        function pick(id){
          if(!id)return
          r.port=id;r.none=false;r.replace=null;r.variant=null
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
        const options=variants(r)
        if(options.length>1){
          const param=document.createElement('select')
          param.ariaLabel='输出参数'
          param.add(new Option('选择参数',''))
          bindingHistory.labels('out',options,existing(r)).forEach(
            (text,i)=>param.add(new Option(text,String(options[i].variant))))
          param.value=chosenVariant(r,options)?.variant??''
          param.onchange=()=>{
            r.variant=param.value===''?null:+param.value
            param.value=chosenVariant(r,options)?.variant??''
            accept()
          }
          cell.append(param)
        }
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
