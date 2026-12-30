// File pickers only exchange the portable profile document. The native
// workspace assigns identities and applies all changes in one transaction.
const profileLibrary=(()=>{
  const topic='freeinput-profile-file'
  const icons={
    rename:'M11 1H13V2H14V3H15V5H13V7H11V9H9V11H7V13H5V15H1V11H3V9H5V7H7V5H9V3H11Z',
    import:'M7 1H9V7H12V9H10V11H6V9H4V7H7Z M1 10H3V13H13V10H15V15H1Z',
    export:'M7 1H9V3H11V5H13V7H9V11H7V7H3V5H5V3H7Z M1 10H3V13H13V10H15V15H1Z',
    delete:'M5 1H11V3H15V5H1V3H5Z M3 6H5V13H11V6H13V15H3Z M7 6H9V12H7Z'
  }
  function button(op,text,title){
    return '<button data-profile-action="'+op+'" title="'+title+'"><svg class="pixel" viewBox="0 0 16 16" aria-hidden="true"><path d="'+icons[op]+'"/></svg>'+text+'</button>'
  }
  function tools(count){
    if(!behaviorLink)return ''
    return '<div class="profileCommands">'+button('rename','改名',count>1?'重命名此配置的全部手柄版本':'重命名配置')+button('export','导出',count>1?'导出此配置的全部手柄版本':'导出配置')+
      button('delete','删除','删除配置')+'</div>'
  }
  function sidebar(){
    return '<aside><h3>我的配置</h3><div class="profileAdd"><button data-create="profile">＋ 新建配置</button>'+
      (behaviorLink?button('import','导入','从文件导入配置'):'')+'</div>'+
      '<div class="profileList">'+deviceLibrary.sidebar()+'</div><div role="status" class="profileFeedback"></div></aside>'
  }
  function pick(operation,params={}){
    const bridge=window.chrome.webview,id=crypto.randomUUID()
    return new Promise((resolve,reject)=>{
      const receive=({data})=>{
        if(data?.type!==topic||data.id!==id)return
        bridge.removeEventListener('message',receive)
        if(data.error)reject(Error(data.error))
        else resolve(data)
      }
      bridge.addEventListener('message',receive)
      bridge.postMessage({type:topic,id,operation,...params})
    })
  }
  function confirmRemoval(p){
    const items=deviceLibrary.variants(p),multiple=items.length>1
    const dialog=popup('<b>删除配置「'+escapeText(p.name)+'」</b>'+
      (multiple?'<label><input type="checkbox">删除全部 '+items.length+' 个手柄版本</label>':'')+
      '<p></p><footer><button data-cancel>取消</button><button data-remove>确认删除</button></footer>')
    dialog.classList.add('removeProfile')
    const all=dialog.querySelector('input')
    const scope=()=>multiple&&!all.checked?'variant':'library'
    function describe(){
      const removed=scope()==='variant'?[p]:items
      const titles=removed.map(v=>deviceLibrary.tagName(v,items))
      dialog.querySelector('p').textContent=(scope()==='variant'?'只删除当前版本「':'将删除「')+
        titles.join('、')+'」的映射和布局。行为库和常用记录会保留。'+
        (removed.length===db.profiles.length?'删除后将打开一个空白的默认配置。':'')
    }
    if(all)all.onchange=describe
    describe()
    dialog.querySelector('[data-cancel]').onclick=()=>dialog.close()
    dialog.querySelector('[data-remove]').onclick=()=>dialog.close(scope())
    dialog.querySelector('[data-cancel]').focus()
    return new Promise(resolve=>dialog.addEventListener('close',()=>resolve(dialog.returnValue),{once:true}))
  }
  function feedback(text){
    const host=overlay.querySelector('.profileFeedback')
    if(host)host.textContent=text
  }
  async function run(op){
    if(!behaviorLink||overlay.hasAttribute('data-profile-busy'))return
    if(op==='rename')return nameEntry(false,layers.base())
    const target=layers.base(),section=overlay.querySelector('section')
    overlay.setAttribute('data-profile-busy','')
    section.inert=true
    feedback('')
    try{
      let command,attachments
      if(op==='delete'){
        const scope=await confirmRemoval(target)
        if(!scope)return
        command={op:'deleteProfile',profile:target.profileId,scope}
      }else if(op==='import'){
        const {file}=await pick('import')
        if(!file)return
        attachments=file.filterPackages
        delete file.filterPackages
        command={op:'importProfile',file}
      }else if(op==='export'){
        const saved=await behaviorLink.flush()
        if(!saved||layers.base()!==target)throw Error('配置有变化，请重新导出')
        const includeFilters=await filterLibrary.include(deviceLibrary.variants(target))
        if(includeFilters===null)return
        const {name}=await pick('export',{profile:target.profileId,revision:saved.revision,includeFilters})
        if(name)feedback('已导出 '+name)
        return
      }else return
      if(layers.base()!==target)throw Error('当前配置已切换，请重试')
      const report=await behaviorLink.execute(command)
      if(!report)throw Error(op==='import'?'导入失败，请检查配置文件和版本':'删除失败，请重新选择配置')
      if(attachments)await filterLibrary.attachments(attachments)
      const matched=deviceLibrary.match(layers.base(),activeInput)
      deviceLibrary.select(matched?db.profiles.indexOf(matched):db.profile)
      if(overlay.open&&overlay.dataset.page==='library'){
        paintLibrary()
        feedback(op==='import'?'已导入「'+layers.base().name+'」':(command.scope==='variant'?'已删除当前手柄版本':'已删除「'+target.name+'」'))
      }
    }catch(error){ feedback(error.message) }
    finally{
      section.inert=false
      overlay.removeAttribute('data-profile-busy')
    }
  }
  async function rename(target,name){
    if(layers.base()!==target){feedback('当前配置已切换，请重试');return}
    const report=await behaviorLink.execute({op:'renameProfile',profile:target.profileId,name})
    if(!report){feedback('改名失败，请检查名称是否重复');return}
    render()
    if(overlay.open&&overlay.dataset.page==='library')paintLibrary()
  }
  return {sidebar,tools,run,rename}
})()
