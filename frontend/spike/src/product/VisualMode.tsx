import {createContext, useContext, useState, type ReactNode} from "react";
type Mode = "artwork" | "controls";
const Context = createContext<{mode:Mode;setMode:(mode:Mode)=>void}>({mode:"controls",setMode:()=>{}});
export function VisualModeProvider({children}:{children:ReactNode}) {
 const [mode,set] = useState<Mode>(()=>"controls");
 return <Context.Provider value={{mode,setMode:v=>{set(v);localStorage.setItem("mapper.visual-comparison",v)}}}>{children}</Context.Provider>;
}
export const useVisualMode = ()=>useContext(Context);
export function VisualModeSwitch() { return null; }
