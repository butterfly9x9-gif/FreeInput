# Build FreeInput Orbit / 构建新版

[Candidate packaging / 候选包](ORBIT-RELEASE.zh-CN.md) · [P7 交付与边界](REFACTOR-P7.zh-CN.md) · [V1 build / 旧版构建](BUILDING-V1.md)

## Desktop / 桌面开发

Use a fresh build path inside the source tree. Install Windows x64, PowerShell 7, Visual Studio C++ tools with Windows SDK, CMake, .NET 10 SDK with NativeAOT prerequisites, Node.js, Edge, WebView2 Evergreen and x64 CPython with pip. Use a Python version with wheels for every [pinned OCR dependency](../frontend/Orbit/Capture/requirements.txt). The reference build uses CPython 3.14. NuGet, GameInput and Python packages must be available through configured sources or local caches.

以下命令在仓库根目录使用 PowerShell 7 执行。开发构建目录需在仓库内且尚未创建。首次需要恢复依赖。完整 OCR 依赖可用 `-OcrRuntime` 指向已准备的本地 `ocr-runtime.json`，仅供构建，勿放入发行包。使用 GameInput SDK 缓存时传入 `-GameInputDirectory`。

Check `dotnet --list-sdks` first. A runtime-only installation also provides `dotnet.exe`. If the SDK is installed elsewhere, pass its full executable path via `-Dotnet` to the build or release script. For manual CMake tests, use that path for `FI_TEST_DOTNET`.

```powershell
dotnet --list-sdks
./tools/build-mapping.ps1 -BuildDirectory build/orbit-dev
./build/orbit-dev/standalone/FreeInput.Orbit.exe
```

This is a development build. For a distributable build use the release workflow below. The Orbit release workflow adds the launcher, guides, licenses and inventory. Run browser tests with Node able to resolve `playwright` from the **external build tree**. For example, install the dependency in your external tools directory and point `NODE_PATH` to its `node_modules` folder.

## Backend without the desktop / 独立后端

The public C ABI exposes the mapping workspace, plan validation, replay and Windows runtime. The example below runs the offline tests and installs the SDK in a separate directory. It does not start live mapping. The Windows tests use .NET tooling. The official desktop frontend is optional.

```powershell
cmake -S . -B build/backend -A x64 -DFI_TEST_LIVE=ON -DBUILD_TESTING=ON -DFI_TEST_DOTNET="$((Get-Command dotnet).Source)"
cmake --build build/backend --config Release --parallel 6
ctest --test-dir build/backend -C Release --output-on-failure
cmake --install build/backend --config Release --prefix build/sdk
```

[Mapping SDK](../sdk/mapping/README.md) · [Windows runtime](../sdk/runtime/README.md) · [Portable modules](../sdk/README.md) · [FreeHid](../sdk/hid/README.md) · [Spatial aiming](SPATIAL_AIM.md)

## Candidate / 发行候选

Choose a **new external** path, preferably short. Include both installer arguments only when building setup. Source snapshots may include uncommitted files. Inspect the exported inventory before sharing.

```powershell
node -p "require.resolve('playwright')"
./tools/release-mapping.ps1 -Destination X:/fi-rc -Version 0.2.1
./tools/verify-release.ps1 -Package X:/fi-rc/portable
```

Use [the release procedure](ORBIT-RELEASE.zh-CN.md) for the pinned installer compiler and translation, file lists, and pre-release checks. Do not publish the working directory, local Git history or test logs. [Player installation](INSTALLATION.md) uses the complete packaged build.
