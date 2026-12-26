@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem
rem Get the newest Synthia, build it when something has changed, and start it. Double-click it.
rem
rem   win_start.bat                 update, build if needed, start
rem   win_start.bat --rebuild       build again from nothing, then start
rem   win_start.bat --no-start      update and build only
rem   win_start.bat --preset NAME   other arguments go to Synthia
rem
rem Nothing is installed. The compiler and SDL2 go into the folder .win beside this file, and the finished program
rem into the folder Synthia-Windows. That one needs nothing else: copy it anywhere, also to a computer without
rem these tools. Its folder "portable" has your settings, presets and maps, and is never touched here.
rem
rem This file also works alone, without the rest of the source. Then it gets the source first.

setlocal EnableExtensions DisableDelayedExpansion
title Synthia

set "HERE=%~dp0"
set "REPO=https://github.com/mauriciosantoshoyos-hub/synthia.git"
set "SYS=%SystemRoot%\System32"
set "WORK=%HERE%.win"

rem Versions are fixed, with the SHA-256 of each file, so that a build today and one next year are the same.
set "GCC_NAME=gcc-16.2.0-r3"
set "GCC_URL=https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0posix-23.1.3-14.0.0-ucrt-r3/winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3.zip"
set "GCC_SHA=3c69305081e4a647144339a936244fcf7d3d9e558319e1ad7be2cd2886d4b6a1"
set "SDL_NAME=SDL2-2.32.10"
set "SDL_URL=https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.zip"
set "SDL_SHA=f15cff5fca62ec9381a016ef1d42a95c638cd72d2f226ba5781c76fe43dbd1ac"
set "GIT_NAME=git-2.56.1.2"
set "GIT_URL=https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/MinGit-2.56.1.2-64-bit.zip"
set "GIT_SHA=e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28"

if not exist "%SYS%\curl.exe" goto :too_old
if not exist "%SYS%\tar.exe" goto :too_old

rem --- The source -----------------------------------------------------------------------------------------------
if "%~1"=="--updated" goto :updated
call :find_git
if errorlevel 1 goto :failed

if exist "%HERE%CMakeLists.txt" goto :pull
if exist "%HERE%synthia\win_start.bat" goto :hand_over
echo Getting Synthia. GitHub may ask you to sign in.
git clone "%REPO%" "%HERE%synthia"
if errorlevel 1 (
  echo.
  echo Synthia couldn't be downloaded. Are you online, and signed in to GitHub?
  goto :failed
)
:hand_over
call "%HERE%synthia\win_start.bat" %*
exit /b %errorlevel%

:pull
echo Looking for updates...
rem An update may replace this very file. Windows reads the lines in brackets all at once, and the new file does the
rem rest.
(
  git -C "%HERE%." pull --ff-only
  if errorlevel 1 (
    echo.
    echo No update this time: you are offline, or files here were changed. Going on with what is here.
    echo.
  )
  rem An update that broke off halfway must not cost you the way to start Synthia.
  if not exist "%~f0" git -C "%HERE%." checkout -- win_start.bat
  "%~f0" --updated %*
  exit /b
)

:updated
set "REBUILD="
set "START=1"
set "ARGS="
:next_argument
shift
if "%~1"=="" goto :tools
if "%~1"=="--rebuild" (set "REBUILD=1" & goto :next_argument)
if "%~1"=="--no-start" (set "START=" & goto :next_argument)
set ARGS=%ARGS% %1
goto :next_argument

rem --- The tools ------------------------------------------------------------------------------------------------
:tools
set "APP=%HERE%Synthia-Windows"
set "BUILD=%WORK%\build"
call :get "%GCC_NAME%" "%GCC_URL%" "%GCC_SHA%" "the compiler, 280 MB. This happens only once"
if errorlevel 1 goto :no_build
call :get "%SDL_NAME%" "%SDL_URL%" "%SDL_SHA%" "SDL2, 14 MB"
if errorlevel 1 goto :no_build
set "BIN=%WORK%\%GCC_NAME%\mingw64\bin"
set "PATH=%BIN%;%PATH%"
rem Without this file GCC can't work in a folder with spaces in its name. The file says why.
copy /y "%HERE%data\windows.specs" "%WORK%\%GCC_NAME%\mingw64\lib\gcc\x86_64-w64-mingw32\16.2.0\specs" >nul
set "SDL_DIR=%WORK%\%SDL_NAME%\%SDL_NAME%\x86_64-w64-mingw32\lib\cmake\SDL2"

rem --- The program ----------------------------------------------------------------------------------------------
if defined REBUILD if exist "%BUILD%" rmdir /s /q "%BUILD%"
echo Building Synthia. The first time takes some minutes, later only what has changed is built.
call :configure
if errorlevel 1 (
  rem This happens when the folder was moved. A fresh start helps.
  if exist "%BUILD%" rmdir /s /q "%BUILD%"
  call :configure
)
if errorlevel 1 goto :no_build
"%BIN%\cmake.exe" --build "%BUILD%" --target synth
if errorlevel 1 goto :no_build

rem Windows doesn't delete a program that runs. Find that out before anything else is taken away.
if exist "%APP%\Synthia.exe" del /q "%APP%\Synthia.exe" >nul 2>&1
if exist "%APP%\Synthia.exe" goto :open

rem Presets and maps that came with an older version go, or they would stay forever. Yours are in "portable".
if exist "%APP%\presets" rmdir /s /q "%APP%\presets"
if exist "%APP%\maps" rmdir /s /q "%APP%\maps"
"%BIN%\cmake.exe" --install "%BUILD%" --component windows --strip --prefix "%APP%" >"%WORK%\install.log" 2>&1
if errorlevel 1 (
  type "%WORK%\install.log"
  echo.
  echo The new version couldn't be put into "%APP%".
  goto :failed
)
echo Done. The program is in "%APP%".

:start
if not defined START exit /b 0
start "" /D "%APP%" "%APP%\Synthia.exe" %ARGS%
exit /b 0

rem --- When something goes wrong --------------------------------------------------------------------------------
:no_build
echo.
echo Synthia couldn't be built. The reason is above.
if not exist "%APP%\Synthia.exe" goto :failed
if not defined START goto :failed
echo The last version that worked is still there. Press a key to start it.
pause >nul
goto :start

:open
echo.
echo Synthia is still open. Close it, then start this again to get the new version.
goto :failed

:too_old
echo This needs Windows 10 version 1803 or newer.

:failed
echo.
if not defined SYNTHIA_NO_PAUSE pause
exit /b 1

rem --- Helpers --------------------------------------------------------------------------------------------------
:configure
rem CMake wants its paths with /, or it takes the \ for something else.
set "B=%BIN:\=/%"
"%BIN%\cmake.exe" -G Ninja -S "%HERE%." -B "%BUILD%" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_MAKE_PROGRAM=%B%/ninja.exe" "-DCMAKE_C_COMPILER=%B%/gcc.exe" "-DCMAKE_CXX_COMPILER=%B%/g++.exe" "-DCMAKE_RC_COMPILER=%B%/windres.exe" "-DSDL2_DIR=%SDL_DIR:\=/%"
exit /b %errorlevel%

rem Use the git that is there, or get one that needs no installation.
:find_git
git --version >nul 2>&1
if not errorlevel 1 exit /b 0
call :get "%GIT_NAME%" "%GIT_URL%" "%GIT_SHA%" "Git, 50 MB"
if errorlevel 1 exit /b 1
set "PATH=%WORK%\%GIT_NAME%\cmd;%PATH%"
exit /b 0

rem Download and unpack something into .win, unless it is there.
rem   %1 name of its folder   %2 address   %3 SHA-256   %4 what to call it
:get
if exist "%WORK%\%~1" exit /b 0
if not exist "%WORK%" mkdir "%WORK%"
set "FILE=%WORK%\download-%~nx2"
set "NEW=%WORK%\new"
echo Downloading %~4.
"%SYS%\curl.exe" -fL --retry 3 --progress-bar -o "%FILE%" "%~2"
rem Some company networks hide the lists of withdrawn certificates. Old versions of curl don't know this option.
if errorlevel 1 "%SYS%\curl.exe" -fL --retry 3 --ssl-revoke-best-effort --progress-bar -o "%FILE%" "%~2"
if errorlevel 1 (
  echo The download failed. Are you online?
  del /q "%FILE%" 2>nul
  exit /b 1
)
"%SYS%\certutil.exe" -hashfile "%FILE%" SHA256 | "%SYS%\find.exe" /i "%~3" >nul
if errorlevel 1 (
  echo The downloaded file isn't the expected one, so it won't be used. Try again later.
  del /q "%FILE%"
  exit /b 1
)
echo Unpacking...
if exist "%NEW%" rmdir /s /q "%NEW%"
mkdir "%NEW%"
"%SYS%\tar.exe" -xf "%FILE%" -C "%NEW%"
if errorlevel 1 (
  echo It couldn't be unpacked. Is the disk full?
  rmdir /s /q "%NEW%"
  exit /b 1
)
del /q "%FILE%"
rem It gets its name only now, so half a folder is never taken for a whole one.
move "%NEW%" "%WORK%\%~1" >nul
exit /b %errorlevel%
