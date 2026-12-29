// A review belongs to one launch attempt. The host constructs the plan and
// decides what needs approval. The page returns only a yes/no decision.
function mappingStartReview(review,answer){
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
  dialog.querySelector('.sheetHead span').textContent='将启动 '+review.actions+' 个行为'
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
  if(review.hiding)group('实体手柄',[review.hiding])
  if(review.devices)group('虚拟输出',[review.devices])
  group('仅使用可用输入 · '+review.partial.length,review.partial)
  group('本次跳过 · '+review.skipped.length,review.skipped)
  const [no,yes]=dialog.querySelectorAll('button')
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
