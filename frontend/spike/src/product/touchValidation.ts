import {validFlickTuning} from './flickTuning';
import {overlaps} from './touchGeometry';
import type {Draft,TouchRegion} from './model';
export const touchModes=['directional','contact','click','mouse','stick','flick','swipe_up','swipe_right','swipe_down','swipe_left'];
export function validateTouchRegions(d:Draft):string[] {
 if(d.touchAllowOverlap!==undefined&&typeof d.touchAllowOverlap!=='boolean')return ['区域叠加开关无效'];
 if(d.touchRegions===undefined)return [];
 const regions=d.touchRegions;
 if(!Array.isArray(regions)||regions.length>32)return ['最多支持 32 个触摸区域'];
 const ids=new Set<string>();
 for(const r of regions as TouchRegion[]) {
  if(!r||typeof r.id!=='string'||ids.has(r.id)||typeof r.name!=='string'||!Array.isArray(r.rect)||r.rect.length!==4||r.rect.some(n=>!Number.isFinite(n))||r.rect[0]<0||r.rect[1]<0||r.rect[2]<=0||r.rect[3]<=0||r.rect[0]+r.rect[2]>1+1e-9||r.rect[1]+r.rect[3]>1+1e-9||!Array.isArray(r.actions)||r.actions.length>32)return ['触摸区域范围或结构无效'];
  if(!d.touchAllowOverlap&&regions.some(b=>ids.has(b.id)&&overlaps(r.rect,b.rect)))return ['触摸区域存在重叠，请调整范围或开启区域叠加'];
  ids.add(r.id);const actionIds=new Set<string>();
  for(const a of r.actions) {
   if(!a||typeof a.id!=='string'||actionIds.has(a.id)||!touchModes.includes(a.mode)||typeof a.target!=='string'||![a.gain,a.radius,a.minimumSpeed,a.swipeDistance].every(Number.isFinite)||a.gain<=0||a.gain>10000000||a.radius<=0||a.radius>1||a.minimumSpeed<0||a.swipeDistance<=0||a.swipeDistance>1)return ['触摸行为参数无效'];
   if(a.shape!==undefined&&!['circle','region'].includes(a.shape))return ['范围形状无效'];
   if(a.geometry!==undefined&&!['fixed_edge','floating_radius','floating_edge'].includes(a.geometry))return ['触摸中心模式无效'];
   if(a.centerSize!==undefined&&(!Number.isFinite(a.centerSize)||a.centerSize<0||a.centerSize>.8))return ['中心范围应在 0–80%'];
   if(a.flickMode!==undefined&&!['speed','stick'].includes(a.flickMode))return ['FlickStick 模式无效'];
   if(a.originZone!==undefined&&(!Number.isFinite(a.originZone)||a.originZone<0||a.originZone>100))return ['落点区域应在 0–100%'];
   if(a.originShape!==undefined&&!['circle','region','any'].includes(a.originShape))return ['落点区域形状无效'];
   if(a.speedPercent!==undefined&&(!Number.isFinite(a.speedPercent)||a.speedPercent<0||a.speedPercent>100))return ['速度门槛应在 0–100'];
   if(a.flickTuning&&!validFlickTuning(a.flickTuning))return ['FlickStick 参数无效'];
   if(a.outside!==undefined&&!['hold','continue','stop'].includes(a.outside))return ['区域外行为无效'];
   if(a.mouseMode!==undefined&&(!['counts','turns'].includes(a.mouseMode)||!Number.isFinite(a.mouseAmount)||a.mouseAmount!<=0))return ['鼠标移动量无效'];
   if(d.touch&&a.mode==='mouse'&&a.mouseMode==='turns'&&d.counts360<=0)return ['鼠标转圈比例需要 360° count'];
   if(a.mode==='directional'&&a.directions&&Object.entries(a.directions).some(([k,v])=>!['up','right','down','left'].includes(k)||typeof v!=='string'))return ['方向映射无效'];
   actionIds.add(a.id);
   if(d.touch&&a.mode==='flick'&&d.counts360<=0)return ['FlickStick 需要先填写 360° count'];
   if(a.mode==='stick'&&!['pad:left-stick','pad:right-stick'].includes(a.target))return ['触摸摇杆请选择左摇杆或右摇杆'];
  }
 }
 return [];
}
