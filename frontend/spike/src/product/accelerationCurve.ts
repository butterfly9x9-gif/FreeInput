import type {AimSettings} from './AimSettings';
import {between} from './responseCurve';
// Gain normalized to [0,1]. The plateau joins match Core acceleration_gain.
export function accelerationResponse(a:AimSettings,x:number){
 x=Math.max(0,Math.min(1,x));
 if(a.accelPoint){
  const [mx,my]=a.accelPoint;
  const p=[{x:0,y:0,bend:a.accelBends?.[0]},{x:mx,y:my,bend:a.accelBends?.[1],smooth:a.accelSmooth},{x:1,y:1}];
  return x<=mx?between(p,0,x/mx,!!a.accelBoundarySmooth,false):between(p,1,(x-mx)/(1-mx),false,!!a.accelBoundarySmooth);
 }
 if(a.accelBoundarySmooth)return x*x*(3-2*x);
 return a.curve==='Convex'?x**a.curveStrength:a.curve==='Concave'?1-(1-x)**a.curveStrength:x;
}
