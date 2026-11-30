param([string]$App='build/integration-windows/Debug/mapper_pc_app.exe')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/mapper-ui-profile.ps1"
$checks=0
foreach($direction in 'up','right','down','left') {
    foreach($source in 'cross','L2_analog','left_stick_x',"dpad_$direction") {
        $c=New-MapperUiConfiguration;$c.output_persona='dualsense-edge'
        $c.mappings=@([pscustomobject]@{id='test';input=$source;target_type='gamepad';target="dpad_$direction";axis_direction=1})
        $p=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'
        $file=[IO.Path]::GetTempFileName()
        try { $p|ConvertTo-Json -Depth 60|Set-Content $file -Encoding UTF8; & $App --check-profile $file | Out-Null; if($LASTEXITCODE){throw "Rejected $source -> $direction"};$checks++ } finally {Remove-Item -LiteralPath $file}
    }
    foreach($type in 'keyboard','mouse_button') {
        $c=New-MapperUiConfiguration;$c.output_persona='none'
        $c.mappings=@([pscustomobject]@{id='test';input="dpad_$direction";target_type=$type;target=$(if($type -eq 'keyboard'){'65'}else{'1'})})
        $p=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'
        $file=[IO.Path]::GetTempFileName()
        try { $p|ConvertTo-Json -Depth 60|Set-Content $file -Encoding UTF8; & $App --check-profile $file | Out-Null; if($LASTEXITCODE){throw "Rejected $direction -> $type"};$checks++ } finally {Remove-Item -LiteralPath $file}
    }
}
foreach($mapping in @(
    @{id='test';input='dpad_hat';target_type='keyboard';target='65'},
    @{id='test';input='left_stick_x';target_type='gamepad';target='dpad_up'},
    @{id='test';input='cross';target_type='gamepad';target='dpad_hat'})) {
    $c=New-MapperUiConfiguration;$c.output_persona='dualsense-edge';$c.mappings=@([pscustomobject]$mapping)
    $rejected=$false;try{$null=ConvertTo-MapperUiProfile $c 'ps5-wired-dualsense-edge'}catch{$rejected=$true}
    if(!$rejected){throw 'Ambiguous direction accepted'};$checks++
}
Write-Output "DPAD_PROFILE_CONTRACT_PASS $checks checks"
