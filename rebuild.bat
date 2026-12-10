@echo off
REM Rebuilds Browser Bridge and Browser Bridge Instrument (VST3, Release), runs the engine + loopback tests, installs. Double-click to run.
REM The loopback test plays a quiet 997 Hz tone for a few seconds.
cd /d "%~dp0"
set CMAKE="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist build %CMAKE% -S . -B build -G "Visual Studio 17 2022" -A x64
echo Building Browser Bridge...
%CMAKE% --build build --config Release --target BridgeEngineTests BridgeRecorderTest BridgeProcessorTest BridgeLoopbackTest BrowserBridge_VST3 BrowserBridgeInstrument_VST3
if errorlevel 1 goto fail
build\Release\BridgeEngineTests.exe
if errorlevel 1 goto fail
build\BridgeRecorderTest_artefacts\Release\BridgeRecorderTest.exe
if errorlevel 1 goto fail
build\BridgeProcessorTest_artefacts\Release\BridgeProcessorTest.exe
if errorlevel 1 goto fail
build\Release\BridgeLoopbackTest.exe
if errorlevel 1 goto fail
echo.
echo *** BUILD OK, ALL TESTS PASS ***
echo Installing to C:\Program Files\Common Files\VST3 ...
xcopy /E /I /Y /Q "build\BrowserBridge_artefacts\Release\VST3\Browser Bridge.vst3" "C:\Program Files\Common Files\VST3\Browser Bridge.vst3" >nul
if not errorlevel 1 xcopy /E /I /Y /Q "build\BrowserBridgeInstrument_artefacts\Release\VST3\Browser Bridge Instrument.vst3" "C:\Program Files\Common Files\VST3\Browser Bridge Instrument.vst3" >nul
if errorlevel 1 (
  echo *** INSTALL FAILED - close Ableton Live first ^(it locks the plugin^), then run this again ***
) else (
  echo *** INSTALLED - open Live and rescan plug-ins ***
)
goto end
:fail
echo.
echo *** BUILD OR TESTS FAILED - see above ***
:end
pause
