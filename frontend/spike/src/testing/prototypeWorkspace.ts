
import { useEffect, useState } from "react";
import { initial, parseDraft, validate, type Draft } from "../product/model";
const KEY = "mapper.product-ux.2.1";
export type ProfileEntry = { id: string; draft: Draft };
const encode = (draft: Draft) =>
  JSON.stringify({ schema: "mapper-ux-demo/2.1", draft });
function load() {
  try {
    const x = JSON.parse(localStorage.getItem(KEY) || "null");
    if (x)
      return {
        ...x,
        draft: parseDraft(encode(x.draft)),
        library: x.library.map((p: ProfileEntry) => ({
          ...p,
          draft: parseDraft(encode(p.draft)),
        })),
      };
  } catch {}
  return {
    draft: structuredClone(initial),
    library: [],
    id: "initial",
    saved: "",
    selectedDevice: "dse",
  };
}
export function resolveDevice(online: string[], last: string | null) {
  return online.length === 1
    ? online[0]
    : last && online.includes(last)
      ? last
      : null;
}
export function usePrototypeWorkspace() {
  const [boot] = useState(load),
    [draft, setDraft] = useState<Draft>({
      ...boot.draft,
      device: resolveDevice(["dse"], boot.selectedDevice) ?? boot.draft.device,
    }),
    [library, setLibrary] = useState<ProfileEntry[]>(boot.library),
    [id, setId] = useState<string>(boot.id),
    [saved, setSaved] = useState<string>(
      boot.saved || JSON.stringify(boot.draft),
    ),
    [applied, setApplied] = useState(""),
    [notice, setNotice] = useState("");
  const [online, setOnline] = useState<string[]>(["dse"]),
    [selectedDevice, setSelectedDevice] = useState<string | null>(() =>
      resolveDevice(["dse"], boot.selectedDevice),
    ),
    [available, setAvailable] = useState(true);
  function edit(fn: (d: Draft) => void) {
    setDraft((old) => {
      const next = structuredClone(old);
      fn(next);
      return next;
    });
  }
  function persist(next: Draft = draft, entries = library, nextId = id) {
    localStorage.setItem(
      KEY,
      JSON.stringify({
        draft: next,
        library: entries,
        id: nextId,
        saved: JSON.stringify(next),
        selectedDevice,
      }),
    );
  }
  function save() {
    const e = validate(draft);
    if (e.length) {
      setNotice(e.join("；"));
      return false;
    }
    try {
      const entries = [
        ...library.filter((x) => x.id !== id),
        { id, draft: structuredClone(draft) },
      ];
      persist(draft, entries);
      setLibrary(entries);
      setSaved(JSON.stringify(draft));
      setNotice("已保存原型配置，正式 Profile 未改变");
      return true;
    } catch {
      setNotice("保存失败，请导出文本保留草稿");
      return false;
    }
  }
  function replace(next: Draft, name = next.name) {
    const entries = [
      ...library,
      {
        id: crypto.randomUUID(),
        draft: {
          ...structuredClone(draft),
          name: draft.name + " · 切换前草稿",
        },
      },
    ];
    setLibrary(entries);
    setId(crypto.randomUUID());
    setDraft({ ...structuredClone(next), name });
    setNotice("原草稿已保留在配置库；新副本尚未保存");
    return true;
  }
  function selectProfile(profileId: string) {
    const p = library.find((x) => x.id === profileId);
    if (p) replace(p.draft);
  }
  function selectDevice(device: string) {
    if (!online.includes(device)) return;
    setSelectedDevice(device);
    edit((d) => {
      d.device = device;
    });
  }
  function simulateDevices(ids: string[], forget = false) {
    setOnline(ids);
    const next = resolveDevice(ids, forget ? null : selectedDevice);
    setSelectedDevice(next);
    if (next)
      edit((d) => {
        d.device = next;
      });
  }
  useEffect(() => {
    if (!notice) return;
    const t = setTimeout(() => setNotice(""), 6500);
    return () => clearTimeout(t);
  }, [notice]);
  return {
    draft,
    setDraft,
    edit,
    save,
    replace,
    library,
    id,
    selectProfile,
    deleteProfile:(key:string)=>{if(confirm("删除这个配置？"))setLibrary(rows=>rows.filter(p=>p.id!==key))},
    selectedDevice,
    selectDevice,
    online,
    simulateDevices,
    available,
    setAvailable,
    dirty: JSON.stringify(draft) !== saved,
    applied: applied === JSON.stringify(draft),
    apply: () => {
      if (selectedDevice && available && save()) {
        setApplied(JSON.stringify(draft));
        setNotice("模拟应用成功 · 没有启动映射");
      }
    },
    notice,
    setNotice,
    errors: validate(draft),
  };
}
