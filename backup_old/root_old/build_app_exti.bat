@echo off
setlocal
set ROOT=C:\gcmb\Demo_Code
set ARMCC=C:\Keil_v5\ARM\ARMCC\bin
set OBJ=%ROOT%\Output
set INC=-I"%ROOT%\Libraries\CMSIS" -I"%ROOT%\User" -I"%ROOT%\User\Led" -I"%ROOT%\User\SysTick" -I"%ROOT%\User\beep" -I"%ROOT%\User\Key" -I"%ROOT%\Libraries\FWlib\inc"
set DEF=-DSTM32F10X_HD -DUSE_STDPERIPH_DRIVER
set CFLAGS=--c99 --cpu Cortex-M3 %DEF% %INC% -O2 --apcs=interwork

mkdir "%OBJ%" 2>nul

"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\app_k1k2_exti.c" -o "%OBJ%\exti_app.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\Key\bsp_key_exti.c" -o "%OBJ%\exti_bsp_key.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\Led\bsp_led.c" -o "%OBJ%\exti_bsp_led.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\SysTick\bsp_systick.c" -o "%OBJ%\exti_bsp_systick.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\beep\bsp_beep.c" -o "%OBJ%\exti_bsp_beep.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_gpio.c" -o "%OBJ%\exti_stm32f10x_gpio.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_rcc.c" -o "%OBJ%\exti_stm32f10x_rcc.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_exti.c" -o "%OBJ%\exti_stm32f10x_exti.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\misc.c" -o "%OBJ%\exti_misc.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\CMSIS\core_cm3.c" -o "%OBJ%\exti_core_cm3.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\CMSIS\system_stm32f10x.c" -o "%OBJ%\exti_system_stm32f10x.o"
if errorlevel 1 goto fail

"%ARMCC%\armasm.exe" --cpu Cortex-M3 --apcs=interwork -I"%ROOT%\Libraries\CMSIS" "%ROOT%\Libraries\CMSIS\startup\startup_stm32f10x_hd.s" -o "%OBJ%\exti_startup.o"
if errorlevel 1 goto fail

"%ARMCC%\armlink.exe" --cpu Cortex-M3 --scatter "%OBJ%\Hex_ZH.sct" ^
  "%OBJ%\exti_startup.o" ^
  "%OBJ%\exti_app.o" ^
  "%OBJ%\exti_bsp_key.o" ^
  "%OBJ%\exti_bsp_led.o" ^
  "%OBJ%\exti_bsp_systick.o" ^
  "%OBJ%\exti_bsp_beep.o" ^
  "%OBJ%\exti_stm32f10x_gpio.o" ^
  "%OBJ%\exti_stm32f10x_rcc.o" ^
  "%OBJ%\exti_stm32f10x_exti.o" ^
  "%OBJ%\exti_misc.o" ^
  "%OBJ%\exti_core_cm3.o" ^
  "%OBJ%\exti_system_stm32f10x.o" ^
  -o "%OBJ%\K1K2_EXTI_LED_BEEP.axf"
if errorlevel 1 goto fail

"%ARMCC%\fromelf.exe" --i32combined --output "%OBJ%\K1K2_EXTI_LED_BEEP.hex" "%OBJ%\K1K2_EXTI_LED_BEEP.axf"
if errorlevel 1 goto fail

echo BUILD_OK
exit /b 0

:fail
echo BUILD_FAIL
exit /b 1
