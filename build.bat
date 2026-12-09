@echo off
setlocal
set ROOT=C:\gcmb\Demo_Code
set ARMCC=C:\Keil_v5\ARM\ARMCC\bin
set OBJ=%ROOT%\Output
set INC=-I"%ROOT%\Libraries\CMSIS" -I"%ROOT%\User" -I"%ROOT%\Libraries\FWlib\inc"
set DEF=-DSTM32F10X_HD -DUSE_STDPERIPH_DRIVER
set CFLAGS=--c99 --cpu Cortex-M3 %DEF% %INC% -O2 --apcs=interwork

mkdir "%OBJ%" 2>nul

"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\main.c" -o "%OBJ%\main.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_gpio.c" -o "%OBJ%\stm32f10x_gpio.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_rcc.c" -o "%OBJ%\stm32f10x_rcc.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\misc.c" -o "%OBJ%\misc.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\CMSIS\core_cm3.c" -o "%OBJ%\core_cm3.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\CMSIS\system_stm32f10x.c" -o "%OBJ%\system_stm32f10x.o"
if errorlevel 1 goto fail

"%ARMCC%\armasm.exe" --cpu Cortex-M3 --apcs=interwork -I"%ROOT%\Libraries\CMSIS" "%ROOT%\Libraries\CMSIS\startup\startup_stm32f10x_hd.s" -o "%OBJ%\startup_stm32f10x_hd.o"
if errorlevel 1 goto fail

"%ARMCC%\armlink.exe" --cpu Cortex-M3 --scatter "%ROOT%\Output\Hex_ZH.sct" ^
  "%OBJ%\startup_stm32f10x_hd.o" ^
  "%OBJ%\main.o" ^
  "%OBJ%\stm32f10x_gpio.o" ^
  "%OBJ%\stm32f10x_rcc.o" ^
  "%OBJ%\misc.o" ^
  "%OBJ%\core_cm3.o" ^
  "%OBJ%\system_stm32f10x.o" ^
  -o "%OBJ%\SevenColorLED.axf"
if errorlevel 1 goto fail

"%ARMCC%\fromelf.exe" --i32combined --output "%ROOT%\Output\七色流水灯.hex" "%OBJ%\SevenColorLED.axf"
if errorlevel 1 goto fail

echo BUILD_OK
exit /b 0

:fail
echo BUILD_FAIL
exit /b 1
