type Helpers=Parameters<typeof import("./review23-test").review23>[0];
const pause=()=>new Promise(r=>setTimeout(r,200));
export async function reviewControls({click,route,capture,check,request}:Helpers) {
 await request("test.viewport",{width:1280,height:820,scale:1});
 await click("控件布局");await route("home");await capture("comparison-workbench");
 for(const device of ['dse','xbox','switch','generic']) {
  await route("home");const picker=document.getElementById('asset-demo-device') as HTMLSelectElement;
  picker.closest('details')!.open=true;picker.value=device;picker.dispatchEvent(new Event('change',{bubbles:true}));await pause();
  await route('mapping');await click('输入优先');
  const canvas=document.querySelector('.input-side .control-layout')!;
  check('控件布局存在 '+device,!!canvas);
  check('编辑页保持设备名称 '+device,document.querySelector('.input-side h2,.input-side h3')?.textContent===({dse:'DualSense Edge',xbox:'Xbox Controller',switch:'Switch Pro',generic:'Generic HID'} as Record<string,string>)[device]);
  canvas.scrollIntoView({block:'center'});await pause();
  for(const c of canvas.querySelectorAll<SVGGraphicsElement>('[data-control]')) {
   const r=c.getBoundingClientRect(),hit=document.elementFromPoint((r.left+r.right)/2,(r.top+r.bottom)/2)?.closest('[data-control]');
   check('分组热点不遮挡 '+device+' '+c.dataset.control,hit===c);
   c.dispatchEvent(new MouseEvent('click',{bubbles:true}));await pause();
   check('分组选择联动 '+device+' '+c.dataset.control,c.getAttribute('aria-pressed')==='true'&&document.querySelector(`.input-side [data-entity="${c.dataset.control}"]`)?.getAttribute('aria-pressed')==='true');
  }
  await capture('comparison-'+device);
  const selected=canvas.querySelector('[aria-pressed=true]')?.getAttribute('data-control');
  await click('设备线稿');await click('控件布局');
  check('切换保留选择 '+device,document.querySelector('.input-side .control-layout [aria-pressed=true]')?.getAttribute('data-control')===selected);
 }
 await click('均衡');await capture('comparison-balanced');await click('输出优先');await click('鼠标');
 for(const id of ['left','right','middle','x1','x2']) {
  const c=document.querySelector<SVGGraphicsElement>(`.segmented-mouse [data-control="mouse:${id}"]`)!;
  // Mouse button paths are concave around the wheel; probe known interior points.
  const svg=c.ownerSVGElement!,pt=svg.createSVGPoint();
  [pt.x,pt.y]=({left:[95,90],right:[185,90],middle:[140,90],x1:[57,140],x2:[57,205]} as Record<string,number[]>)[id];
  svg.scrollIntoView({block:'center'});await pause();const screen=pt.matrixTransform(svg.getScreenCTM()!);
  check('鼠标实际区域命中 '+id,document.elementFromPoint(screen.x,screen.y)?.closest('[data-control]')===c);
  c.dispatchEvent(new MouseEvent('click',{bubbles:true}));await pause();check('鼠标分区选择 '+id,c.getAttribute('aria-pressed')==='true');
 }
 const badge=document.querySelector<HTMLElement>('.input-side .summary-symbol')!;
 check('菜单输入折叠标识不溢出',badge.scrollWidth<=badge.clientWidth&&badge.scrollHeight<=badge.clientHeight);
 await capture('comparison-mouse');await click('设备线稿');
 check('鼠标切换保留侧键',document.querySelector('.mouse-side-actions [aria-pressed=true]')?.getAttribute('aria-label')==='侧键 2');
 await capture('comparison-mouse-original');await click('控件布局');await route('home');
 const picker=document.getElementById('asset-demo-device') as HTMLSelectElement;picker.value='dse';picker.dispatchEvent(new Event('change',{bubbles:true}));await pause();
}
