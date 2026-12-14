@echo off
setlocal
set "FRAMEWORK=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319"
set "CSC=%FRAMEWORK%\csc.exe"
set "WPF=%FRAMEWORK%\WPF"
if not exist "%CSC%" (
    echo .NET Framework C# compiler not found.
    exit /b 1
)
set "REFS=/reference:"%WPF%\WindowsBase.dll" /reference:"%WPF%\PresentationCore.dll" /reference:"%WPF%\PresentationFramework.dll" /reference:"%FRAMEWORK%\System.Xaml.dll" /reference:"%FRAMEWORK%\System.Runtime.Serialization.dll" /reference:"%FRAMEWORK%\System.Windows.Forms.dll""
"%CSC%" /nologo /codepage:65001 /optimize+ /platform:anycpu /target:winexe %REFS% /win32manifest:"%~dp0app.manifest" /resource:"%~dp0Launcher.xaml",NovaLauncher.Launcher.xaml /out:"%~dp0..\..\NovaLauncher.exe" "%~dp0Launcher.cs"
if errorlevel 1 exit /b 1
if /i "%~1"=="-test" (
    "%CSC%" /nologo /codepage:65001 /optimize+ /platform:anycpu /target:exe /main:NovaLauncher.LauncherTests %REFS% /resource:"%~dp0Launcher.xaml",NovaLauncher.Launcher.xaml /out:"%~dp0NovaLauncher.Tests.exe" "%~dp0Launcher.cs" "%~dp0LauncherTests.cs"
    if errorlevel 1 exit /b 1
    "%~dp0NovaLauncher.Tests.exe"
    if errorlevel 1 exit /b 1
    del "%~dp0NovaLauncher.Tests.exe"
)
echo Built: %~dp0..\..\NovaLauncher.exe
exit /b 0
