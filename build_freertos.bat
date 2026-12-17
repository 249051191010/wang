@echo off
setlocal
set ROOT=C:\gcmb\Demo_Code
set ARMCC=C:\Keil_v5\ARM\ARMCC\bin
set RTOS=%ROOT%\FreeRTOS\Source
set OBJ=%ROOT%\Output
set INC=-I"%ROOT%\Libraries\CMSIS" -I"%ROOT%\Libraries\FWlib\inc" -I"%ROOT%\User" -I"%ROOT%\User\usart" -I"%ROOT%\User\Led" -I"%ROOT%\User\beep" -I"%ROOT%\User\Key" -I"%ROOT%\User\SysTick" -I"%ROOT%\User\dht11" -I"%RTOS%\include" -I"%RTOS%\portable\RVDS\ARM_CM3"
set DEF=-DSTM32F10X_HD -DUSE_STDPERIPH_DRIVER
set CFLAGS=--c99 --cpu Cortex-M3 %DEF% %INC% -O2 --apcs=interwork

mkdir "%OBJ%" 2>nul

"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\app_freertos_main.c" -o "%OBJ%\rtos_app_main.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\usart\bsp_usart.c" -o "%OBJ%\rtos_bsp_usart.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\Led\bsp_led.c" -o "%OBJ%\rtos_bsp_led.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\beep\bsp_beep.c" -o "%OBJ%\rtos_bsp_beep.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\Key\bsp_key_exti_rtos.c" -o "%OBJ%\rtos_bsp_key.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\SysTick\bsp_systick.c" -o "%OBJ%\rtos_bsp_systick.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\User\dht11\bsp_dht11.c" -o "%OBJ%\rtos_bsp_dht11.o"
if errorlevel 1 goto fail

"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_gpio.c" -o "%OBJ%\rtos_stm32f10x_gpio.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_rcc.c" -o "%OBJ%\rtos_stm32f10x_rcc.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_usart.c" -o "%OBJ%\rtos_stm32f10x_usart.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_exti.c" -o "%OBJ%\rtos_stm32f10x_exti.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\stm32f10x_tim.c" -o "%OBJ%\rtos_stm32f10x_tim.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\FWlib\src\misc.c" -o "%OBJ%\rtos_misc.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\CMSIS\core_cm3.c" -o "%OBJ%\rtos_core_cm3.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%ROOT%\Libraries\CMSIS\system_stm32f10x.c" -o "%OBJ%\rtos_system_stm32f10x.o"
if errorlevel 1 goto fail

rem ---------- FreeRTOS V9.0.0 kernel ----------
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\tasks.c" -o "%OBJ%\rtos_tasks.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\queue.c" -o "%OBJ%\rtos_queue.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\list.c" -o "%OBJ%\rtos_list.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\timers.c" -o "%OBJ%\rtos_timers.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\event_groups.c" -o "%OBJ%\rtos_event_groups.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\croutine.c" -o "%OBJ%\rtos_croutine.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\portable\RVDS\ARM_CM3\port.c" -o "%OBJ%\rtos_port.o"
if errorlevel 1 goto fail
"%ARMCC%\armcc.exe" %CFLAGS% -c "%RTOS%\portable\MemMang\heap_4.c" -o "%OBJ%\rtos_heap_4.o"
if errorlevel 1 goto fail

"%ARMCC%\armasm.exe" --cpu Cortex-M3 --apcs=interwork -I"%ROOT%\Libraries\CMSIS" "%ROOT%\Libraries\CMSIS\startup\startup_stm32f10x_hd.s" -o "%OBJ%\rtos_startup.o"
if errorlevel 1 goto fail

"%ARMCC%\armlink.exe" --cpu Cortex-M3 --scatter "%OBJ%\Hex_ZH.sct" ^
  "%OBJ%\rtos_startup.o" ^
  "%OBJ%\rtos_app_main.o" ^
  "%OBJ%\rtos_bsp_usart.o" ^
  "%OBJ%\rtos_bsp_led.o" ^
  "%OBJ%\rtos_bsp_beep.o" ^
  "%OBJ%\rtos_bsp_key.o" ^
  "%OBJ%\rtos_bsp_systick.o" ^
  "%OBJ%\rtos_bsp_dht11.o" ^
  "%OBJ%\rtos_stm32f10x_gpio.o" ^
  "%OBJ%\rtos_stm32f10x_rcc.o" ^
  "%OBJ%\rtos_stm32f10x_usart.o" ^
  "%OBJ%\rtos_stm32f10x_exti.o" ^
  "%OBJ%\rtos_stm32f10x_tim.o" ^
  "%OBJ%\rtos_misc.o" ^
  "%OBJ%\rtos_core_cm3.o" ^
  "%OBJ%\rtos_system_stm32f10x.o" ^
  "%OBJ%\rtos_tasks.o" ^
  "%OBJ%\rtos_queue.o" ^
  "%OBJ%\rtos_list.o" ^
  "%OBJ%\rtos_timers.o" ^
  "%OBJ%\rtos_event_groups.o" ^
  "%OBJ%\rtos_croutine.o" ^
  "%OBJ%\rtos_port.o" ^
  "%OBJ%\rtos_heap_4.o" ^
  -o "%OBJ%\FREERTOS_APP.axf"
if errorlevel 1 goto fail

"%ARMCC%\fromelf.exe" --i32combined --output "%OBJ%\FREERTOS_APP.hex" "%OBJ%\FREERTOS_APP.axf"
if errorlevel 1 goto fail

echo BUILD_OK
exit /b 0

:fail
echo BUILD_FAIL
exit /b 1
