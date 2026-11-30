import {devices} from "./model";
import {gamepadAssets,inputAsset,outputAsset} from "./deviceAssets";
type Helpers=Parameters<typeof import("./review23-test").review23>[0];
const pause=()=>new Promise(r=>setTimeout(r,300));
export async function review25(h:Helpers & {select:(label:string,option:string)=>Promise<void>}) {
 const {route,click,check,capture,request}=h;
 await request("test.viewport",{width:1280,height:820,scale:1});
 for(const [key,asset] of Object.entries(gamepadAssets)) {
   // The host intentionally denies fetch/CORS for its virtual folder. Exercise
   // the actual image resource path without weakening that boundary or offline mode.
   const img=new Image();img.src=asset.url;await img.decode();
   check("25 离线SVG解码 "+key,img.complete&&img.naturalWidth>0&&img.naturalHeight>0);
 }
 async function device(id:string){
   await route("home");
   const picker=document.getElementById("asset-demo-device") as HTMLSelectElement;
   picker.closest("details")!.open=true;
   picker.value=id;picker.dispatchEvent(new Event("change",{bubbles:true}));await pause();
 }
 // Start from a different source: choosing the already-selected device is not
 // a lifecycle transition and must not discard a user's current selection.
 await device("generic");
 for(const d of devices){
   await device(d.id);
   check("25 名称保留 "+d.id,document.querySelector(".device-stage-caption")!.textContent!.includes(d.name));
   await route("mapping");await click("输入优先");
   const expected=inputAsset(d),canvas=document.querySelector<HTMLElement>(".input-side .asset-canvas")!;
   check("25 来源选择素材 "+d.id,canvas.dataset.asset===expected.asset);
   check("25 布局兜底说明 "+d.id,!!document.querySelector(".input-side .visual-fallback")===expected.representative);
   check("25 切换不继承输入选中 "+d.id,!document.querySelector('.input-side .art-control[aria-pressed="true"]'));
   canvas.scrollIntoView({block:"center"});await pause();
   const r=canvas.getBoundingClientRect(),box=gamepadAssets[expected.asset].box;
   check("25 素材比例不变 "+d.id,Math.abs(r.width/r.height-box[2]/box[3])<.01);
   const controls=[...canvas.querySelectorAll<SVGGraphicsElement>(".art-control")];
   for(const c of controls){
     const rect=c.getBoundingClientRect(),px=(rect.left+rect.right)/2,py=(rect.top+rect.bottom)/2;
     const hit=document.elementFromPoint(px,py)?.closest("[data-control]");
     check("25 热点中心命中 "+d.id+" "+c.dataset.control,hit===c);
     hit!.dispatchEvent(new MouseEvent("click",{bubbles:true}));await pause();
     check("25 热点选择联动 "+d.id+" "+c.dataset.control,c.getAttribute("aria-pressed")==="true"&&document.querySelector(`.input-side [data-entity="${c.dataset.control}"]`)?.getAttribute("aria-pressed")==="true");
   }
   if(d.visualModel) await capture("ux25-"+d.visualModel);
   else await capture("ux25-fallback-"+d.id);
 }
 await device("dse");await route("mapping");await click("均衡");
 check("25 输入输出独立",document.querySelector('.input-side [data-asset="dualsense-edge"]')!==null&&document.querySelector('.output-side [data-asset="switch-pro"]')!==null);
 await capture("ux25-input-output");
 await route("home");await h.select("虚拟输出目标","DualShock 4");await click("生成适配副本");
 await route("mapping");await click("均衡");
 check("25 实际DS4输出独立于DSE输入",!!document.querySelector('.output-side [data-asset="dualshock-4"]')&&!!document.querySelector('.input-side [data-asset="dualsense-edge"]'));
 await capture("ux25-dse-to-ds4");
 for(const [target,key] of [["DualShock 4","dualshock-4"],["Xbox 360","xbox-one"],["Xbox One","xbox-one"],["DualSense Edge","dualsense-edge"],["Switch Pro","switch-pro"]])
   check("25 输出资产规则 "+target,outputAsset(target)===key);
 await click("输出优先");await click("鼠标");
 for(const id of ["left","right","middle","x1","x2"]){
   const e=document.querySelector<HTMLElement>(`.output-side [aria-label="${({left:"左键",right:"右键",middle:"中键",x1:"侧键 1",x2:"侧键 2"} as Record<string,string>)[id]}"]`)!;
   e.dispatchEvent(new MouseEvent("click",{bubbles:true}));await pause();check("25 鼠标目标 "+id,e.getAttribute("aria-pressed")==="true"&&document.querySelector(`.output-side [data-entity="mouse:${id}"]`)?.getAttribute("aria-pressed")==="true");
 }
 await capture("ux25-mouse");await click("键盘");await capture("ux25-keyboard");
 await route("home");await h.select("虚拟输出目标","Switch Pro");
 const accept=document.querySelector<HTMLElement>('[aria-label="接受模拟行程损失"]');if(accept){accept.click();await pause();}
 await click("生成适配副本");
}
