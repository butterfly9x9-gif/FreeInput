import {Children,isValidElement,useState,useEffect,type ReactNode} from 'react';
// Browsing another source must not replace the selected input or edit a mapping.
export function RelationPager({children,activeId,resetKey}:{children:ReactNode;activeId?:string;resetKey:string}){
 const rows=Children.toArray(children).filter(isValidElement);
 const keys=rows.map(row=>String(row.props && (row.props as Record<string,unknown>)['data-relation-id'] || row.key));
 const [viewed,setViewed]=useState(activeId);
 useEffect(()=>setViewed(activeId),[activeId,resetKey]);
 const index=Math.max(0,keys.indexOf(viewed??''));
 return <div className="relation-pager">
  <div className="relation-page-controls"><button aria-label="上一条关系" disabled={index===0} onClick={()=>setViewed(keys[index-1])}>‹</button><span>{rows.length?index+1:0} / {rows.length}</span><button aria-label="下一条关系" disabled={index>=rows.length-1} onClick={()=>setViewed(keys[index+1])}>›</button></div>
  <div className="relation-detail-list">{rows[index]}</div>
 </div>;
}
