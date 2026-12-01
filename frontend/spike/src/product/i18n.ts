import {useSyncExternalStore} from 'react';
import english from './locales/en.json';
export type Language='system'|'zh-CN'|'en';
export const LANGUAGE_KEY='freeinput.settings.language.v1';
const EVENT='freeinput:language-changed';
const catalog=english as Record<string,string>;
declare global {interface Window{__freeinputSystemLanguage?:string}}
export function readLanguage():Language{try{const value=localStorage.getItem(LANGUAGE_KEY);return value==='en'||value==='zh-CN'?value:'system'}catch{return 'system'}}
export function resolveLanguage(preference:Language,system:string):'zh-CN'|'en'{return preference==='system'?(/^zh(?:-|$)/i.test(system)?'zh-CN':'en'):preference}
export function currentLanguage(){return resolveLanguage(readLanguage(),typeof window==='undefined'?'en':window.__freeinputSystemLanguage??navigator.language)}
export function applyLanguage(){if(typeof document!=='undefined')document.documentElement.lang=currentLanguage()}
export function setLanguage(value:Language){localStorage.setItem(LANGUAGE_KEY,value);applyLanguage();window.dispatchEvent(new Event(EVENT));window.dispatchEvent(new Event('freeinput:preferences-changed'))}
function subscribe(listener:()=>void){window.addEventListener(EVENT,listener);window.addEventListener('languagechange',listener);return()=>{window.removeEventListener(EVENT,listener);window.removeEventListener('languagechange',listener)}}
export function useLanguage(){const value=useSyncExternalStore(subscribe,()=>readLanguage()+':'+currentLanguage());return {preference:value.split(':')[0] as Language,language:currentLanguage(),setLanguage}}
const escape=(s:string)=>s.replace(/[.*+?^${}()|[\]\\]/g,'\\$&');
const templates=Object.entries(catalog).filter(([key])=>/\{\d+\}/.test(key)).map(([key,text])=>{
 const slots=[...key.matchAll(/\{(\d+)\}/g)].map(m=>Number(m[1]));
 return {re:new RegExp('^'+key.split(/\{\d+\}/).map(escape).join('([\\s\\S]*?)')+'$'),text,slots,literal:key.replace(/\{\d+\}/g,'').length};
}).sort((a,b)=>b.literal-a.literal);
export function translateText(value:string,language=currentLanguage()):string{
 if(language!=='en'||!/[\u3400-\u9fff]/.test(value))return value;
 const trim=value.trim(),normal=trim.replace(/\s+/g,' ');
 const exact=catalog[trim]??catalog[normal];
 if(exact!==undefined)return value.replace(trim,exact);
 for(const rule of templates){const match=rule.re.exec(trim);if(match)return value.replace(trim,rule.text.replace(/\{(\d+)\}/g,(_,id)=>{const index=rule.slots.indexOf(Number(id));return index<0?'':match[index+1]}))}
 // Composed category headings contain only controlled labels. Translate parts;
 // do not substitute words inside arbitrary user text or diagnostic records.
 for(const separator of [' · ',' → '])if(trim.includes(separator)){const parts=trim.split(separator);if(parts.every(p=>catalog[p]!==undefined||!/[\u3400-\u9fff]/.test(p)))return value.replace(trim,parts.map(p=>catalog[p]??p).join(separator))}
 const prefix=Object.keys(catalog).filter(k=>/[:：]$/.test(k)&&trim.startsWith(k)).sort((a,b)=>b.length-a.length)[0];
 if(prefix)return value.replace(trim,catalog[prefix]+' '+trim.slice(prefix.length).trimStart());
 return value; // Preserve unknown diagnostics/user data; never guess or change a model value.
}
export function verbatim<T>(value:T):T{return value}
export function translateDisplay<T>(value:T,mode?:string):T{
 if(mode==='no')return value;
 if(typeof value==='string')return translateText(value) as T;
 if(Array.isArray(value))return value.map(item=>translateDisplay(item)) as T;
 return value;
}
export function untranslatedMessages(values:string[]){return values.filter(value=>/[\u3400-\u9fff]/.test(translateText(value,'en')))}
