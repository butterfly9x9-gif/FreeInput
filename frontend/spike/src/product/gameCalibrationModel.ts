export type GameCalibration={schema:1;id:string;name:string;output:string;game:string;created:string;method:'perspective-rotation-lut-v1';width:number;height:number;focalPixels:number;closureErrorDegrees:number;validationErrorPercent:number;limitations:string[];response:{version:1;horizontal_sign:number;vertical_sign:number;curves:[number,number][][]}};
export const personaNames:Record<string,string>={'xbox-one-original':'Xbox One','xbox-360-wired':'Xbox 360','dualshock-4-v2':'DualShock 4','dualsense-edge':'DualSense Edge'};
export function validGameCalibration(value:unknown):value is GameCalibration{
 const c=value as GameCalibration;
 if(!c||c.schema!==1||c.method!=='perspective-rotation-lut-v1'||typeof c.name!=='string'||!c.name.trim()||c.name.length>100||typeof c.id!=='string'||!personaNames[c.output]||!Number.isFinite(c.closureErrorDegrees)||c.closureErrorDegrees<0||c.closureErrorDegrees>4||!Number.isFinite(c.validationErrorPercent)||c.validationErrorPercent<0||c.validationErrorPercent>12)return false;
 const r=c.response;if(!r||r.version!==1||![1,-1].includes(r.horizontal_sign)||![1,-1].includes(r.vertical_sign)||!Array.isArray(r.curves)||r.curves.length!==4)return false;
 return r.curves.every(curve=>Array.isArray(curve)&&curve.length>=3&&curve.length<=128&&curve[0]?.[1]===0&&curve.at(-1)?.[0]===1&&curve.every((p,i)=>Array.isArray(p)&&p.length===2&&p.every(Number.isFinite)&&p[0]>=0&&p[0]<=1&&p[1]>=0&&p[1]<=5729&&(i===0||p[0]>curve[i-1][0]&&p[1]>curve[i-1][1])));
}
