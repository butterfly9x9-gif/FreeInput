# FreeInput Orbit · 许可与第三方组件 / Licenses & components

[简体中文指南](START-HERE.zh-CN.md) · [English guide](START-HERE.md)

下表从完整候选包根目录查找文件。安装版请进入 `versions\<构建编号>\`。源码中的 `LICENSE` 适用于 FreeInput 自有代码。其他项目保留各自的许可和署名。

Paths are relative to the portable root or the installed version directory. FreeInput's own code is MIT-licensed. Third-party components retain their respective terms and notices.

| 组件 / Component | 包内资料 / Files and scope |
|---|---|
| FreeInput · SHUxBUTTERFLY & contributors | `licenses/FreeInput-MIT.txt` |
| [Lua 5.4.8](https://www.lua.org/ftp/) | `licenses/lua/LICENSE.txt` · 仅用于自定义滤波 / Restricted filter runtime, statically linked. |
| [FreeHid](https://github.com/butterfly9x9-gif/FreeHid) / HID references | `licenses/controller-protocols/README.md` and adjacent SDL, OpenController and ExtendInput texts. Protocol references, including modifications. |
| HIDMaestro 2.0.3 | `licenses/LICENSE` and `licenses/THIRD-PARTY-NOTICES.txt` cover the output SDK and its upstream material including usbip-win2 and DsHidMini. |
| [HidHide](https://github.com/nefarius/HidHide) | `licenses/hidhide/README.md` records the optional external installer. The installer binary is downloaded separately at the user's request. |
| .NET, Windows Desktop, WebView2 SDK | `licenses/managed/inventory.json` and per-version subfolders. The Evergreen WebView2 Runtime is a system prerequisite. |
| Microsoft Visual C++ runtime | The native components use the Microsoft VC runtime DLLs shipped in the app and OCR directories. See Microsoft's [redistribution documentation](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files). |
| CPython | `Capture/Runtime/LICENSE.txt` and the versioned Python DLL in that directory. The embedded interpreter runs the local OCR worker. |
| [RapidOCR](https://pypi.org/project/rapidocr-onnxruntime/1.2.3/) | `licenses/rapidocr/README.md`, `LICENSE.txt` and `models.sha256` in that directory. RapidOCR Authors, Apache-2.0. Detection, orientation and recognition ONNX models derived from [PaddleOCR](https://github.com/PaddlePaddle/PaddleOCR). See [upstream attribution](https://github.com/RapidAI/RapidOCR#models). |
| Python OCR dependencies | `licenses/ocr.json` lists actual package versions, notice paths and model hashes. Full texts remain under `Capture/Runtime/packages/`. Includes ONNX Runtime, OpenCV, NumPy, Pillow, PyYAML, Shapely, pyclipper, FlatBuffers, packaging, protobuf and six. |
| Inno Setup | `Inno-Setup-LICENSE.txt` accompanies the Windows setup executable in the installer distribution. It is separate from the portable runtime. |

旧版 V1 源码另含 Gamepad Line Art Pack 的 SVG 子集和 `frontend/spike/src/assets/gamepads/LICENSE.txt`，以及 `third_party/frontend-notices/`。这些旧版资源与 Orbit 运行包分开管理。

**核验方法。** 在源码中可查看 `third_party/rapidocr/`、`third_party/controller_protocols/`、`third_party/hidhide/` 和 `frontend/Orbit/Capture/requirements.txt`。包内 `RELEASE.json` 记录随附文件及摘要。安装器目录另有 `INSTALLER.json` 与 `SHA256SUMS.txt`。请保留各组件随附的完整声明。

**Verification.** The source tree contains the reference notices and OCR requirements at the paths above. The runtime inventory is in `RELEASE.json`. Setup has a separate installer identity and checksums. Retain the original component notices when copying the distribution.
