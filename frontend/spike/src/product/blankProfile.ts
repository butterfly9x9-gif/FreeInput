import {initial,type Draft} from './model';

// New profiles keep only the selected endpoints, never the old mappings.
export function blankProfile(device:string,output:string):Draft {
 return {...structuredClone(initial),name:'新配置',device,output,
  buttons:{},exclusive:{},stickDirections:{},stickRings:{},
  gyroEnabled:false,gyroConfigured:false,
  touch:false,touchConfigured:false,touchPassthrough:false,touchRegions:[],
  routes:{simple:'',quaternion:'',touch:{}}};
}
