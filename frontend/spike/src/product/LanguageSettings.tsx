import {Section} from './controls';
import {useLanguage,type Language} from './i18n';
export function LanguageSettings(){const {preference,setLanguage}=useLanguage();return <Section eyebrow="LANGUAGE" title="语言"><label>界面语言<select aria-label="界面语言" value={preference} onChange={e=>setLanguage(e.target.value as Language)}><option value="system">跟随系统</option><option value="zh-CN" translate="no">简体中文</option><option value="en" translate="no">English</option></select></label><p className="hint">立即生效。配置名称、自定义控件名称与原始诊断记录保持原文；切换语言不会更改映射或重启会话。</p></Section>}
