/* Camera orientation interpolation: rigid world geometry, never morphing plane vertices. */
const dot45=(a,b)=>a.reduce((s,n,i)=>s+n*b[i],0),cross45=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]],norm45=a=>a.map(n=>n/Math.hypot(...a));
function quatBasis45(right,up){
 const z=cross45(right,up),m=[right[0],up[0],z[0],right[1],up[1],z[1],right[2],up[2],z[2]],tr=m[0]+m[4]+m[8];let q;
 if(tr>0){const s=Math.sqrt(tr+1)*2;q=[s/4,(m[7]-m[5])/s,(m[2]-m[6])/s,(m[3]-m[1])/s];}
 else if(m[0]>m[4]&&m[0]>m[8]){const s=Math.sqrt(1+m[0]-m[4]-m[8])*2;q=[(m[7]-m[5])/s,s/4,(m[1]+m[3])/s,(m[2]+m[6])/s];}
 else if(m[4]>m[8]){const s=Math.sqrt(1+m[4]-m[0]-m[8])*2;q=[(m[2]-m[6])/s,(m[1]+m[3])/s,s/4,(m[5]+m[7])/s];}
 else{const s=Math.sqrt(1+m[8]-m[0]-m[4])*2;q=[(m[3]-m[1])/s,(m[2]+m[6])/s,(m[5]+m[7])/s,s/4];}return norm45(q);
}
function slerp45(a,b,t){let d=dot45(a,b);if(d<0){b=b.map(n=>-n);d=-d;}if(d>.9995)return norm45(blend44(a,b,t));const angle=Math.acos(Math.min(1,d)),s=Math.sin(angle);return a.map((v,i)=>(v*Math.sin((1-t)*angle)+b[i]*Math.sin(t*angle))/s);}
function rotate45(q,v){const [w,x,y,z]=q,t=cross45([x,y,z],v).map(n=>2*n),c=cross45([x,y,z],t);return v.map((n,i)=>n+w*t[i]+c[i]);}
function planeWorld45(c,x,y){const v=[0,0,0];v[c.h]+=x*c.hs;v[c.v]+=y*c.vs;return v;}
function planeCamera45(c){const right=planeWorld45(c,1,0),up=c.h===c.v?[0,1,2].map(i=>i===(c.h+1)%3?1:0):planeWorld45(c,0,1);return quatBasis45(right,up);}
let currentCamera45=null;
function camera45(c,now){const target=planeCamera45(c);if(!planeMotion44)return {q:target,t:1};const t=Math.min(1,(now-planeMotion44.start)/1800),right=norm45([1,0,-1]),up=norm45([-.4,1,-.4]),mid=quatBasis45(right,up);const from=planeMotion44.camera45||planeCamera45(planeMotion44.from);const q=t<.5?slerp45(from,mid,smooth44(t*2)):slerp45(mid,target,smooth44((t-.5)*2));if(t>=1)planeMotion44=null;return {q,t};}
function drawSimple45(ctx,w,h,r,f,now){
 const c=planeConfig44(r),{q,t}=camera45(c,now);currentCamera45=q;const right=rotate45(q,[1,0,0]),up=rotate45(q,[0,1,0]),normal=rotate45(q,[0,0,1]),distance=4+Math.sin(Math.PI*t)*1.1,scale=Math.min(w,h)*1.46*viewZoom41();
 const project=v=>{const depth=distance-dot45(v,normal);return [w*.5+dot45(v,right)*scale/depth,h*.5-dot45(v,up)*scale/depth]};
 if(planeMotion44){frame44(ctx,project,.65);const old=planeMotion44.from;ctx.save();ctx.globalAlpha=1-smooth44(t);poly44(ctx,[[-.8,-.8],[.8,-.8],[.8,.8],[-.8,.8]].map(([x,y])=>project(planeWorld45(old,x,y))),'#ecebe6');ctx.restore();}
 const point=(x,y)=>c.h===c.v&&!planeMotion44?[w*.5+x*scale/4,h*.5-y*scale/4]:project(planeWorld45(c,x,y));
 ctx.save();if(planeMotion44)ctx.globalAlpha=smooth44(Math.min(1,t*2));
 poly44(ctx,[point(-.8,-.8),point(.8,-.8),point(.8,.8),point(-.8,.8)],'#ecebe6',true);
 arrow44(ctx,point(-1,0),point(1,0),axisColors44[c.h],1.6);arrow44(ctx,point(0,-1),point(0,1),axisColors44[c.v],1.6);
 const hp=point(1,0),vp=point(0,1);text44(ctx,'水平 ← '+(c.hs<0?'−':'')+'XYZ'[c.h],hp[0]+6,hp[1]+16,axisColors44[c.h]);text44(ctx,'垂直 ← '+(c.vs<0?'−':'')+'XYZ'[c.v],vp[0]+6,vp[1]-8,axisColors44[c.v]);const gain=Math.max(1,Math.hypot(...f.space));arrow44(ctx,point(0,0),point(f.space[c.h]*c.hs/gain,f.space[c.v]*c.vs/gain),'#fffdf7',2.5);
 $('#scope-space').textContent=planeMotion44?'CAMERA / 转向目标平面':'PROJECTION / 轴选择';return c.h===c.v?'同一来源映射到两个通道 · 不构成独立空间平面':'滚轮缩放　·　0 复位';
}
function drawPass45(ctx,w,h,r,f){const gain=Math.max(1,Math.hypot(...f.raw),Math.hypot(...f.space)),zoom=viewZoom41();
 for(let side=0;side<2;side++){const project=v=>{const p=project3(v.map(n=>n*zoom),w*.46,h*.85);return [p[0]+w*(side*.5+.02),p[1]+h*.04]};referenceAxes44(ctx,project);const gyro=side?f.space:f.raw;arrow44(ctx,project([0,0,0]),project(gyro.map(n=>n/gain)),'#fffdf7',2.5);arrow44(ctx,project([0,0,0]),project(accel6().map(n=>n*.75)),'#ff719a',1.5);text44(ctx,side?'AFTER / 送往虚拟 IMU':'BEFORE / 原始六轴',w*(side*.5+.04),35);text44(ctx,'GYRO '+(Math.hypot(...gyro)*180).toFixed(1)+' °/s',w*(side*.5+.06),h-58);}
 arrow44(ctx,[w*.46,h*.46],[w*.54,h*.46],'#ecebe6');$('#scope-space').textContent='PASS / 处理前后';return '白 角速度　·　粉 加速度　·　右键旋转　·　滚轮缩放';
}
function drawGesture45(){
 $('#scope-space').textContent='姿态'
 return '拖动粉线调触发角度  ·  箭头调回位  ·  左右拖动秒数调检测时间'
}
// Preserve camera continuity when a second source change interrupts the first.
const render45=renderGyro;renderGyro=function(){const oldMotion=planeMotion44,oldCamera=currentCamera45;render45();if(planeMotion44&&planeMotion44!==oldMotion&&oldMotion&&oldCamera)planeMotion44.camera45=oldCamera;};