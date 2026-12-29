// Decorations only. The native inputs, SVG hit regions, keyboard handling and
// value observers of the instrument own all changes. No extra drag surfaces.
function mountHardware(body) {
  const layer = (parent, cls) => svg47('g',{
    class:'fi-art '+cls,'aria-hidden':'true','pointer-events':'none',
    'shape-rendering':'crispEdges'
  },parent)
  const path = (parent,d,fill='var(--ink)') => svg47('path',{d,fill},parent)

  // Three thumbwheels (start, end, curvature) share one local coordinate space.
  // Preserve the foreignObject and the three adjacent input/drag regions.
  for(const svg of body.querySelectorAll('svg.wheel49')) {
    const group=svg.querySelector(':scope>g')
    const slider=svg.querySelector('[role=slider]')
    if(!group || !slider || group.querySelector('.fi-art'))continue
    const wheel=layer(group,'drum')
    path(wheel,'M0 -1h149v28H0z','var(--ink)')
    path(wheel,'M2 1h104v23H2z','var(--fi-lcd)')
    path(wheel,'M3 25h102v2H3z','var(--fi-lcd-lip)')
    const suffix=group.querySelector('text:last-of-type')
    if(suffix){
      svg47('text',{x:101,y:17,fill:'var(--fi-lcd-unit)','font-size':11,'text-anchor':'end'},wheel).textContent=suffix.textContent
    }
    drawInstrumentWheel(wheel,path)
    path(wheel,'M130 0h1v26h-1zM132 12h16v1h-16z','#55545b')
    path(wheel,'M135 8h2V6h2V4h2v2h2v2h2v2h-4V8h-2v2h-4zM135 16h4v2h2v-2h4v2h-2v2h-2v2h-2v-2h-2v-2h-2z','var(--face)')
  }

  for(const svg of body.querySelectorAll('svg.polarity49')) {
    const block=svg.querySelector(':scope>g')
    if(!block || block.querySelector('.fi-art'))continue
    const y=Number(block.querySelector('rect').getAttribute('y'))
    const knob=layer(block,'polarity-cap')
    knob.setAttribute('transform','translate(365 '+y+')')
    knob.innerHTML=axisPolarity.cap
  }
}
