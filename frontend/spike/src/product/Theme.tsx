import {useEffect,useState} from 'react';
import {Section} from './controls';
export type Theme='dark'|'light'|'mono';
const KEY='freeinput.settings.theme.v1';
export function readTheme():Theme{try{const t=localStorage.getItem(KEY);return t==='light'||t==='mono'?t:'dark'}catch{return 'dark'}}
export function applyTheme(theme:Theme){document.documentElement.dataset.theme=theme;document.documentElement.classList.toggle('dark',theme!=='light');document.documentElement.style.colorScheme=theme==='light'?'light':'dark'}
export function useTheme(){const [theme,set]=useState(readTheme);useEffect(()=>applyTheme(theme),[theme]);return {theme,setTheme:(t:Theme)=>{set(t);try{localStorage.setItem(KEY,t);window.dispatchEvent(new Event('freeinput:preferences-changed'))}catch{}}}}
export function ThemeSettings({theme,setTheme}:{theme:Theme;setTheme:(t:Theme)=>void}){return <Section eyebrow="APPEARANCE" title="外观"><label>显示模式<select aria-label="显示模式" value={theme} onChange={e=>setTheme(e.target.value as Theme)}><option value="dark">深色</option><option value="light">浅色</option><option value="mono">纯色（黑白）</option></select></label></Section>}
