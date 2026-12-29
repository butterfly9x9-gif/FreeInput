// The projection instrument and the input orientation controls share the
// same 71 × 21 sliding cap. Each owner handles the underlying axis settings.
const axisPolarity=(()=>{
  const cap='<path fill="var(--ink)" d="M2 0h67v2h2v17h-2v2H2v-2H0V2h2z"/>'+
    '<path fill="var(--face)" d="M4 2h63v2h2v12h-2v2H4v-2H2V4h2z"/>'+
    '<path fill="#b5b2ac" d="M4 15h63v3H4zM29 5h2v8h-2zM35 5h2v8h-2zM41 5h2v8h-2z"/>'+
    '<path fill="var(--signal)" d="M7 4h5v10H7z"/>'
  function pair(attribute){
    return ['水平','垂直'].map((axis,index)=>{
      const name=axis+'方向'
      return '<button type="button" class="fiPolarity" role="switch" aria-label="'+name+'" '+
        attribute+'="'+(index?'flipY':'flipX')+'"><b>'+name+'</b>'+
        '<span aria-hidden="true">正向</span><span aria-hidden="true">反向</span>'+
        '<svg aria-hidden="true" viewBox="0 0 150 27" shape-rendering="crispEdges">'+
        '<rect width="150" height="27" fill="var(--ink)"/><path d="M2 2h146v23H2z" fill="#373640"/>'+
        '<path d="M34 13h9v2h-9zM38 9h2v10h-2zM107 13h9v2h-9z" fill="var(--face)"/>'+
        '<g transform="translate(3 3)"><g class="fiPolarityCap">'+cap+'</g></g></svg></button>'
    }).join('')
  }
  // Keep clicks, keyboard selection and dragging on the same native button.
  function mount(root){
    for(const button of root.querySelectorAll('.fiPolarity')){
      const reversed=()=>button.ariaChecked==='true'
      let start
      button.onpointerdown=e=>{
        if(e.button||!e.isPrimary)return
        start=e.clientX
        button.setPointerCapture(e.pointerId)
      }
      button.onpointercancel=()=>{start=undefined}
      button.addEventListener('click',e=>{
        const x=start
        start=undefined
        if(!e.detail||x==null)return
        const box=button.querySelector('svg').getBoundingClientRect()
        if(Math.abs(e.clientX-x)>box.width/30 && (e.clientX>box.left+box.width/2)===reversed())
          e.stopImmediatePropagation()
      },true)
      button.onkeydown=e=>{
        if(e.key!=='ArrowLeft'&&e.key!=='ArrowRight')return
        e.preventDefault()
        e.stopPropagation()
        if((e.key==='ArrowRight')!==reversed())button.click()
      }
    }
  }
  return {cap,pair,mount}
})()
