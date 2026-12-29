// Keep the casing's actual pivot, silhouette and slot order, including custom HID packs.
// The original directional button still owns input, recording and binding.
function focusRocker(button){
  if(!button.matches('.direction[data-unit=dpad]'))return null
  const pad=button.closest('.pad.editable')
  const pack=button.dataset.pack
  const plate=[...pad.querySelectorAll('[data-base=dpad]')].find(el=>el.dataset.pack===pack)
  const outline=plate?.querySelector('.rocker-cap')?.getAttribute('d')
  if(!outline)return null
  const peers=[...pad.querySelectorAll('.direction[data-unit=dpad]')].filter(el=>el.dataset.pack===pack)
  const pivot=plate.transform.baseVal.getItem(0).matrix
  const svg=document.createElementNS('http://www.w3.org/2000/svg','svg')
  svg.classList.add('focusRocker')
  svg.setAttribute('viewBox','-40 -40 80 80')
  svg.setAttribute('aria-hidden','true')
  svg.style.left=pivot.e+'px'
  svg.style.top=pivot.f+'px'
  const index=+button.dataset.place
  const marks=peers.map(key=>{
    const i=+key.dataset.place
    const arrow=[0,-90,90,180][i]
    return `<g transform="rotate(${arrow})" class="${i===index?'currentArm':'otherArm'}">
      <path class="armPaint" d="M-13 -14V-34.5L-9.5 -38H9.5L13 -34.5V-14Z"/>
      <path class="armMark" d="M0 -31L7 -21H-7Z"/>
    </g>`
  })
  // Parallel slices join the fixed socket to the tilting cap without gaps
  // at the four inside corners. Each slice takes part of the pivot motion.
  const [dx,dy]=clusterOffsets('dpad')[index].map(n=>n/25)
  const layer=(i,wall=false)=>{
    const t=i/9
    const fill=wall?'var(--key-wall)':i===9?'var(--face)':'var(--ink)'
    const rest='matrix(1,0,0,.86,0,'+(5-8*t)+')'
    const press='matrix(1,'+dx*.12*t+',0,'+(.86+dy*.12*t)+',0,'+(5-6.5*t)+')'
    return `<g class="rockSlice" style="--rest:${rest};--rock:${press};--home:translateY(${4-4*t}px)">
      <path d="${outline}" fill="${fill}" stroke="${wall?'none':'var(--ink)'}" stroke-width="2"/>
      ${i===9?marks.join(''):''}
    </g>`
  }
  svg.innerHTML=Array.from({length:9},(_,i)=>layer(i)).join('')+
    Array.from({length:6},(_,i)=>layer(i+3,true)).join('')+layer(9)
  button.after(svg)
  for(const part of [plate,...peers])part.classList.add('rockerSource')
  button.rocker=svg
  return svg
}
function releaseRocker(button){
  if(!button.rocker)return
  button.rocker.remove()
  delete button.rocker
  for(const part of button.closest('.pad').querySelectorAll('.rockerSource'))part.classList.remove('rockerSource')
}