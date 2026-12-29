import {useLayoutEffect,useRef,type ReactNode} from 'react';
export function RelationList({children}:{children:ReactNode}){
 const ref=useRef<HTMLDivElement>(null);
 useLayoutEffect(()=>{
  const list=ref.current;if(!list)return;
  const rows=Array.from(list.children) as HTMLElement[];
  const measure=()=>{list.style.maxHeight=`${rows.slice(0,3).reduce((height,row)=>height+row.getBoundingClientRect().height,0)}px`;};
  const observer=new ResizeObserver(measure);rows.forEach(row=>observer.observe(row));measure();
  return()=>observer.disconnect();
 },[children]);
 return <div ref={ref} className="relation-detail-list">{children}</div>;
}
