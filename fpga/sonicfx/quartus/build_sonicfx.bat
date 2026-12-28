@echo off
rem build_sonicfx.bat - Sonic2011_32X_SDFX's FPGA core (fpga\sonicfx): mega-pro.rbf for the .32x
rem   krikzz's SSF mapper + the sound core (music streamed from the SD card, six effect voices) + the special stages' floor
rem
rem Double-click it, or: build_sonicfx.bat 1 3 5     (fitter seeds to try, one after the other; default: 1)
rem It copies the core into krikzz's FPGA tree, builds each seed with Quartus (about 10 minutes a seed) and keeps
rem every seed's file as sonicfx_seedN.rbf beside this .bat with its fit and timing lines in sonicfx_seedN.txt.
rem The first seed whose slacks are all positive is copied to mega-pro.rbf: that file goes beside the .32x on the card.
set QUARTUS=S:\KoboPort\sega-toolchain-12.1\sega\altera_lite\quartus\bin64\quartus_sh.exe
set FPGA=S:\KoboPort\sega-toolchain-12.1\sega\fpga_work\mega-ed-pub\fpga
set NOPAUSE=%SONICFX_NOPAUSE%

set SRC=%~dp0..
if not exist "%QUARTUS%" ( echo *** Quartus not found: %QUARTUS% & goto :fail )
if not exist "%FPGA%\fpga_pro\map_ssf\mega-pro.qsf" ( echo *** krikzz's FPGA tree not found: %FPGA% & goto :fail )

if not exist "%FPGA%\mapper\map_sonicfx" mkdir "%FPGA%\mapper\map_sonicfx"
if not exist "%FPGA%\fpga_pro\map_sonicfx" mkdir "%FPGA%\fpga_pro\map_sonicfx"
copy /y "%SRC%\mapper\hub.sv"          "%FPGA%\mapper\map_sonicfx\" >nul
copy /y "%SRC%\mapper\map_sonicfx.sv"  "%FPGA%\mapper\map_sonicfx\" >nul
copy /y "%SRC%\rtl\sonicfx_snd.sv"     "%FPGA%\mapper\map_sonicfx\" >nul
copy /y "%SRC%\rtl\sfloor_core.sv"     "%FPGA%\mapper\map_sonicfx\" >nul
rem krikzz's SSF mapper, unchanged
copy /y "%FPGA%\mapper\map_ssf\map_ssf.sv" "%FPGA%\mapper\map_sonicfx\" >nul
copy /y "%SRC%\quartus\mega-pro.qpf" "%FPGA%\fpga_pro\map_sonicfx\" >nul
copy /y "%SRC%\quartus\topcfg.sv"    "%FPGA%\fpga_pro\map_sonicfx\" >nul

set SEEDS=%*
if "%SEEDS%"=="" set SEEDS=1
set GOOD=
del "%~dp0sonicfx_result.txt" 2>nul
for %%S in (%SEEDS%) do call :one %%S
echo.
if "%GOOD%"=="" (
  echo *** no seed met timing: see sonicfx_seedN.txt
  echo NO SEED MET TIMING>> "%~dp0sonicfx_result.txt"
) else (
  copy /y "%~dp0sonicfx_seed%GOOD%.rbf" "%~dp0mega-pro.rbf" >nul
  echo Done: mega-pro.rbf beside this .bat is seed %GOOD%.
  echo GOOD SEED %GOOD%>> "%~dp0sonicfx_result.txt"
  certutil -hashfile "%~dp0mega-pro.rbf" SHA256 >> "%~dp0sonicfx_result.txt"
)
echo FINISHED>> "%~dp0sonicfx_result.txt"
if "%NOPAUSE%"=="" pause
exit /b 0

:one
echo Building map_sonicfx, seed %1 (about 10 minutes)...
copy /y "%SRC%\quartus\mega-pro.qsf" "%FPGA%\fpga_pro\map_sonicfx\" >nul
rem (the redirection first: "SEED 1>>" would be read as "send stream 1 to", and the .qsf ends without a line end)
>>"%FPGA%\fpga_pro\map_sonicfx\mega-pro.qsf" echo.
>>"%FPGA%\fpga_pro\map_sonicfx\mega-pro.qsf" echo set_global_assignment -name SEED %1
pushd "%FPGA%\fpga_pro"
"%QUARTUS%" --flow compile map_sonicfx/mega-pro > map_sonicfx\build_seed%1.log 2>&1
set RC=%ERRORLEVEL%
popd
set OUT=%~dp0sonicfx_seed%1.txt
echo seed %1, Quartus exit %RC%> "%OUT%"
type "%FPGA%\fpga_pro\map_sonicfx\output_files\mega-pro.fit.summary" >> "%OUT%" 2>nul
type "%FPGA%\fpga_pro\map_sonicfx\output_files\mega-pro.sta.summary" >> "%OUT%" 2>nul
if not "%RC%"=="0" (
  echo *** Quartus stopped on seed %1: see %FPGA%\fpga_pro\map_sonicfx\build_seed%1.log
  findstr /i /c:"Error (" "%FPGA%\fpga_pro\map_sonicfx\build_seed%1.log" >> "%OUT%"
  echo SEED %1 FAILED>> "%~dp0sonicfx_result.txt"
  exit /b 0
)
copy /y "%FPGA%\fpga_pro\map_sonicfx\output_files\mega-pro.rbf" "%~dp0sonicfx_seed%1.rbf" >nul
type "%OUT%" | findstr /i "Total.logic Total.memory Slack"
rem a seed is good when no slack line shows a minus sign
findstr /r /c:"Slack : -" "%OUT%" >nul
if errorlevel 1 (
  echo SEED %1 MET TIMING>> "%~dp0sonicfx_result.txt"
  if "%GOOD%"=="" set GOOD=%1
) else (
  echo SEED %1 negative slack>> "%~dp0sonicfx_result.txt"
)
exit /b 0

:fail
echo FAILED TO START>> "%~dp0sonicfx_result.txt"
if "%NOPAUSE%"=="" pause
exit /b 1
