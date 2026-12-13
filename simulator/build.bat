@echo off
set PATH=C:\msys64\mingw64\bin;%PATH%
if not exist "%~dp0li3301a_skin.h" (
    echo Generating li3301a_skin.h from skin_el506.png...
    python "%~dp0prepare_skin.py"
    if errorlevel 1 exit /b 1
)
gcc.exe -O2 -Wall -Wextra -std=c11 -mwindows -o "%~dp0li3301a_sim.exe" "%~dp0li3301a_sim.c" -lgdi32 -luser32 -lgdiplus
if errorlevel 1 exit /b 1
echo Built %~dp0li3301a_sim.exe successfully.
