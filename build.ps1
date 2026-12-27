param([string]$Sdk = "$PSScriptRoot\build\sdk", [switch]$Tests)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
if(!(Get-Command cl.exe -ErrorAction SilentlyContinue)){throw 'Use x64 Native Tools Command Prompt for VS.'}
New-Item -ItemType Directory -Force build | Out-Null
if(!(Test-Path "$Sdk\build\native\include\WebView2.h")){
    $pkg='microsoft.web.webview2'
    $ver='1.0.2903.40'
    Invoke-WebRequest "https://api.nuget.org/v3-flatcontainer/$pkg/$ver/$pkg.$ver.nupkg" -OutFile build\sdk.zip -UseBasicParsing
    if((Get-FileHash build\sdk.zip).Hash -ne 'EF128016DD1E51C59178C827ED5B8AA3322C57AFA8675D930F8109505542AD74'){throw 'SDK checksum mismatch'}
    Expand-Archive build\sdk.zip $Sdk -Force
}
$native=(Resolve-Path "$Sdk\build\native").Path
$covers=@{}
foreach($row in Get-Content catalog.tsv -Encoding UTF8){
    $id,$name,$ext,$bytes,$hash=$row.Split([char]9)
    $html=Get-Item "wallpapers\$name.html"
    if($html.Length -ne [long]$bytes -or (Get-FileHash $html.FullName).Hash -ne $hash){throw 'Regenerate catalog.tsv'}
    if($id -in 'ramona','tawi'){
        $mime=if($ext -eq 'jpg'){'jpeg'}else{'png'}
        $covers[$id]="data:image/$mime;base64,"+[Convert]::ToBase64String([IO.File]::ReadAllBytes((Resolve-Path "covers\$id.$ext")))
    }
}
$panel=[IO.File]::ReadAllText("$PSScriptRoot\src\panel.html").Replace('/*COVERS*/{}',($covers|ConvertTo-Json -Compress))
[IO.File]::WriteAllText("$PSScriptRoot\build\panel.html",$panel)
rc.exe /nologo /fo build\app.res src\app.rc
if($LASTEXITCODE){throw 'rc failed'}
$flags=@('/nologo','/std:c++17','/utf-8','/EHsc','/MT','/O1','/Gy','/W3','/DUNICODE','/D_UNICODE',"/I$native\include")
$libs=@("$native\x64\WebView2LoaderStatic.lib",'user32.lib','gdi32.lib','ole32.lib','oleaut32.lib','shell32.lib','shlwapi.lib','version.lib','advapi32.lib','bcrypt.lib','wininet.lib','uuid.lib','build\app.res')
cl.exe @flags /DNDEBUG /Fo:build\morimens.obj /Fe:build\MorimensWallpaper.exe src\main.cpp @libs /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:src\app.manifest /OPT:REF /OPT:ICF
if($LASTEXITCODE){throw 'Build failed'}
if($Tests){
    cl.exe @flags /Fo:build\check.obj /Fe:build\check.exe tools\check.cpp wininet.lib bcrypt.lib user32.lib shlwapi.lib
    if($LASTEXITCODE){throw 'Test build failed'}
    & .\build\check.exe
    if($LASTEXITCODE){throw 'Checks failed'}
}
Get-Item build\MorimensWallpaper.exe | Select-Object Name,Length
