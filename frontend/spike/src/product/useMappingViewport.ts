import {useLayoutEffect} from 'react';
// Allocate from the actual content viewport, excluding navigation/savebar.
// Selection and mapping type never enter this sizing calculation.
export function useMappingViewport(){
 useLayoutEffect(()=>{const root=document.getElementById('main-content');if(!root)return;
 const measure=()=>{const style=getComputedStyle(root),heading=root.querySelector<HTMLElement>('.mapping-heading');const h=heading?.getBoundingClientRect().height??50;
 const available=root.clientHeight-parseFloat(style.paddingTop)-parseFloat(style.paddingBottom)-h;
 root.style.setProperty('--mapping-edit-height',`${Math.max(160,available-288)}px`);};
 const observer=new ResizeObserver(measure);observer.observe(root);measure();return()=>observer.disconnect();
 },[]);
}
