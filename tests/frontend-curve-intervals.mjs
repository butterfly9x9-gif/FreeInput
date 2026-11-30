import {createRequire} from 'node:module';
import {Module} from 'node:module';
import assert from 'node:assert/strict';
import path from 'node:path';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({stdin:{contents:`
export * from './src/product/responseCurve';
export * from './src/product/CurveBend';
export * from './src/product/GyroAcceleration';
export * from './src/product/StickEditor';
export * from './src/product/CameraIcon';
export {createElement} from 'react';
export {renderToStaticMarkup} from 'react-dom/server';
`,resolveDir:path.resolve('frontend/spike'),loader:'tsx'},tsconfig:'frontend/spike/tsconfig.json',bundle:true,write:false,format:'cjs',platform:'node',loader:{'.css':'empty'}});
const mod=new Module(path.resolve('frontend/spike/curve-test.cjs'));
mod.filename=path.resolve('frontend/spike/curve-test.cjs');
mod.paths=Module._nodeModulePaths(path.resolve('frontend/spike'));
mod._compile(result.outputFiles[0].text,mod.filename);
const {applyIntervalBend,responseAt,segment,curvePointLabel,CurveBend,GyroAcceleration,StickEditor,CameraIcon,createElement:h,renderToStaticMarkup:render}=mod.exports;
const points=[{x:0,y:0,bend:-20},{x:.2,y:.1,bend:10},{x:.5,y:.6,bend:-50},{x:.8,y:.9,bend:70},{x:1,y:1}];
const original=structuredClone(points);
// Exercise every possible adjacent and non-adjacent pair, both curvature signs and straight reset.
for(let start=0;start<points.length-1;start++)for(let end=start+1;end<points.length;end++)for(const bend of [-100,-45,0,60,100]){
 const changed=applyIntervalBend(points,start,end,bend);
 assert.deepEqual(points,original,'do not mutate incoming state');
 for(let i=0;i<points.length;i++){
  assert.equal(changed[i].x,points[i].x);assert.equal(changed[i].y,points[i].y);
  assert.equal(responseAt(changed,points[i].x),points[i].y,'curve passes through every knot');
  assert.equal(changed[i].bend,i>=start&&i<end?bend:points[i].bend);
 }
 for(let x=0;x<=1;x+=.005){
  const y=responseAt(changed,x);assert.ok(y>=0&&y<=1);
  if(x<points[start].x||x>points[end].x)assert.equal(y,responseAt(points,x),'outside interval unchanged');
 }
}
assert.equal(applyIntervalBend(points,0,4,200)[0].bend,100);
for(const args of [[1,1,20],[-1,2,20],[0,8,20],[0,2,NaN],[.5,2,20]])assert.equal(applyIntervalBend(points,...args),points);
assert.equal(segment(0,100),0);assert.equal(segment(1,-100),1);
assert.deepEqual(points.map((_,i)=>curvePointLabel(i,points.length)),['起点','控制点 1','控制点 2','控制点 3','终点']);
const markup=render(h(CurveBend,{labels:['起点','控制点 1','终点'],bends:[20,-20],onChange:()=>{}}));
assert.match(markup,/弯曲程度（混合）/);assert.match(markup,/<option value="2" selected="">终点/);
assert.match(markup,/保留全部控制点及区间外曲线/);
const two=render(h(CurveBend,{labels:['起点','终点'],bends:[0],onChange:()=>{}}));
assert.doesNotMatch(two,/混合/);assert.match(two,/value="1" selected="">终点/);
const stick=render(h(StickEditor,{value:{points,inner:10,outer:95},onChange:()=>{}}));
assert.match(stick,/起点输入/);assert.match(stick,/终点输出/);assert.doesNotMatch(stick,/节点1|节点2/);
const gyro=render(h(GyroAcceleration,{value:{accelPoint:[.3,.7],accelBends:[30,-20],accelMin:20,accelMax:200,accelGain:3,curve:'Linear',curveStrength:2},onChange:()=>{}}));
assert.match(gyro,/加速曲线 起点/);assert.match(gyro,/加速曲线 终点/);assert.match(gyro,/value="2" selected="">终点/);
assert.match(render(h(CameraIcon,{target:'mouse:snap'})),/lucide-arrow-up-right/);
assert.doesNotMatch(render(h(CameraIcon,{target:'mouse:snap'})),/lucide-rotate/);
const flick=render(h(CameraIcon,{target:'mouse:flick'}));assert.match(flick,/lucide-rotate-cw/);assert.match(flick,/lucide-arrow-up-right/);
console.log('PASS all 50 bend interval cases: knot preservation, immutable input, outside interval, reset, limits; endpoint/mixed SSR; gyro full interval; Flick icons');

for(const x of [.05,.3,.8,.95])for(const y of [0,.01,.5,.99,1]){
 const p=[{x:0,y:0,bend:50},{x,y,bend:-70,smooth:true},{x:1,y:1}];const e=1e-7;
 assert(Math.abs((responseAt(p,x)-responseAt(p,x-e))/e-(responseAt(p,x+e)-responseAt(p,x))/e)<.001);
 let last=-1;for(let i=0;i<=1000;i++){const value=responseAt(p,i/1000);assert(value>=-1e-12&&value<=1+1e-12&&value>=last-1e-12);last=value}
 assert.equal(applyIntervalBend(p,0,1,30)[1].smooth,false);
}
console.log('PASS smooth shared tangents, exact knots, plateaus, monotonicity, no overshoot and manual-bend override');
