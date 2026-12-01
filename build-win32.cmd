@echo off
setlocal
cd /d "%~dp0"

if "%XA_SYSROOT%"=="" set XA_SYSROOT=C:/msys64/mingw64
set MAKE=%XA_SYSROOT%/bin/mingw32-make.exe
rem Builds run one compile job a CPU, with each job's output kept together.
rem --serial (anywhere in the arguments) or XA_JOBS=1 builds one file at a time;
rem XA_JOBS=N sets the job count.
if "%XA_JOBS%"=="" (set JOBS=%NUMBER_OF_PROCESSORS%) else set JOBS=%XA_JOBS%
for %%a in (%*) do if /i "%%a"=="--serial" set JOBS=1
set MAKEOPTS=-j%JOBS%
rem No -Otarget here: mingw32-make 4.4 fails with "invalid output sync mutex" in
rem the make that this makefile runs in ../xo-app.
set CONFIG=debug
set RUN=

:args
if "%~1"=="" goto build
if "%~1"=="debug" set CONFIG=debug
if "%~1"=="release" set CONFIG=release
if "%~1"=="test" set CONFIG=test& set RUN=tests
if "%~1"=="test-release" set CONFIG=test-release& set RUN=tests
if "%~1"=="index" set RUN=index
if "%~1"=="check" set RUN=check
if "%~1"=="clean" goto clean
if "%~1"=="format" goto lint
if "%~1"=="format-check" goto lint
shift
goto args

:build
"%MAKE%" --no-print-directory %MAKEOPTS% -C src PLATFORM=win32 CONFIG=%CONFIG% XA_SYSROOT=%XA_SYSROOT%
if errorlevel 1 exit /b 1
if "%RUN%"=="tests" goto tests
if "%RUN%"=="index" goto index
if "%RUN%"=="check" goto check
exit /b 0

:tests
out\win32-%CONFIG%\tests.exe %XA_TEST_ARGS%
exit /b %errorlevel%

:index
rem The index names the commit the files are at, so they have to be at it:
rem nothing changed, nothing new, and nothing git ignores, which would be in
rem the index and not in the commit.
for /f %%i in ('git status --porcelain --untracked-files=all --ignored -- entries') do (
    echo entries has changes, files that aren't committed, or files git ignores
    exit /b 1
)
call :sequence
if errorlevel 1 exit /b 1
out\win32-%CONFIG%\catalog-index.exe --commit %COMMIT% --sequence %SEQ%
exit /b %errorlevel%

:check
call :sequence
if errorlevel 1 exit /b 1
out\win32-%CONFIG%\catalog-index.exe --check --commit %COMMIT% --sequence %SEQ%
if errorlevel 1 exit /b 1
if exist drafts out\win32-%CONFIG%\catalog-index.exe --check --drafts --commit %COMMIT% --sequence %SEQ%
exit /b %errorlevel%

rem The sequence number the next index gets: one above the one in HEAD, so a
rem working copy that isn't committed yet doesn't count. Before HEAD has an
rem index.pcat it's one above the old index.txt's, so the numbers go on.
:sequence
rem The tool reads HEAD from a .git folder, which a worktree doesn't have.
for /f %%c in ('git rev-parse HEAD') do set COMMIT=%%c
set SEQ=1
set PREV=index.pcat
git cat-file -e HEAD:index.pcat 2>nul
if not errorlevel 1 goto sequence_of
set PREV=index.txt
git cat-file -e HEAD:index.txt 2>nul
if errorlevel 1 exit /b 0
:sequence_of
set SEQ=
for /f "tokens=2" %%s in ('git show HEAD:%PREV% ^| findstr /b /c:"sequence "') do if not defined SEQ set /a SEQ=%%s+1
if not defined SEQ (
    echo HEAD:%PREV% has no sequence number
    exit /b 1
)
exit /b 0

:clean
if exist out rmdir /s /q out
exit /b 0

:lint
"%MAKE%" --no-print-directory -C src PLATFORM=win32 XA_SYSROOT=%XA_SYSROOT% %~1
exit /b %errorlevel%
