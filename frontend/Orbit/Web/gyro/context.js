// Private motion workspace. Only serializable tuning parameters cross the frame boundary.
const $=q=>document.querySelector(q), $$=q=>Array.from(document.querySelectorAll(q))
const lab={device:'dse',settings:{motion:!matchMedia('(prefers-reduced-motion:reduce)').matches,autosave:true}}
const previewSupportsImu=()=>true
let currentPage='loading',renderGyro
const esc=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;')
const heading=(a,b,c,actions)=>'<div class="section-head"><div class="folder"></div><div class="tools">'+actions+'</div></div>'
const moduleHeader=()=>'<div class="module-tag11"><span></span><small></small></div>'
const fiSectionLabel=name=>'<h2 class="fi-section-label">'+name+'</h2>'
const capability=()=>''
let timer
function toast(message){
  $('#notice').textContent=message
  clearTimeout(timer)
  timer=setTimeout(()=>$('#notice').textContent='',2300)
}
function record(){saveLab()}
function updateDock(){}
// Canvas drawing uses the same colors as the instrument legend.
const scopeInk = {before:'#fffdf7',after:'#ff719a'}
