import {applyTheme,readTheme} from './product/Theme';
import {applyLanguage} from './product/i18n';
import { createRoot } from "react-dom/client";
import { AppShell } from "./product/AppShell";
import "./style.css";
import "./product/responsive-workspace.css";
applyTheme(readTheme());
applyLanguage();
createRoot(document.getElementById("root")!).render(<AppShell />);
if (import.meta.env.MODE==='verification' && new URLSearchParams(location.search).has("test") && !new URLSearchParams(location.search).has("input-review"))
  void import("./product/review-monitor-test");


if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has("integration-test"))void import("./product/integration-test");

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has("gyro-review"))void import("./product/gyro-review-test");

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has("touch-review"))void import("./product/touch-review-test");

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has("input-review"))void import("./product/input-review-test");

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has("offline-review"))void import("./product/offline-review-test");

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has('main-review')&&!new URLSearchParams(location.search).has('layout-review')&&!new URLSearchParams(location.search).has('language-review'))void import('./product/main-review-test');

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has('language-review'))void import('./product/language-review-test');

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has('layout-review'))void import('./product/layout-review-test');

if(import.meta.env.MODE==='verification'&&new URLSearchParams(location.search).has('mapping-review'))void import('./product/mapping-review-test');
