$ErrorActionPreference='Stop'
$dir=New-Item -ItemType Directory -Path ("build/probe-"+[guid]::NewGuid())
Copy-Item build/Release/d3d9.dll $dir
# A stale alpha INI must never win over the mod directory.
Set-Content "$dir/LU-Graphics.ini" "[MSAA]`nSamples=0" -Encoding Ascii
$mod=New-Item -ItemType Directory -Path "$dir/mods/lugraphics" -Force
$logs=Join-Path $mod logs
$fx=Split-Path ((Select-String '^LU_WORLD_FXO:FILEPATH=' build/CMakeCache.txt).Line.Split('=',2)[1])
foreach ($view in 10,2) {
$before=if(Test-Path $logs){ @(Get-ChildItem $logs -Filter 'LU-draws-*.csv').Count }else{ 0 }
Copy-Item "build/shadow-4-$view/Release/mods/lugraphics/graphics.ini" "$mod/graphics.ini" -Force
$hide=[int]($view -eq 2)
@"
[Debug]
HideCircles=$hide
Hotkeys=0
[Logging]
Capture=1
"@ | Set-Content "$mod/debug.ini" -Encoding Ascii
& build/Release/fixture.exe "$dir/d3d9.dll" 4 "$fx/legopplighting.fxo" 1 0 "$fx/basicshaders.fxo" 0 0 --shadows $view "$fx/legopplighting_item.fxo" "$fx/../../textures/minifig/dropshadow.dds" | Select-Object -Last 2
if($LASTEXITCODE){throw 'Fixture failed'}
$file=Get-ChildItem $logs -Filter 'LU-draws-*.csv' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if(!$file -or @(Get-ChildItem $logs -Filter 'LU-draws-*.csv').Count -le $before){ throw 'missing trace' }
$rows=Import-Csv $file.FullName
if($view -eq 10 -and !($rows | Where-Object { $_.reflective -eq '1' -and $_.fogEnabled -eq '0' -and $_.ssrWeight -eq '1' })){
    throw 'Missing reflective material probe in the draw trace'
}
$passes=Import-Csv ($file.FullName.Replace('LU-draws-','LU-shadows-'))
if($view -eq 10 -and !($passes | Where-Object { $_.found -eq '1' -and [int]$_.selected -gt 0 -and $_.shadowHR -eq '00000000' -and $_.ready -eq '1' })){ throw 'missing shadow result' }
if($view -eq 2 -and ($passes | Where-Object { $_.ready -eq '1' })){ throw 'disabled shadows marked ready' }
$rows | Select-Object -First 2 | Format-Table frame,kind,scene,vertices,vb,ib,category,x,y,z,alphaTest,blend,write
if($view -eq 10 -and !($rows | Where-Object {$_.vb -ne '0' -and $_.ib -ne '0' -and $_.x -ne '' -and $_.vs.Length -eq 64})){ throw 'missing transform' }
if($view -eq 2 -and !($rows | Where-Object {$_.kind -eq 'PUP' -and $_.blend -eq '1' -and $_.write -eq '0' -and $_.texture0 -ne '0'})){throw 'missing blend'}
}
$before=@(Get-ChildItem $logs -Filter 'LU-targets-*.csv').Name
& build/Release/fixture.exe "$dir/d3d9.dll" 4
if($LASTEXITCODE){ throw 'Target fixture failed' }
$file=Get-ChildItem $logs -Filter 'LU-targets-*.csv' | Where-Object { $_.Name -notin $before } | Select-Object -First 1
if(!$file){ throw 'No target trace' }
$events=Import-Csv $file.FullName
$draws=Import-Csv (Join-Path $logs ($file.Name.Replace('LU-targets-', 'LU-draws-')))
$ui=$events | Where-Object { $_.event -eq 'clear' -and $_.width -eq '64' -and $_.backbuffer -eq '0' } | Select-Object -First 1
if(!$ui -or !$ui.texture -or $ui.texture -eq '0'){ throw 'Missing offscreen texture' }
$scene=$events | Where-Object { $_.frame -eq $ui.frame -and $_.event -eq 'draw' } | Select-Object -First 1
if(!$scene -or $scene.samples -ne '4' -or $scene.depthSamples -ne '4'){ throw 'Missing MSAA pair' }
if(!($events | Where-Object { $_.event -eq 'clear' -and $_.backbuffer -eq '1' -and $_.flags -eq '7' -and $_.width -eq $scene.width })){ throw 'Missing scene clear' }
if(!($draws | Where-Object { $_.frame -eq $scene.frame -and $_.draw -eq $scene.draw -and $_.texture0 -eq $ui.texture })){ throw 'Broken target to draw link' }
if(Get-ChildItem $dir -Filter 'LU-*.csv'){throw 'Trace escaped the mod logs directory'}
$dir.FullName
