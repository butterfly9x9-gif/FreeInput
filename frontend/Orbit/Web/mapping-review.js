// A review belongs to one launch attempt. The host constructs the plan and
// decides what needs approval. The page returns only a yes/no decision.
function mappingStartReview(review,answer){
  return reviewDialog(answer,({group,summary})=>{
    summary.textContent='将启动 '+review.actions+' 个行为'
    if(review.hiding)group('实体手柄',[review.hiding])
    if(review.devices)group('虚拟输出',[review.devices])
    group('操作层切换',review.layers||[])
    group('仅使用可用输入 · '+review.partial.length,review.partial)
    group('本次跳过 · '+review.skipped.length,review.skipped)
  })
}
function quaternionReview(reason,launch,answer){
  return reviewDialog(answer,({group,heading,no,yes})=>{
    heading.lastChild.textContent=launch?'启动映射':'四元数模式'
    const title=reason==='unconfirmed'?'未能确认加速度计数据':'加速度计异常'
    group(title,['四元数依赖加速度计判断方向，继续使用可能导致视角漂移或方向错误。推荐使用简单模式。',
      ...(launch?['跳过四元数后，其他可用映射仍会启动。']:[])])
    no.textContent=launch?'跳过四元数':'取消'
    yes.textContent='仍用四元数'
  })
}
function reviewDialog(answer,configure){
  const dialog=document.createElement('dialog')
  dialog.id='startReview'
  dialog.className='studioDialog startReview'
  dialog.setAttribute('aria-labelledby','startReviewHeading')
  dialog.innerHTML=`
    <div class="sheetHead">
      <h2 id="startReviewHeading"><svg class="pixel" viewBox="0 0 16 16" aria-hidden="true">
        <path fill-rule="evenodd" d="M3 3H13V13H3Z M5 5V11H11V5Z M6 6H10V10H6Z M4 0H6V3H4ZM7 0H9V3H7ZM10 0H12V3H10Z M4 13H6V16H4ZM7 13H9V16H7ZM10 13H12V16H10Z M0 4H3V6H0ZM0 7H3V9H0ZM0 10H3V12H0ZM13 4H16V6H13ZM13 7H16V9H13ZM13 10H16V12H13Z"/>
      </svg>启动映射</h2>
      <span></span>
    </div>
    <section></section>
    <footer><button type="button" autofocus>取消</button>
      <button type="button" class="primary">确认启动</button>
    </footer>`
  const body=dialog.querySelector('section')
  function group(title,lines){
    if(!lines.length)return
    const block=document.createElement('div')
    const heading=document.createElement('h3')
    heading.textContent=title
    block.append(heading)
    for(const line of lines){
      const p=document.createElement('p')
      p.textContent=line
      block.append(p)
    }
    body.append(block)
  }
  const [no,yes]=dialog.querySelectorAll('button')
  configure({group,heading:dialog.querySelector('h2'),summary:dialog.querySelector('.sheetHead span'),no,yes})
  function dismiss(){
    dialog.onclose=null
    dialog.close()
    dialog.remove()
  }
  function decide(value){
    dismiss()
    answer(value)
  }
  no.onclick=()=>decide(false)
  yes.onclick=e=>{if(e.isTrusted)decide(true)}
  dialog.onclose=()=>decide(false)
  document.body.append(dialog)
  dialog.showModal()
  return dismiss
}
