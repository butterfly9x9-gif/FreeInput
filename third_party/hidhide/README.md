# HidHide installer provenance

FreeInput does not bundle or silently deploy HidHide. The environment page offers
an explicit download of the official Windows x64 release 1.5.230.0:

- Release: https://github.com/nefarius/HidHide/releases/tag/v1.5.230.0
- Asset: https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe
- Size: 8,078,016 bytes
- SHA-256: `F4BBBCB82E6258641B887C74BC81C4C5F66E4AA811808DFC304347687B7605F6`
- Authenticode publisher: `Nefarius Software Solutions e.U.`

Verified against the official asset on 2026-11-30. Both the pinned content hash
and a Windows-valid publisher signature are checked after download and again
before opening the installer. A successful download does not imply installation.
Updates require review; do not substitute an unchecked latest-release URL.
Installation requires a separate user confirmation and Windows elevation;
FreeInput does not pass silent install switches or reboot the machine.

HidHide retains its upstream license and installer terms. This directory contains
provenance only, not its binaries or source. Official setup documentation:
https://docs.nefarius.at/projects/HidHide/Simple-Setup-Guide/
