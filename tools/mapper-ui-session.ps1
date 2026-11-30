# UI session planning only. No virtual device is created by these functions.
. (Join-Path $PSScriptRoot 'mapper-v1-output-routes.ps1')
$script:MapperUiExpectedAppHash='7661AF3A35DA2C0F938D09C867BB67C050DF9DE3560A7250A729EAC848217360'
$script:MapperUiExpectedBridgeHash='8E9B5D6F929D24ACDE48B83D6171A4ABAF50D8A53E6C3A41794DE33533F57DBB'
$script:MapperUiExpectedSwitchHash='CD84095D88620C44367EB8FF254BD2B918786E8A93995DD1EED2FBDF53FD2DF3'
function Get-MapperUiBridge([string]$root) {
    return [IO.Path]::GetFullPath((Join-Path $root 'build\v1-bridge\OfficialBridge.dll'))
}
function Get-MapperUiSha256([string]$path) {
    $stream=[IO.File]::OpenRead($path)
    try{$hasher=[Security.Cryptography.SHA256]::Create();try{return ([BitConverter]::ToString($hasher.ComputeHash($stream))).Replace('-','')}finally{$hasher.Dispose()}}
    finally{$stream.Dispose()}
}
function New-MapperUiProfileSnapshot([string]$sourcePath,[string]$directory) {
    if(!(Test-Path -LiteralPath $sourcePath -PathType Leaf)){throw "Profile missing: $sourcePath"}
    [IO.Directory]::CreateDirectory($directory)|Out-Null
    $snapshot=Join-Path $directory ('plan-'+[guid]::NewGuid().ToString('N')+'.profile.json')
    [IO.File]::WriteAllBytes($snapshot,[IO.File]::ReadAllBytes($sourcePath))
    return [pscustomobject]@{Path=$snapshot;Sha256=(Get-MapperUiSha256 $snapshot)}
}
function New-MapperUiCompiledProfile($profile,[string]$directory) {
    [IO.Directory]::CreateDirectory($directory) | Out-Null
    $path=Join-Path $directory ('compiled-'+[guid]::NewGuid().ToString('N')+'.profile.json')
    $json=ConvertTo-Json -InputObject $profile -Depth 40
    $bytes=(New-Object System.Text.UTF8Encoding($false)).GetBytes($json)
    $stream=[IO.File]::Open($path,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try{$stream.Write($bytes,0,$bytes.Length)}finally{$stream.Dispose()}
    return [pscustomobject]@{Path=$path;Sha256=(Get-MapperUiSha256 $path)}
}
function Test-MapperUiProfileSnapshot($plan) {
    return [bool]($plan.ProfileSha256 -and (Test-Path -LiteralPath $plan.ProfilePath -PathType Leaf) -and
        (Get-MapperUiSha256 $plan.ProfilePath) -eq $plan.ProfileSha256)
}
function Test-MapperUiNeedsElevation($plan) {
    return [bool]($plan.Virtual -or $plan.Hide)
}
function Test-MapperUiAdminToken {
    $identity=[Security.Principal.WindowsIdentity]::GetCurrent()
    return ([Security.Principal.WindowsPrincipal]::new($identity)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}
function Assert-MapperUiTrustedArtifacts([string]$app,[string]$bridge) {
    foreach($item in @(@($app,$script:MapperUiExpectedAppHash),@($bridge,$script:MapperUiExpectedBridgeHash))) {
        if(!(Test-Path -LiteralPath $item[0] -PathType Leaf)){throw "Required integration artifact missing: $($item[0])"}
        $actual=Get-MapperUiSha256 $item[0]
        if($actual -ne $item[1]){throw "Verified integration artifact differs: $($item[0]); expected=$($item[1]) actual=$actual"}
    }
}
function Assert-MapperUiSwitchProfile([string]$directory) {
    $path=Join-Path $directory 'switch-pro-source-follow.json'
    if(!(Test-Path -LiteralPath $path -PathType Leaf)){throw "Switch source-follow Profile missing: $path"}
    $stream=[IO.File]::OpenRead($path)
    try{$hasher=[Security.Cryptography.SHA256]::Create();try{$actual=([BitConverter]::ToString($hasher.ComputeHash($stream))).Replace('-','')}finally{$hasher.Dispose()}}finally{$stream.Dispose()}
    if($actual -ne $script:MapperUiExpectedSwitchHash){throw "Switch source-follow Profile differs from verified artifact: $path"}
}
function Assert-MapperUiTriggerProfile($profile,[string]$driver,[string]$persona) {
    if($driver -notin @('ps5-wired-dualsense-edge','ps5-bluetooth-dualsense-edge') -or !$persona){return}
    $sources=@(Get-MapperUiSourceFields $driver | Where-Object {$_.semantic -in @('L2_analog','R2_analog')})
    $targets=@(Get-MapperUiPersonaFields $persona | Where-Object {$_.semantic -in @('left_trigger','right_trigger')})
    foreach($binding in $profile.basic_controls.bindings){
        if(!$binding.enabled -or !$binding.source.hid -or !$binding.target.hid){continue}
        $source=@($sources | Where-Object {$_.usage_page -eq $binding.source.hid.usage_page -and $_.usage -eq $binding.source.hid.usage -and $_.report_id -eq $binding.source.hid.report_id})
        $target=@($targets | Where-Object {$_.usage_page -eq $binding.target.hid.usage_page -and $_.usage -eq $binding.target.hid.usage -and $_.report_id -eq $binding.target.hid.report_id})
        if($source.Count -and $target.Count -and $binding.processing.domain -ne 'unipolar'){
            throw 'This Profile has an old trigger mapping with the wrong axis domain. Load the saved logical configuration and click Compile and Validate again.'
        }
    }
}
function Get-MapperUiSessionCapabilities([string]$deviceRow,[string]$persona) {
    $physicalFeedback=$deviceRow -match '(?:^| )feedback_low_high=1(?: |$)'
    $physicalHidHide=$deviceRow -match '(?:^| )hidhide_candidate=1(?: |$)'
    $profileId=if($persona -eq 'switch-pro-source-follow'){'switch-pro'}elseif($persona -eq 'switch2-pro-controller-composite-source-follow'){'switch2-pro-controller-composite'}else{$persona}
    $routes=@((Get-MapperUiCatalog 'feedback-capabilities.json').matrix | Where-Object {
        $_.virtual_profile_id -eq $profileId -and $_.mapper_route -like 'implemented*' -and
        $_.official_feedback_path -notmatch '^unsupported|^none$'
    })
    return [pscustomobject]@{FeedbackSupported=([bool]$physicalFeedback -and $routes.Count -gt 0);
        PhysicalFeedback=[bool]$physicalFeedback;VirtualFeedback=$routes.Count -gt 0;
        HidHideCandidate=[bool]$physicalHidHide}
}
function Test-MapperFeedbackRoutes($routes,$sourceByInstance,$outputs,[string]$defaultPersona) {
    if (!$routes.Count) { return $false }
    foreach ($route in $routes) {
        $physical = $sourceByInstance[[string]$route.source_instance]
        $matched = @($outputs | Where-Object { $_.slot -eq $route.slot })
        $persona = if ($matched.Count -eq 1) { $matched[0].profile_id }
                   elseif (!$outputs.Count -and $route.slot -eq 0) { $defaultPersona }
        if (!$physical -or !$persona -or !(Get-MapperUiSessionCapabilities $physical.capabilityRow $persona).FeedbackSupported) {
            return $false
        }
    }
    return $true
}
function Get-MapperUiInputArguments([string]$device,[string]$row){
    if($row -notmatch '^logical_pair='){return @('--device',$device)}
    if($row -notmatch '^logical_pair=(\S+) pair_left=(\S+) pair_right=(\S+) ' -or
       $Matches[1] -cne $device -or $Matches[2] -ceq $Matches[3]){
        throw 'Selected Joy-Con Pair has invalid member identities'
    }
    return @('--pair-left',$Matches[2],'--pair-right',$Matches[3])
}
function Resolve-MapperUiProfileSources($profile,$devices,[string]$selectedId,[string]$persona) {
    $sources=@($profile.input_sources | Where-Object { $null -ne $_ })
    if(!$sources.Count){return}
    $byInstance=@{}
    $identities=@()
    $allHide=$true
    $includesSelection=$false
    foreach($source in $sources){
        $found=@($devices | Where-Object {$_.Online -and $_.PhysicalId -ceq $source.physical_id -and $_.Driver -ceq $source.driver})
        if($found.Count -ne 1){throw "Profile source unavailable or ambiguous: $($source.physical_id) ($($source.driver))"}
        $member=$found[0]
        $includesSelection=$includesSelection -or $member.Id -ceq $selectedId
        $allHide=$allHide -and (Get-MapperUiSessionCapabilities $member.Raw $persona).HidHideCandidate
        $byInstance[[string]$source.instance]=@{capabilityRow=$member.Raw}
        $identities+=[pscustomobject]@{Instance=$source.instance;Key=$member.Key;Id=$member.Id;Row=$member.Raw}
    }
    if(!$includesSelection){throw 'The selected device is not a physical member of this Profile'}
    $routes=@($profile.feedback_routes | Where-Object {$null -ne $_})
    $feedback=Test-MapperFeedbackRoutes $routes $byInstance @($profile.virtual_outputs | Where-Object {$null -ne $_}) $persona
    return [pscustomobject]@{Members=$identities;HidHideCandidate=$allHide;FeedbackSupported=$feedback;
        PhysicalFeedback=$feedback;VirtualFeedback=(Get-MapperUiSessionCapabilities '' $persona).VirtualFeedback}
}
function New-MapperUiSessionPlan($profile,[string]$profilePath,[string]$device,[string]$driver,[string]$selectedPersona,[bool]$feedback,[bool]$hide,[string]$bridge,[string]$customProfiles,[string]$deviceCapabilityRow='',$devices=@()) {
    if(!$device -or !$driver){throw 'Select a physical device first'}
    $outputs=@($profile.virtual_outputs | Where-Object {$null -ne $_})
    if($selectedPersona -eq 'none'){$selectedPersona=''}
    $routes=Get-MapperV1OutputRoutes $profile
    $desktop=$routes.Desktop
    $virtual=$routes.Virtual
    if($outputs.Count -gt 1){throw 'Multi-target Profile requires the existing formal multi-target entry; this UI session accepts one slot'}
    if($virtual -and $outputs.Count -ne 1){throw 'Virtual binding has no declared virtual_outputs slot'}
    if($outputs.Count -and (!$selectedPersona -or $outputs[0].profile_id -ne $selectedPersona)) {throw "Selected output '$selectedPersona' conflicts with Profile '$($outputs[0].profile_id)'"}
    if(!$outputs.Count -and $selectedPersona){throw "Selected virtual output '$selectedPersona' has no matching Profile virtual_outputs"}
    if($outputs.Count -and $outputs[0].slot -ne 0){throw 'This UI session currently supports virtual slot 0 only'}
    $capabilities=Get-MapperUiSessionCapabilities $deviceCapabilityRow $selectedPersona
    $sourcePlan=Resolve-MapperUiProfileSources $profile $devices $device $selectedPersona
    if($sourcePlan){
        $capabilities=$sourcePlan
        if(!$feedback -and @($profile.feedback_routes | Where-Object {$null -ne $_}).Count){
            throw 'This Profile declares feedback routes. Authorize feedback before starting.'
        }
    }
    # A desktop-only profile has no virtual feedback producer. A saved optional
    # feedback preference must not prevent ordinary mouse/keyboard mapping.
    if(!$outputs.Count){$feedback=$false}
    if($feedback -and !$capabilities.FeedbackSupported) {throw 'Feedback requires a selected physical low/high motor executor and an implemented virtual feedback route'}
    if(!$hide){throw '映射会话需要授权隐藏所选实体来源。'}
    if(!$capabilities.HidHideCandidate){throw 'Selected physical source has no confirmed Windows HID interface candidate for HidHide preflight'}
    $args=@('--serve','--authorize-input-read','--authorize-input-initialization','--profile',$profilePath)
    if(!$sourcePlan){$args+=@(Get-MapperUiInputArguments $device $deviceCapabilityRow)}
    if($outputs.Count){
        $args+=@('--hidmaestro203-profile',"0:$selectedPersona",'--hidmaestro203-bridge',$bridge,'--authorize-hidmaestro-output','--authorize-hidmaestro203-maintenance')
        if($customProfiles){$args+=@('--hidmaestro203-custom-profiles',$customProfiles)}
    }
    if($desktop){$args+=@('--desktop-basic','--authorize-basic-desktop-injection')}
    if($feedback){$args+='--feedback-selected'}
    if($hide){$args+='--hidhide-selected'}
    return [pscustomobject]@{Arguments=$args;Virtual=$outputs.Count -gt 0;Desktop=$desktop;Feedback=$feedback;Hide=$hide;Persona=$selectedPersona;Device=$device;ProfilePath=$profilePath;Sources=$sourcePlan.Members}
}
