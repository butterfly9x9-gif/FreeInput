; The build tool supplies a verified payload and exact per-file hashes.
#include "payload.iss"
[Setup]
#ifndef InstallerTest
AppId={{1A053B70-89B0-496A-85AB-A73E91C64818}
#else
AppId=FreeInput-Installer-Fixture
#endif
AppName=FreeInput
AppVersion={#ProductVersion}
AppPublisher=SHUxBUTTERFLY
AppPublisherURL=https://github.com/SHUxBUTTERFLY/FreeInput
DefaultDirName={autopf}\FreeInput
#ifndef InstallerTest
DefaultGroupName=FreeInput
PrivilegesRequired=admin
AppMutex=Global\FreeInput.Desktop.Running,Global\MapperHIDMaestroControlledV2
SetupMutex=Global\FreeInput.Setup.Running
#else
DefaultGroupName=FreeInput Installer Fixture
PrivilegesRequired=lowest
AppMutex=Local\FreeInput.InstallerFixture.Running
SetupMutex=Local\FreeInput.InstallerFixture.Setup
#endif
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.17763
WizardStyle=modern
SetupIconFile={#ProductIcon}
UninstallDisplayIcon={app}\FreeInput.exe
OutputDir={#InstallerOutput}
OutputBaseFilename=FreeInput-{#BuildId}-Setup-x64
Compression=lzma2/fast
SolidCompression=yes
LicenseFile={#LicensePath}
InfoBeforeFile={#InstallInfo}
CloseApplications=no
RestartApplications=no
UninstallLogging=yes

[Languages]
Name: "chinesesimplified"; MessagesFile: "{#ChineseMessages}"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; Flags: unchecked

[Files]
#include "files.iss"

[Icons]
Name: "{group}\FreeInput"; Filename: "{app}\FreeInput.exe"; WorkingDir: "{app}"; Check: Verified
Name: "{group}\FreeInput（普通权限编辑）"; Filename: "{app}\FreeInput.exe"; Parameters: "--standard"; WorkingDir: "{app}"; Check: Verified
Name: "{group}\FreeInput（启动上一版本）"; Filename: "{app}\FreeInput.exe"; Parameters: "--previous"; WorkingDir: "{app}"; Check: Verified and HasPrevious
Name: "{autodesktop}\FreeInput"; Filename: "{app}\FreeInput.exe"; WorkingDir: "{app}"; Tasks: desktopicon; Check: Verified

[INI]
Filename: "{app}\versions.ini"; Section: "Versions"; Key: "Previous"; String: "{code:PreviousValue}"; Flags: uninsdeleteentry uninsdeletesectionifempty; Check: Verified
Filename: "{app}\versions.ini"; Section: "Versions"; Key: "Current"; String: "{#BuildId}"; Flags: uninsdeleteentry uninsdeletesectionifempty; Check: Verified

; No automatic program/driver launch; no wildcard deletion; no user-data paths.
[Code]
var PreviousVersion: String;
    VerificationFailed: Boolean;
function Verified: Boolean;
begin
  Result:=not VerificationFailed;
end;
function ValidVersion(Value: String): Boolean;
var I: Integer;
begin
  Result := False;
  if (Length(Value)=0) or (Length(Value)>96) or (Pos('..',Value)>0) then exit;
  if (Value[1]='.') or (Value[Length(Value)]='.') then exit;
  for I:=1 to Length(Value) do
    if not (((Value[I]>='0') and (Value[I]<='9')) or ((Value[I]>='a') and (Value[I]<='z')) or ((Value[I]>='A') and (Value[I]<='Z')) or (Value[I]='.') or (Value[I]='-')) then exit;
  Result := True;
end;
function PrepareToInstall(var NeedsRestart: Boolean): String;
var Current, ExistingManifest: String;
begin
  Result := '';
  Current := GetIniString('Versions','Current','',ExpandConstant('{app}\versions.ini'));
  PreviousVersion := Current;
  if Current='{#BuildId}' then PreviousVersion:=GetIniString('Versions','Previous','',ExpandConstant('{app}\versions.ini'));
  if not ValidVersion(PreviousVersion) then PreviousVersion:='';
  ExistingManifest := ExpandConstant('{app}\versions\{#BuildId}\RELEASE.json');
  if FileExists(ExistingManifest) and (CompareText(GetSHA256OfFile(ExistingManifest),'{#ReleaseHash}')<>0) then
    Result := '此版本目录已存在不同内容。请使用新的构建编号；不会覆盖现有版本。';
end;
function HasPrevious: Boolean;
var Directory: String;
begin
  Result := False;
  if not ValidVersion(PreviousVersion) then exit;
  Directory := ExpandConstant('{app}\versions\')+PreviousVersion+'\';
  { Match the launcher's HostPath policy. A mixed directory is ambiguous. }
  Result := FileExists(Directory+'FreeInput.Orbit.exe') <> FileExists(Directory+'Mapper.Frontend.exe');
end;
function PreviousValue(Param: String): String;
begin
  Result:=PreviousVersion;
end;
procedure VerifyInstalledFile(Relative, Expected: String);
var Code: Integer;
    Host, Directory: String;
begin
  { AfterInstall exceptions can be caught by Setup. Latch failure instead,
    gate every activation entry, and return a nonzero setup exit code. }
  try
    if CompareText(GetSHA256OfFile(ExpandConstant('{app}\')+Relative),Expected)<>0 then
      VerificationFailed:=True;
    { In-app upgrades must also start the new runtime in read-only probe
      mode before any shortcuts or version pointers are committed. }
    if Verified and (Relative='FreeInput.exe') and (ExpandConstant('{param:FIUPDATE|0}')='1') then begin
      Directory:=ExpandConstant('{app}\versions\{#BuildId}');
      Host:=Directory+'\FreeInput.Orbit.exe';
      if not Exec(Host,'--update-check',Directory,SW_HIDE,ewWaitUntilTerminated,Code) then
        VerificationFailed:=True
      else if Code<>0 then VerificationFailed:=True;
    end;
  except
    VerificationFailed:=True;
  end;
  if VerificationFailed then Log('FREEINPUT_VERIFY_FAILED: '+Relative);
end;
procedure CurStepChanged(Step: TSetupStep);
begin
  if (Step=ssDone) and Verified then
    Log('FREEINPUT_INSTALL_COMPLETE: {#BuildId}; previous='+PreviousVersion);
end;
procedure CurPageChanged(Page: Integer);
begin
  if (Page=wpFinished) and VerificationFailed then begin
    WizardForm.FinishedHeadingLabel.Caption:='安装未完成';
    WizardForm.FinishedLabel.Caption:='程序文件校验失败，未切换启动版本。旧版本和个人配置仍保留，请重新下载安装包修复。';
  end;
end;
function GetCustomSetupExitCode: Integer;
begin
  if VerificationFailed then Result:=1 else Result:=0;
end;
function InitializeUninstall(): Boolean;
begin
#ifndef InstallerTest
  CreateMutex('Global\FreeInput.Setup.Running');
#else
  CreateMutex('Local\FreeInput.InstallerFixture.Setup');
#endif
  Result:=True;
  if not UninstallSilent then
    Result:=MsgBox('卸载只删除 FreeInput 程序与快捷方式。你的配置、布局和诊断会保留；HidHide 和虚拟输出驱动也会保留。继续卸载？',mbConfirmation,MB_YESNO)=IDYES;
end;
