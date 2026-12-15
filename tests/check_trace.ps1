$ErrorActionPreference='Stop'
$dir=New-Item -ItemType Directory -Path ("build/probe-"+[guid]::NewGuid())
Copy-Item build/Release/d3d9.dll $dir
$fx=Split-Path ((Select-String '^LU_WORLD_FXO:FILEPATH=' build/CMakeCache.txt).Line.Split('=',2)[1])
foreach ($view in 10,2) {
$before=@(Get-ChildItem $dir -Filter '*.csv').Count
(Get-Content "build/shadow-4-$view/Release/LU-Graphics.ini" -Raw) -replace 'Debug=\d+', "Debug=2`nCapture=1" | Set-Content "$dir/LU-Graphics.ini" -Encoding Ascii
& build/Release/fixture.exe "$dir/d3d9.dll" 4 "$fx/legopplighting.fxo" 1 0 "$fx/basicshaders.fxo" 0 0 --shadows $view "$fx/legopplighting_item.fxo" "$fx/../../textures/minifig/dropshadow.dds" | Select-Object -Last 2
if($LASTEXITCODE){throw 'Fixture failed'}
$file=Get-ChildItem $dir -Filter '*.csv' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if(!$file -or @(Get-ChildItem $dir -Filter '*.csv').Count -ne ($before+1)){ throw 'missing trace' }
$rows=Import-Csv $file.FullName
$rows | Select-Object -First 2 | Format-Table frame,kind,scene,vertices,vb,ib,category,x,y,z,alphaTest,blend,write
if($view -eq 10 -and !($rows | Where-Object {$_.vb -ne '0' -and $_.ib -ne '0' -and $_.x -ne '' -and $_.vs.Length -eq 64})){ throw 'missing transform' }
if($view -eq 2 -and !($rows | Where-Object {$_.kind -eq 'PUP' -and $_.blend -eq '1' -and $_.write -eq '0' -and $_.texture0 -ne '0'})){throw 'missing blend'}
}
$dir.FullName
