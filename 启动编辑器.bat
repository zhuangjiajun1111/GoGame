@echo off
chcp 936 >nul 2>nul
cd /d "%~dp0"
title GoGame Studio
echo.
echo   GoGame Studio  -  启动编辑器
echo   ------------------------------------
set "PY="
where python >nul 2>nul
if not errorlevel 1 set "PY=python"
if not defined PY (
  where py >nul 2>nul
  if not errorlevel 1 set "PY=py -3"
)
if not defined PY (
  if exist "C:/Users/JiaJun/.workbuddy/binaries/python/versions/3.13.12/python.exe" set "PY=C:/Users/JiaJun/.workbuddy/binaries/python/versions/3.13.12/python.exe"
)
if not defined PY goto NOPY
if not exist "engine\bin\ggplayer.exe" goto NOENGINE
echo 正在打开浏览器： http://127.0.0.1:8613/
start "" http://127.0.0.1:8613/
%PY% "editor\server.py"
echo.
echo 编辑器已停止。按任意键关闭窗口。
pause >nul
goto :eof

:NOPY
echo 没有找到 Python 3。请安装 Python，或把 python.exe 加入 PATH。
pause
goto :eof

:NOENGINE
echo 缺少 engine\bin\ggplayer.exe，请先运行 编译引擎.bat。
pause
goto :eof
