# Builds the test programs into tests\bin. They do not need EuroScope to be running.
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$bin = Join-Path $PSScriptRoot 'bin'
$obj = Join-Path $bin 'obj'
New-Item -ItemType Directory -Force $obj | Out-Null
$core = 'Airports', 'Alerts', 'Console', 'CrossCursor', 'DirectionFinder', 'Label', 'MapEdit', 'MapEditor', 'MapSet', 'Metar', 'Painter', 'Paths', 'ProfileFinder', 'Sector', 'Settings', 'SettingsWindow', 'Updates', 'WebSocket', 'Instruments'
$programs = Get-ChildItem $PSScriptRoot -Filter *.cpp
$sources = @($core | ForEach-Object { "`"$PSScriptRoot\..\ESRDS1600\$_.cpp`"" }) + @($programs | ForEach-Object { "`"$($_.FullName)`"" })
$libraries = 'user32.lib gdi32.lib advapi32.lib shell32.lib ws2_32.lib comctl32.lib version.lib'
$options = '/nologo /c /MP /O2 /MD /EHsc /W3 /std:c++17 /DWIN32 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS'
# Everything is compiled once, all files at the same time, and then linked into each program.
$commands = @("call `"$vs\VC\Auxiliary\Build\vcvarsamd64_x86.bat`" >nul", "cl $options /Fo`"$obj\\`" $($sources -join ' ')")
$objects = ($core | ForEach-Object { "`"$obj\$_.obj`"" }) -join ' '
foreach ($program in $programs) {
	$commands += "link /nologo /out:`"$bin\$($program.BaseName).exe`" `"$obj\$($program.BaseName).obj`" $objects $libraries"
}
# The stand-in for EuroScope has the name of the real thing, so it has a folder to itself.
$adapter = Join-Path $bin 'adapter'
New-Item -ItemType Directory -Force $adapter | Out-Null
$header = [IO.File]::ReadAllText("$PSScriptRoot\..\ESRDS1600\sdk\EuroScopePlugIn.h", [Text.Encoding]::GetEncoding(1252))
[IO.File]::WriteAllText("$adapter\EuroScopePlugIn.h", $header.Replace('__declspec ( dllimport )', '__declspec ( dllexport )'), [Text.Encoding]::GetEncoding(1252))
$commands += "cl $options /wd4273 /I`"$adapter`" /Fo`"$adapter\\`" `"$PSScriptRoot\adapter\fake_euroscope.cpp`" `"$PSScriptRoot\adapter\run.cpp`""
$commands += "link /nologo /dll /out:`"$adapter\EuroScopePlugInDll.dll`" `"$adapter\fake_euroscope.obj`" `"$obj\Settings.obj`" `"$obj\SettingsWindow.obj`" `"$obj\Updates.obj`" $libraries"
$commands += "link /nologo /out:`"$adapter\run.exe`" `"$adapter\run.obj`" $libraries"
$script = Join-Path $obj 'build.cmd'
Set-Content -Path $script -Encoding ascii -Value (@('@echo off') + ($commands | ForEach-Object { "$_`r`nif errorlevel 1 exit /b 1" }))
& cmd /c $script
exit $LASTEXITCODE
