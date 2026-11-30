import {useLayoutEffect,useRef,useState} from 'react';

// Match native fieldset inheritance, including the first-legend exception.
export function isFieldsetDisabled(element:Element|null):boolean {
 for(let parent=element?.parentElement;parent;parent=parent.parentElement){
  if(parent.tagName!=='FIELDSET'||!parent.hasAttribute('disabled'))continue;
  const legend=Array.from(parent.children).find(child=>child.tagName==='LEGEND');
  if(!legend?.contains(element))return true;
 }
 return false;
}

// Custom spans/SVG handles do not inherit native disabled or tab-order behavior.
export function useFieldsetDisabled<T extends Element>() {
 const ref=useRef<T>(null),[disabled,setDisabled]=useState(false);
 useLayoutEffect(()=>{
  const update=()=>setDisabled(isFieldsetDisabled(ref.current));
  update();
  const observer=new MutationObserver(update);
  for(let parent=ref.current?.parentElement;parent;parent=parent.parentElement){
   if(parent.tagName==='FIELDSET')observer.observe(parent,{attributes:true,attributeFilter:['disabled']});
  }
  return ()=>observer.disconnect();
 });
 return {ref,disabled};
}
