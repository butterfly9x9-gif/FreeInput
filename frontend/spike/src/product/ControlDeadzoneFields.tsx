import {NumberField} from './controls';
export function ControlDeadzoneFields({value,onChange}:{value:{inner:number;outer:number};onChange:(v:{inner:number;outer:number})=>void}){
 return <section className="region-deadzone-fields"><h3>控件死区</h3><div className="region-number-pair"><NumberField slider={false} label="内死区" value={value.inner} min={0} max={value.outer-1} unit="%" onChange={inner=>onChange({...value,inner})}/><NumberField slider={false} label="外死区边界" value={value.outer} min={value.inner+1} max={100} unit="%" onChange={outer=>onChange({...value,outer})}/></div></section>;
}
