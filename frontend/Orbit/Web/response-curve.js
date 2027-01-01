// Response editors use normalized [0,1] coordinates. Bounds and the two
// constant plateaus belong to the caller, outside the invertible interval.
const responseCurve = (() => {
  const swap = ({x,y}) => ({x:y,y:x})
  const increasing = nodes => nodes.every((n,i) =>
    n.y > (i ? nodes[i-1].y : 0) && n.y < 1)

  function segments(nodes, smooth, inverse, bounded=false) {
    // Inverse nodes are stored as displayed. Construct the original cubic
    // first, then transpose its controls too, preserving the exact shape.
    const transpose = smooth && inverse
    const points = [{x:0,y:0}, ...(transpose ? nodes.map(swap) : nodes), {x:1,y:1}]
    const slopes = points.slice(1).map((b,i) => {
      const a = points[i]
      return (b.y-a.y)/(b.x-a.x)
    })
    // Horizontal tangents at plateaus and turns, no gain overshoot.
    function tangent(i) {
      // Same bounded derivative as response_segment::bounded_tangent.
      if(bounded){
        if(points.length===2)return slopes[0]
        const j=Math.max(0,Math.min(i-1,points.length-3))
        const l=slopes[j],r=slopes[j+1]
        const f=(points[i].x*2-points[j].x-points[j+1].x)/(points[j+2].x-points[j].x)
        const m=l+(r-l)*f
        const a=i===0?l:i===points.length-1?r:Math.abs(l)<Math.abs(r)?l:r
        if((i>0&&i<points.length-1&&l*r<=0)||a*m<=0)return 0
        return Math.sign(a)*Math.min(Math.abs(m),2*Math.abs(a))
      }
      const left = slopes[i-1], right = slopes[i]
      return left*right > 0 ? 2*left*right/(left+right) : 0
    }
    return points.slice(1).map((b,i) => {
      const a = points[i]
      if (!smooth) return {a,b}
      const dx = (b.x-a.x)/3
      const c = {x:a.x+dx, y:a.y+dx*tangent(i)}
      const d = {x:b.x-dx, y:b.y-dx*tangent(i+1)}
      return transpose ? {a:swap(a), b:swap(b), c:swap(c), d:swap(d)} : {a,b,c,d}
    })
  }

  function cubic(a,c,d,b,t) {
    const u = 1-t
    return u*u*u*a + 3*u*u*t*c + 3*u*t*t*d + t*t*t*b
  }
  function value(nodes, smooth, inverse, x, bounded=false) {
    if (x <= 0) return 0
    if (x >= 1) return 1
    const {a,b,c,d} = segments(nodes,smooth,inverse,bounded).find(s => x <= s.b.x)
    if (x === b.x) return b.y
    let t = (x-a.x)/(b.x-a.x)
    if (!smooth) return (1-t)*a.y + t*b.y
    // Only transposed cubics have nonlinear X. Bisection also works at a
    // vertical tangent where Newton iteration would divide by zero.
    if (inverse) {
      let lo=0, hi=1
      for (let i=0;i<40;i++) {
        t=(lo+hi)/2
        if (cubic(a.x,c.x,d.x,b.x,t)<x) lo=t
        else hi=t
      }
    }
    return cubic(a.y,c.y,d.y,b.y,t)
  }
  return {segments,value,increasing,swap,cubic}
})()
