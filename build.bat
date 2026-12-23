@echo off
rem Compiles the builder if needed and runs it. See build.c for the options.
setlocal
cd /d "%~dp0"
if not exist build mkdir build
set NEW=
if not exist build\builder.exe set NEW=1
if not defined NEW for /f %%i in ('dir /b /o:d build.c build\builder.exe 2^>nul') do rem
if not defined NEW xcopy /d /l /y build.c build\builder.src 2>nul | findstr /b "1" >nul && set NEW=1
if defined NEW (
  gcc -std=c99 -O1 -Wall -Wextra build.c -o build\builder.exe || exit /b 1
  copy /y build.c build\builder.src >nul
)
build\builder.exe %*
exit /b %errorlevel%
