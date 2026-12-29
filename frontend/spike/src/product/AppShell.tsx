import {InputReconnectContext} from './InputReconnect';
import {WindowControls} from "./WindowControls";
import {LanguageSettings} from './LanguageSettings';
import {ControllerSupport} from './ControllerSupport';
import {useLanguage} from './i18n';
import {outputName} from "./outputName";
import {Brand} from './Brand';
import {useTheme,ThemeSettings} from './Theme';
import {realBackend} from './runtimeMode';
import {WindowCloseSettings} from './WindowCloseSettings';
import {AutoSaveSettings} from './settings';
import {EnvironmentSetupPanel} from './EnvironmentSetup';
import {useStartupEnvironment} from './StartupEnvironment';
import {SessionStartButton} from './SessionStartButton';
import {CalibrationLauncher} from './GameCalibration';
import {VisualModeProvider} from "./VisualMode";
import { useEffect, useState } from "react";
import {
  Gamepad2,
  SlidersHorizontal,
  Orbit,
  Scan,
  Layers3,
  Activity,
  Palette,
  Settings2,
  Save,
  Play,
  Check,
  AlertCircle,
} from "lucide-react";
import { Button } from "@/components/ui/button";
import {
  Dialog,
  DialogContent,
  DialogHeader,
  DialogTitle,
  DialogDescription,
  DialogFooter,
} from "@/components/ui/dialog";
import { useWorkspace } from "./state";
import { Home } from "./Home";
import { MappingEditor } from "./MappingEditor";
import { GyroEditor } from "./GyroEditor";
import { TouchEditor } from "./ModuleOutput";
import { ProfileUI } from "./ProfileUI";
import { DesignSystem, Diagnostics } from "./DesignSystem";
import { Section } from "./controls";
import { devices } from "./model";
const routes = [
  { id: "home", name: "工作台", icon: Gamepad2 },
  { id: "mapping", name: "基础映射", icon: SlidersHorizontal },
  { id: "gyro", name: "空间瞄准", icon: Orbit },
  { id: "touch", name: "触摸板", icon: Scan },
  { id: "profiles", name: "配置库", icon: Layers3 },
  { id: "diagnostics", name: "诊断", icon: Activity },
  ...(import.meta.env.MODE === 'verification' ? [{ id: "design", name: "设计系统", icon: Palette }] : []),
  { id: "settings", name: "设置", icon: Settings2 },
];
export function AppShell() { return <VisualModeProvider><WorkspaceShell/></VisualModeProvider>; }
function WorkspaceShell() {
  const ws = useWorkspace();
  const {language}=useLanguage();
  const appearance=useTheme();
  useStartupEnvironment(ws.draft.output,ws.setNotice);
  const [page, setPage] = useState("home"),
    [apply, setApply] = useState(false);
  useEffect(() => {
    document.documentElement.dataset.direction = "studio";
    location.hash = "home";
    const f = () => { const id=location.hash.slice(1); setPage(routes.some(r=>r.id===id)?id:'home'); };
    addEventListener("hashchange", f);
    return () => removeEventListener("hashchange", f);
  }, []);
  const nav = (id: string) => {
    location.hash = id;
  };
  return (
    <div className="product-shell studio revision21">
      <WindowControls/>
      <nav className="navigation" aria-label="主导航">
        <div className="nav-caption"><Brand/><br/>v0.1</div>
        {routes.map((r) => (
          <a
            href={"#" + r.id}
            key={r.id}
            title={r.name}
            aria-label={r.name}
            aria-current={page === r.id ? "page" : undefined}
          >
            <r.icon size={18} />
            <span>{r.name}</span>
            {page === r.id && <i />}
          </a>
        ))}
        <div className="nav-foot"><section className="freeinput-about" aria-label="关于 FreeInput"><p><b>Free to use</b><span>免费使用</span></p><p><b>Free to modify</b><span>开源 · 自由修改</span></p><p><b>Free to play</b><span>自由游玩</span></p></section>
        </div>
      </nav>
      <div className="content-shell">
        <InputReconnectContext.Provider value={page==='home'&&'retryMonitor' in ws?{retry:ws.retryMonitor,disabled:!ws.selectedDevice||ws.busy||['starting','running'].includes(ws.session.state)}:null}>
        <main id="main-content" aria-label={routes.find(r=>r.id===page)?.name} data-page={page} className={page==="mapping"?"mapping-scroll-shell":""} key={page+language}>
          {page === "home" ? (
            <Home ws={ws} navigate={nav} />
          ) : page === "mapping" ? (
            <MappingEditor key={ws.id+':'+ws.draft.device+':'+ws.draft.output} ws={ws} />
          ) : page === "gyro" ? (
            <GyroEditor ws={ws} />
          ) : page === "touch" ? (
            <TouchEditor ws={ws} />
          ) : page === "profiles" ? (
            <ProfileUI ws={ws} />
          ) : page === "diagnostics" ? (
            <>{realBackend&&<EnvironmentSetupPanel notify={ws.setNotice} output={ws.draft.output}/>}<Diagnostics ws={ws} /></>
          ) : import.meta.env.MODE === 'verification' && page === "design" ? (
            <DesignSystem />
          ) : realBackend ? (<><LanguageSettings/><ThemeSettings {...appearance}/><AutoSaveSettings ws={ws}/><WindowCloseSettings/><ControllerSupport/><Section title="可选插件"><CalibrationLauncher/></Section></>) : (
            <Section
              title="设备状态与帮助"
              description="以下只改变示例列表，不访问真实手柄。切换设备不会丢弃当前 Profile。"
            >
              <div className="toolbar">
                <Button
                  variant="outline"
                  onClick={() => ws.simulateDevices(["dse"])}
                >
                  单个 DSE
                </Button>
                <Button
                  variant="outline"
                  onClick={() => ws.simulateDevices(["dse", "xbox"])}
                >
                  多个设备 · 保留历史
                </Button>
                <Button
                  variant="outline"
                  onClick={() =>
                    ws.simulateDevices(["dse", "xbox", "generic"], true)
                  }
                >
                  多个设备 · 无历史
                </Button>
                <Button
                  variant="outline"
                  onClick={() => ws.simulateDevices([])}
                >
                  没有设备
                </Button>
                <Button
                  variant="outline"
                  onClick={() => ws.setAvailable(!ws.available)}
                >
                  {ws.available ? "模拟后端不可用" : "恢复示例后端"}
                </Button>
              </div>
              <p>
                标题栏支持拖动、双击最大化、系统窗口菜单和边缘缩放。窗口内控件不属于拖动区域。
              </p>
              <p>
                配置保存在独立原型空间；关闭前请保存。设备自动选择不代表自动启动。
              </p>
            </Section>
          )}
        </main></InputReconnectContext.Provider>
        <footer className="savebar">
          <div>
            <span className="save-dot" />
            <strong>
              {ws.dirty
                ? "草稿有更改"
                : ws.applied
                  ? (realBackend?"会话运行中":"已模拟应用")
                  : (realBackend?"已保存并编译":"已保存示例")}
            </strong>
            <small>{realBackend&&ws.autoSave?({saved:'自动保存已开启',waiting:'即将自动保存',saving:'正在保存并编译',invalid:'待补全 · 草稿已保留',error:'保存或应用失败 · 请查看提示',offline:'等待设备连接',paused:'配置已删除 · 编辑后另存新配置',off:'自动保存已关闭'} as Record<string,string>)[ws.autoSaveState]:'手动保存'}{realBackend&&!ws.applied?(ws.session.state==='running'?(ws.autoSave?' · 保存后自动生效':' · 保存后生效'):' · 点击应用并启动'):''}</small>
          </div>
          <div className="toolbar">
            {"stop" in ws&&<Button variant="outline" disabled={ws.session.state!=='running'||('busy' in ws&&ws.busy)} onClick={ws.stop}>停止映射</Button>}
            {(!realBackend||!ws.autoSave||ws.autoSaveState==='error')&&<Button variant="outline" onClick={()=>void ws.save()}>
              <Save data-icon="inline-start" />
              {realBackend?"保存并编译":"保存示例"}
            </Button>}
            {realBackend?<SessionStartButton state={ws.session.state} outputName={ws.session.outputName} launching={'launching' in ws&&ws.launching} disabled={!ws.available||!ws.selectedDevice||('busy' in ws&&ws.busy)} onClick={()=>void ws.apply()}/>:<Button
              disabled={
                !ws.available || !ws.selectedDevice || !!ws.errors.length || ('busy' in ws && ws.busy)
              }
              onClick={() => realBackend ? void ws.apply() : setApply(true)}
            >
              <Play data-icon="inline-start" />
              {realBackend?"应用并启动":"模拟应用"}
            </Button>}
          </div>
        </footer>
      </div>
      {ws.notice && (
        <div className="notice" role="status">
          {/Error:|失败|错误|INVALID|CONFLICT/.test(ws.notice)?<AlertCircle size={16} />:<Check size={16} />}
          {ws.notice}
          <button aria-label="关闭提示" onClick={() => ws.setNotice("")}>
            ×
          </button>
        </div>
      )}
      <Dialog open={!realBackend && apply} onOpenChange={setApply}>
        <DialogContent>
          <DialogHeader>
            <DialogTitle>{realBackend?"启动真实映射会话？":"模拟应用当前草稿？"}</DialogTitle>
            <DialogDescription>
              {realBackend?"先保存并经正式 Parser 校验，再启动 FreeInput。原生窗口会核对隐藏设备与真实输出授权。":"仅保存原型副本，不产生真实输出。"}
            </DialogDescription>
          </DialogHeader>
          <p>
            {ws.draft.name} → {outputName(ws.draft.output)}
          </p>
          <DialogFooter>
            <Button variant="outline" onClick={() => setApply(false)}>
              取消
            </Button>
            <Button
              onClick={() => {
                ws.apply();
                setApply(false);
              }}
            >
              {realBackend?"继续启动":"确认模拟应用"}
            </Button>
          </DialogFooter>
        </DialogContent>
      </Dialog>
    </div>
  );
}
