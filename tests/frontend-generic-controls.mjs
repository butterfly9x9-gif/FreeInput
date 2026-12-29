import {createRequire} from 'node:module';
import path from 'node:path';
import assert from 'node:assert/strict';
process.on('uncaughtException',e=>{console.error(e.message);process.exit(1)});
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url)),{build}=require('esbuild');
const mock={name:'live-input',setup(b){b.onResolve({filter:/\.\/(InputMonitor|VisualMode)$/},args=>({path:args.path,namespace:'mock'}));b.onLoad({filter:/.*/,namespace:'mock'},args=>({loader:'js',contents:args.path.endsWith('VisualMode')?'export const useVisualMode=()=>({mode:"art"});':'export const useInputSnapshot=()=>globalThis.__live;'}));}};
const result=await build({stdin:{contents:`export {ControllerArt} from './frontend/spike/src/product/ControllerArt';`,resolveDir:process.cwd(),loader:'tsx'},tsconfig:'frontend/spike/tsconfig.json',alias:{'@':path.resolve('frontend/spike/src')},loader:{'.svg':'text'},define:{'import.meta.env.MODE':'"production"'},bundle:true,write:false,format:'cjs',platform:'node',external:['react','react/jsx-runtime'],plugins:[mock]});
const mod={exports:{}};new Function('require','module','exports',result.outputFiles[0].text)(require,mod,mod.exports);
const React=require('react'),{renderToStaticMarkup}=require('react-dom/server');
globalThis.localStorage={getItem:()=>null};
const controls=[...Array.from({length:23},(_,i)=>({id:'button_'+(i+1),name:'按键 '+(i+1),label:'按键 '+(i+1),inputKind:'digital'})),...Array.from({length:6},(_,i)=>({id:'axis_'+(i+1),name:'轴 '+(i+1),label:'轴 '+(i+1),inputKind:'axis'})),...['Up','Right','Down','Left'].map(id=>({id,name:id,label:id,inputKind:'digital'}))].map((c,i)=>({...c,shape:'small',x:75+(i%4)*150,y:80+Math.floor(i/4)*140}));
globalThis.__live={buttons:['button_23'],sticks:{axis_1:[1,0]},gyro:[0,0,0]};
const render=()=>renderToStaticMarkup(React.createElement(mod.exports.ControllerArt,{asset:'xbox-one',ungrouped:true,controls,onSelect:()=>{},label:'receiver',layoutKey:'input:receiver'}));
const active=render();
assert.equal((active.match(/data-control=/g)??[]).length,33);assert(active.includes('data-visual-mode="controls"'));
assert.match(active,/data-control="button_23"[^>]*class="[^"]*physically-down/);
const axis=active.slice(active.indexOf('aria-label="轴 1 实时位置"'));const activeX=Number(/cx="([\d.]+)"/.exec(axis)[1]);
globalThis.__live.sticks.axis_1=[0,0];const neutral=render().split('aria-label="轴 1 实时位置"')[1];assert.equal(activeX-Number(/cx="([\d.]+)"/.exec(neutral)[1]),27);
console.log('PASS generic control rendering: all 33 controls, live button highlight, scalar axis movement/return, no guessed controller artwork');
if(process.env.FREEINPUT_LAYOUT_ARTIFACT){
 const fs=require('node:fs');
 controls.push({id:'Touch',name:'触摸板',label:'触摸板',x:300,y:77,shape:'touch'});
 controls.push({id:'Touch2',name:'触摸板 2',label:'触摸板 2',x:300,y:77,shape:'touch'});
 const html=render();
 fs.writeFileSync(process.env.FREEINPUT_LAYOUT_ARTIFACT,`<!doctype html><meta charset="utf-8"><style>body{background:#101411;color:#eee;font:15px sans-serif;--primary:#00d982;--muted-foreground:#8d9e94}.control-layout-frame{width:600px;margin:24px}.control-layout{width:100%}.control-surface{fill:#242c28;stroke:#8b9890;stroke-width:1.5}.control-label{fill:#eee;font-size:12px}.control-kind{fill:#8d9e94;font-size:9px}.layout-caption{color:#8d9e94}button,select{color:#eee;background:#242c28}</style>${html}`);
}