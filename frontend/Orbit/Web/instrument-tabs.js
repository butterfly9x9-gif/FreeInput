function instrumentGlyph(key){
  // Small 12 x 12 glyphs use the same square corners as the main controls.
  const icons={
    horizontal:'M0 5h1V4h1V3h2v2h4V3h2v1h1v1h1v2h-1v1h-1v1H8V7H4v2H2V8H1V7H0z',
    vertical:'M5 0h2v1h1v1h1v2H7v4h2v2H8v1H7v1H5v-1H4v-1H3V8h2V4H3V2h1V1h1z',
    once:'M0 9h3V2h6v7h3v2H7V4H5v7H0z',
    repeat:'M0 9h1V2h4v7h2V2h4v7h1v2H9V4H8v7H4V4H3v7H0z',
    speed:'M0 3h6v2H0zM2 7h4v2H2zM6 1h2v2h2v2h2v2h-2v2H8v2H6V8h2V4H6z',
    fixed:'M5 0h2v2h3v3h2v2h-2v3H7v2H5v-2H2V7H0V5h2V2h3zM4 4v4h4V4z',
    angle:'M1 2h2v2H1zM3 0h6v2H3zM9 2h2v2H9zM0 4h2v4H0zM10 4h2v4h-2zM1 8h2v2H1zM3 10h4v2H3zM7 6h2v2h2v3H7z',
    continuous:'M0 7h2v3H0zM3 5h2v5H3zM6 3h2v7H6zM9 1h2v9H9z',
    eight:'M5 0h2v3H5zM5 9h2v3H5zM0 5h3v2H0zM9 5h3v2H9zM1 1h2v1h1v2H2V3H1zM11 1H9v1H8v2h2V3h1zM1 11h2v-1h1V8H2v1H1zM11 11H9v-1H8V8h2v1h1zM5 5h2v2H5z',
    xy:'M5 0h2v1h1v1h1v1H7v2h2V3h1v1h1v1h1v2h-1v1h-1v1H9V7H7v2h2v1H8v1H7v1H5v-1H4v-1H3V9h2V7H3v2H2V8H1V7H0V5h1V4h1V3h1v2h2V3H3V2h1V1h1z',
    split:'M2 0h2v1h1v1h1v1H4v5H2V3H0V2h1V1h1zM1 9h8V7h1v1h1v1h1v2h-1v1H9v-1H1z',
    raw:'M0 5h8V2h2v2h2v4h-2v2H8V7H0zM3 1h2v3H3zM3 8h2v3H3z',
    match:'M0 0h5v2H2v3H0zM7 0h5v5h-2V2H7zM0 7h2v3h3v2H0zM10 7h2v5H7v-2h3zM4 4h4v4H4z',
    dead:'M4 0h4v2H4zM2 2h2v2H2zM8 2h2v2H8zM0 4h2v4H0zM10 4h2v4h-2zM2 8h2v2H2zM8 8h2v2H8zM4 10h4v2H4zM5 5h2v2H5z',
    reduction:'M0 0h2v2h2v2h1V1h1v5H1V5h2V4H2V3H0zM12 12h-2v-2H8V8H7v3H6V6h5v1H9v1h1v1h2z',
    accel:'M0 9h3V7h2V5h2V3H5V1h6v6H9V5H8v2H7v2H5v2H0z',
    custom:'M3 2h2v2H3v2H2v1h1v2h2v2H3V9H1V7H0V5h1V4h2zM9 2H7v2h2v2h1v1H9v2H7v2h2V9h2V7h1V5h-1V4H9z',
    filter:'M0 2h2v8H0zM3 4h2v4H3zM6 1h2v10H6zM9 3h2v6H9z'
  }
  const path=icons[key]
  return path?'<svg class="modulePixel" aria-hidden="true" viewBox="0 0 12 12"><path d="'+path+'"/></svg>':''
}

function navigateInstrumentStages(e,root){
  if(!e.target.matches('.stage > button:first-child')||!['ArrowLeft','ArrowRight','ArrowUp','ArrowDown'].includes(e.key))return false
  const choices=[...root.querySelectorAll('.stage>button:first-child:enabled')]
  if(!choices.includes(e.target))return false
  e.preventDefault();e.stopPropagation()
  const step=e.key==='ArrowLeft'||e.key==='ArrowUp'?-1:1
  choices[(choices.indexOf(e.target)+step+choices.length)%choices.length].focus({preventScroll:true})
  return true
}
