@echo off
chcp 936 >nul 2>nul
cd /d "%~dp0"
title 编译 GoGame 引擎
echo.
echo   编译 engine\src 到 engine\bin\ggplayer.exe
echo   ------------------------------------
set "GPP="
where g++ >nul 2>nul
if not errorlevel 1 set "GPP=g++"
if not defined GPP (
  if exist "C:/Program Files (x86)/Dev-Cpp/MinGW64/bin/g++.exe" set "GPP=C:/Program Files (x86)\Dev-Cpp\MinGW64\bin\g++.exe"
)
if not defined GPP goto NOGCC
taskkill /F /IM ggplayer.exe >nul 2>nul
"%GPP%" -std=c++11 -O2 -o "engine\bin\ggplayer.exe" engine\src\*.cpp -lgdi32 -lwinmm -static-libgcc -static-libstdc++ 
if errorlevel 1 goto FAIL
echo.
echo 编译成功： engine\bin\ggplayer.exe
pause
goto :eof

:NOGCC
echo 没有找到 g++（MinGW-w64）。请安装后重试。
pause
goto :eof

:FAIL
echo.
echo 编译失败，请查看上面的错误信息。
pause
goto :eof
