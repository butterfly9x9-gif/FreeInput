param([string]$Package='build/v03/runtime',[string]$Evidence='build/dse-service-regression')
$ErrorActionPreference='Stop'
New-Item -ItemType Directory -Force $Evidence | Out-Null
$adapter=Join-Path $Package 'service/adapter.ps1'
$backend=Join-Path $Package 'backend'
function Request($q,$name){
 $request=Join-Path $Evidence "$name-request.json"; $response=Join-Path $Evidence "$name-response.json"
 $q|ConvertTo-Json -Depth 70|Set-Content -Encoding UTF8 $request
 & powershell -NoProfile -ExecutionPolicy Bypass -File $adapter -RequestPath $request -BackendRoot $backend > $response
 $result=Get-Content $response -Raw -Encoding UTF8|ConvertFrom-Json
 if(!$result.ok){throw $result.error}; return $result.result
}
# Read-only enumeration and compilation; no virtual device, session or visibility changes.
$device=@(Request @{method='devices'} 'devices'|Where-Object Driver -eq 'ps5-wired-dualsense-edge')
if($device.Count -ne 1){throw 'Connect exactly one DSE USB for this service regression'}
$pairs=[ordered]@{Cross='south';Circle='east';Square='west';Triangle='north';Up='up';Down='down';Left='left';Right='right';L1='lb';R1='rb';L2='lt';R2='rt';LS='left-stick';RS='right-stick';L3='ls';R3='rs';View='view';Menu='menu';PS='system';Mute='mute';FnL='fn-left';FnR='fn-right';BackL='back-left';BackR='back-right'}
$buttons=[ordered]@{}
foreach($p in $pairs.GetEnumerator()){$buttons[$p.Key]=@(@{id="self-$($p.Key)";target="pad:$($p.Value)";type='press';ms=200})}
$draft=@{name='DSE complete service regression';output='DualSense Edge';counts360=1000;buttons=$buttons;exclusive=@{};gyroEnabled=$false;touch=$false;touchPassthrough=$false;stick=@{inner=8;outer=98;points=@(@{x=0;y=0},@{x=1;y=1})}}
$result=Request @{method='compile';deviceKey=$device[0].Key;draft=$draft} 'compile'
if(@($result.logical.mappings).Count -ne 24){throw 'Expected all 24 mappings in logical configuration'}
$profile=Join-Path $Evidence 'profile.json'
$result.profile|ConvertTo-Json -Depth 70|Set-Content -Encoding UTF8 $profile
& (Join-Path $backend 'build/v1-win/Release/mapper_pc_app.exe') --check-profile $profile
if($LASTEXITCODE){throw 'Production Parser rejected DSE service Profile'}
Write-Output 'PASS packaged service: actual DSE identity, 24 self mappings, JSON roundtrip and production Parser'
