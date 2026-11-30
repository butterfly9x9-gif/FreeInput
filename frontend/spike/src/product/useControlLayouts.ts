import {useEffect,useState} from 'react';
import {layoutEvent} from './controlLayouts';
export function useControlLayouts(){const [revision,setRevision]=useState(0);useEffect(()=>{const update=()=>setRevision(n=>n+1);window.addEventListener(layoutEvent,update);return()=>window.removeEventListener(layoutEvent,update)},[]);return revision;}
