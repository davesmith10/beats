@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64

set ESSENTIA_ROOT=C:\Users\daves\OneDrive\Desktop\ESSENTIA\essentia-windows
set BUILD_DIR=%ESSENTIA_ROOT%\build
set BEATS_DIR=%ESSENTIA_ROOT%\beats
set OUT_DIR=%BEATS_DIR%\out

if exist "%OUT_DIR%" rmdir /s /q "%OUT_DIR%"
mkdir "%OUT_DIR%"

cl.exe /EHsc /std:c++17 /W2 ^
  /DESSENTIA_EXPORTS=0 ^
  /DNOMINMAX ^
  /D_USE_MATH_DEFINES ^
  /D_HAS_STD_BYTE=0 ^
  /I"%ESSENTIA_ROOT%\src" ^
  /I"C:\vcpkg\installed\x64-windows-static-md\include\eigen3" ^
  /I"C:\vcpkg\installed\x64-windows-static-md\include" ^
  /Fe"%OUT_DIR%\beats.exe" ^
  "%BEATS_DIR%\main.cpp" ^
  /link "%BUILD_DIR%\essentia.lib"
if %ERRORLEVEL% NEQ 0 exit /b %ERRORLEVEL%

copy /Y "%BUILD_DIR%\essentia.dll" "%OUT_DIR%\" >nul

echo.
echo === Build complete ===
echo Run: %OUT_DIR%\beats.exe ^<audio_file^>
echo Run: %OUT_DIR%\beats.exe ^<audio_file^> -o ^<output.yaml^>
