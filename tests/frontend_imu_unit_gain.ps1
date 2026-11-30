param([string]$Request='tests/fixtures-imu-unit-request.json',[string]$Backend='build/v03/runtime/backend')
$ErrorActionPreference='Stop'
$base=Get-Content -Raw -Encoding UTF8 $Request
foreach($algorithm in 'Gravity-Ray','AxisSpace','AxisRay'){
foreach($route in 'imu:virtual','mouse:move','pad:right-stick'){
 foreach($space in 'Local Yaw','Local Roll','World','Player'){
 $q=$base|ConvertFrom-Json;$q.draft.gyro.quaternion.algorithm=$algorithm;$q.draft.routes.quaternion=$route;$q.draft.aim.quaternion.gameSpace=$space
 $q|ConvertTo-Json -Depth 70|Set-Content -Encoding utf8 build/imu-contract-request.json
 $r=(& ./frontend/service/adapter.ps1 -RequestPath build/imu-contract-request.json -BackendRoot $Backend)|ConvertFrom-Json
 if(!$r.ok){throw $r.error};$m=$r.result.profile.basic_controls.quaternion_motions[0]
 $expected=@{'Gravity-Ray'='legacy';AxisSpace='space_local_pitch';AxisRay='space_usb_latitude'}[$algorithm]
 $actual=$m.laser_pointer.space_strategy
 if($algorithm -eq 'Gravity-Ray'){if($actual -and $actual -ne 'legacy'){throw 'Gravity-Ray strategy mismatch'}}
 elseif($actual -ne $expected){throw "Algorithm identity mismatch: $algorithm -> $actual expected $expected"}
 $h=if($route -eq 'imu:virtual'){1}else{1.5};$v=if($route -eq 'imu:virtual'){1}else{3}
 if($m.aim_shaping.horizontal_sensitivity -ne $h -or $m.aim_shaping.vertical_sensitivity -ne $v){throw 'gain contract'}
 if($route -eq 'imu:virtual' -and ($m.virtual_imu.aim_match.horizontal_response -ne -1 -or $m.virtual_imu.aim_match.vertical_response -ne 1)){throw 'direction contract'}
 if($m.filter.mode -ne 'combined_experimental' -or !$m.filter.peak_stop_experiment.enabled -or $m.aim_shaping.mode -ne 'elliptical' -or $m.aim_shaping.horizontal_deadzone_deg_s -ne .2 -or $m.aim_shaping.vertical_reduction_end_deg_s -ne 3){throw 'processing lost'}
 $r.result.profile|ConvertTo-Json -Depth 70|Set-Content -Encoding utf8 build/imu-contract.profile
 & "$Backend/build/v1-win/Release/mapper_pc_app.exe" --check-profile build/imu-contract.profile | Out-Null
 if($LASTEXITCODE){throw 'production Parser rejected profile'}
 "PASS $algorithm $route $space gains=$h/$v filter+ellipse retained; production Parser accepted"
 }
}


}
