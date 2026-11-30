import {createRoot} from 'react-dom/client';
import {TouchTargetPicker} from './TouchTargetPicker';
export async function runTouchTargetReview(){
 const checks:{name:string;pass:boolean}[]=[];
 const area=document.createElement('div');document.body.append(area);const root=createRoot(area);
 const check=(name:string,pass:boolean)=>{checks.push({name,pass});if(!pass)throw Error(name)};
 async function show(output:string,kind:'digital'|'stick'='digital'){
  root.render(<TouchTargetPicker kind={kind} output={output} value="pad:south" onSelect={()=>{}}/>);
  await new Promise(r=>setTimeout(r,100));
 }
 function grouped(id:string,group:string){return area.querySelector<HTMLOptionElement>(`option[value="${id}"]`)?.parentElement?.getAttribute('label')?.endsWith(' · '+group)===true}
 try {
  await show('DualShock 4');
  for(const [id,group] of [['south','面键'],['left','十字键'],['lb','肩键'],['menu','菜单键'],['ls','摇杆按键']])check('touch DS4 '+group,grouped('pad:'+id,group));
  check('touch keeps separate keyboard and mouse',!!area.querySelector('optgroup[label="键盘"]')&&!!area.querySelector('optgroup[label="鼠标"]'));
  await show('DualSense Edge');check('touch Edge back keys',grouped('pad:back-left','背键'));check('touch Edge extra keys',grouped('pad:fn-left','额外键'));
  await show('Switch Pro');check('touch digital triggers stay buttons',grouped('pad:lt','扳机键'));
  await show('仅键鼠');check('touch no gamepad options without virtual output',!area.querySelector('option[value^="pad:"]:not([disabled])'));
  await show('DualShock 4','stick');check('touch stick list contains no button targets',!area.querySelector('option[value="pad:lb"]')&&!area.querySelector('optgroup[label="键盘"]'));
 }finally{root.unmount();area.remove()}
 return checks;
}
