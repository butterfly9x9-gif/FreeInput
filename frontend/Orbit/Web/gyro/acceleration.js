// The existing editor and canvas edit the stage's top-level curve. Park the
// other curves in the same stage so undo, profile saves and reloads agree.
const gyroAccel = (() => {
  const fields = ['accelMin','accelMax','startGain22','gain','nodes13','inverseCurve','smooth']
  const axes = stage => stage === 'space' ? 'XYZ' : 'XY'
  const snapshot = m => Object.fromEntries(fields.map(k => [k,m[k]]))
  const active = m => m.accelAxis || 'all'

  function select(stage, id) {
    const m = rigState().stages[stage], current = active(m)
    if (id === current || (id !== 'all' && ![...axes(stage)].includes(id))) return
    checkpoint()
    const parked = m.otherAccelCurves ??= {}
    parked[current] = snapshot(m)
    if (current === 'all') {
      for (const axis of axes(stage)) parked[axis] ??= structuredClone(parked.all)
    }
    Object.assign(m, parked[id])
    delete parked[id]
    m.accelAxis = id
    node47[stage] = -1
    nodeWindow47[stage] = 0
    handles6 = []
    curveScale6 = null
    renderGyro()
  }

  function curves(stage,m) {
    const id=active(m)
    if(id==='all') return [{id,m,selected:true}]
    return [...axes(stage)].map(axis=>({
      id:axis, selected:id===axis, m:id===axis ? m : m.otherAccelCurves[axis]
    }))
  }

  function reverse() {
    const r=rigState(), m=r.stages[r.selected]
    if(m.gain <= (m.startGain22 ?? 1) || !responseCurve.increasing(m.nodes13)){
      toast('倍率需从起点到终点逐步升高，才能反转曲线')
      return
    }
    checkpoint()
    m.nodes13=m.nodes13.map(responseCurve.swap)
    m.inverseCurve=!m.inverseCurve
    renderGyro()
  }

  function setNodeGain(m,i,y) {
    const node=m.nodes13[i]
    node.y=Math.max(0,Math.min(1,y))
    // A later drag can deliberately make a new, non-invertible shape.
    // Keep it editable as a forward curve, never sample a folded X axis.
    if(m.inverseCurve && !responseCurve.increasing(m.nodes13)) m.inverseCurve=false
  }

  function gain(curve, speed) {
    const start = curve.startGain22 ?? 1
    if (speed >= curve.accelMax) return curve.gain
    if (speed <= curve.accelMin) return start
    const t = (speed - curve.accelMin) / (curve.accelMax - curve.accelMin)
    return start + (curve.gain - start) * motionAccel(curve,t)
  }

  // Rates are in degrees per second after deadzone and reduction. The last
  // control point caps the multiplier, never the resulting angular rate.
  function apply(m, rates) {
    if (!m.accel) return rates
    const id = active(m)
    if (id === 'all') {
      const factor = gain(m, Math.hypot(...rates))
      return rates.map(v => v * factor)
    }
    return rates.map((v,i) => {
      if (!v) return 0
      const axis = 'XYZ'[i]
      const curve = id === axis ? m : m.otherAccelCurves[axis]
      return v * gain(curve,Math.abs(v))
    })
  }

  function channel(r) {
    return r.focus === 'accel' && r.stages[r.selected]
      ? axes(r.selected).indexOf(active(r.stages[r.selected])) : -1
  }

  function mount(row, stage, disabled) {
    const id = active(rigState().stages[stage]), split = id !== 'all'
    const controls = document.createElement('div')
    controls.className = 'accel-select'
    const bar = document.createElement('div')
    bar.role = 'group'
    bar.setAttribute('aria-label','加速方式')
    for (const [name,key] of [['整体','all'],['分轴',split ? id : 'X']]) {
      const button = document.createElement('button')
      button.type = 'button'
      button.textContent = name
      button.setAttribute('aria-pressed',String(key === id))
      button.disabled = disabled
      button.onclick = () => select(stage,key)
      bar.append(button)
    }
    controls.append(bar)
    row.append(controls)
  }
  return {apply, gain, channel, mount, select, curves, reverse, setNodeGain}
})()
