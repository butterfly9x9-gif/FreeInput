import asset0 from "../assets/gamepads/dualsense-edge.svg?url";
import asset1 from "../assets/gamepads/dualsense.svg?url";
import asset2 from "../assets/gamepads/dualshock-4.svg?url";
import asset3 from "../assets/gamepads/joy-con-2.svg?url";
import asset4 from "../assets/gamepads/joy-con.svg?url";
import asset5 from "../assets/gamepads/switch-pro.svg?url";
import asset6 from "../assets/gamepads/xbox-elite-2.svg?url";
import asset7 from "../assets/gamepads/xbox-one.svg?url";
import asset8 from "../assets/gamepads/xbox-series.svg?url";
// Visual metadata only. Never used to identify a physical device or choose a protocol.
export const gamepadAssets = {
  "dualsense-edge": {url: asset0, box: [40.0, 41.0, 1457.0, 951.0]},
  "dualsense": {url: asset1, box: [38.0, 40.0, 1460.0, 952.0]},
  "dualshock-4": {url: asset2, box: [4.0, 49.0, 1527.0, 927.0]},
  "joy-con-2": {url: asset3, box: [348.0, -1.0, 838.0, 1001.0]},
  "joy-con": {url: asset4, box: [341.0, 9.0, 853.0, 988.0]},
  "switch-pro": {url: asset5, box: [69.0, 43.0, 1397.0, 945.0]},
  "xbox-elite-2": {url: asset6, box: [51.0, 19.0, 1433.0, 962.0]},
  "xbox-one": {url: asset7, box: [53.0, 39.0, 1430.0, 943.0]},
  "xbox-series": {url: asset8, box: [59.0, 20.0, 1417.0, 959.0]},
} as const;
export type GamepadAsset = keyof typeof gamepadAssets;
export type VisualIdentity = { visualModel?: string; family?: string; layout?: string };
export function inputAsset(identity: VisualIdentity): {asset: GamepadAsset; representative: boolean} {
  if (identity.visualModel && identity.visualModel in gamepadAssets)
    return {asset: identity.visualModel as GamepadAsset, representative: false};
  const asset = identity.family === "switch" ? "switch-pro" : identity.layout === "sony" ? "dualshock-4" : "xbox-one";
  return {asset, representative: true};
}
export function outputAsset(target: string): GamepadAsset {
  return ({"Xbox One":"xbox-one", "Xbox 360":"xbox-one", "DualShock 4":"dualshock-4", "DualSense Edge":"dualsense-edge", "Switch Pro":"switch-pro", "Switch 2":"switch-pro"} as Record<string,GamepadAsset>)[target] ?? "xbox-one";
}
// Percentages of each unmodified SVG's viewBox. Front-view controls only.
export type Spot = readonly [number, number, number, number?];
const sony = {south:[80,36.5,3.6],east:[86,27.8,3.6],west:[74,27.8,3.6],north:[80,18.8,3.6],up:[20,20,3.3],down:[20,35,3.3],left:[15,27.7,3.3],right:[25,27.7,3.3],"left-stick":[35,48,7.2],"right-stick":[65,48,7.2],touch:[50,19,17.5,14],view:[28,14,2.2,3.3],menu:[72,14,2.2,3.3],lb:[20,5.5,6,3],rb:[80,5.5,6,3]} satisfies Record<string,Spot>;
const xbox = {south:[76,41,3.6],east:[83,32,3.6],west:[69.5,32,3.6],north:[76,22,3.6],up:[36,48,3.3],down:[36,60,3.3],left:[31.5,54,3.3],right:[40.5,54,3.3],"left-stick":[23.5,30,7.2],"right-stick":[63.5,54,7.2],view:[43,31,2.5],menu:[56.5,31,2.5],lb:[23,5.8,6.5,3],rb:[77,5.8,6.5,3]} satisfies Record<string,Spot>;
export function assetSpots(key: GamepadAsset): Record<string, Spot> {
  if(key === "dualsense" || key === "dualsense-edge") return sony;
  if(key === "dualshock-4") return {...sony,south:[81,40,3.6],east:[88,29.5,3.6],west:[74.5,29.5,3.6],north:[81,19.5,3.6],up:[19,21,3.3],down:[19,38,3.3],left:[13.5,29.5,3.3],right:[24.5,29.5,3.3],"left-stick":[34,52,7.8],"right-stick":[66,52,7.8],touch:[50,20,17.2,13],view:[29,15,2,4],menu:[71,15,2,4],lb:[20,4,6,2.6],rb:[80,4,6,2.6]};
  if(key === "switch-pro") return {...xbox,south:[76,39,3.7],east:[83,29,3.7],west:[69,29,3.7],north:[76,19,3.7],up:[35,43,3],down:[35,57,3],left:[30,50,3],right:[40,50,3],"left-stick":[23,29,7.2],"right-stick":[63.5,51,7.2],view:[39,17,2.7],menu:[60.8,17,2.7]};
  if(key === "joy-con" || key === "joy-con-2") {
    const j2=key === "joy-con-2";
    return {south:[79.2,j2?37.4:40.3,4.3],east:[88,j2?29.6:32.5,4.3],west:[70.5,j2?29.6:32.5,4.3],north:[79.2,j2?22:24.7,4.3],up:[20.5,j2?46:48.5,4.3],down:[20.5,j2?61.5:63.5,4.3],left:[11.7,j2?53.7:56,4.3],right:[29.2,j2?53.7:56,4.3],"left-stick":[20.5,j2?29:30.8,8.8],"right-stick":[79.2,j2?55.5:58.2,8.8],view:[31,16.5,4,2],menu:[68.5,16.2,3.5],lb:[22,5,9,3.5],rb:[78,5,9,3.5]};
  }
  return xbox;
}
export function controlSlot(id: string) {
 return ({"pad:fn-left":"FnL","pad:fn-right":"FnR","pad:system":"PS","pad:mute":"Mute","pad:ls":"L3","pad:rs":"R3","pad:back-left":"BackL","pad:back-right":"BackR",Cross:"south",Circle:"east",Square:"west",Triangle:"north",Up:"up",Down:"down",Left:"left",Right:"right",L1:"lb",R1:"rb",L2:"lt",R2:"rt",LS:"left-stick",RS:"right-stick",Touch:"touch",Menu:"menu",View:"view"} as Record<string,string>)[id] ?? id.replace("pad:","");
}
