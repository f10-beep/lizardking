@echo off
rem Builds the Guide with the C# compiler that ships with Windows' .NET
rem Framework 4.x: nothing to install. Output: build\guide\LizardKingGuide.exe
setlocal
set CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe
if not exist "%CSC%" set CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe
set OUT=%~dp0..\build\guide
if not exist "%OUT%" mkdir "%OUT%"
rem the exe's own icon, drawn by the Guide's code (tools\icon)
"%CSC%" /nologo /target:exe /optimize+ /main:LizardKing.IconFile ^
	/out:"%OUT%\IconFile.exe" ^
	/r:System.Windows.Forms.dll /r:System.Drawing.dll ^
	"%~dp0LizardKingGuide.cs" "%~dp0Gpu.cs" "%~dp0..\tools\icon\IconFile.cs" || exit /b 1
"%OUT%\IconFile.exe" "%OUT%\LizardKing.ico" || exit /b 1
"%CSC%" /nologo /target:winexe /optimize+ /platform:anycpu ^
	/out:"%OUT%\LizardKingGuide.exe" /win32icon:"%OUT%\LizardKing.ico" ^
	/r:System.Windows.Forms.dll /r:System.Drawing.dll ^
	"%~dp0LizardKingGuide.cs" "%~dp0Gpu.cs"
