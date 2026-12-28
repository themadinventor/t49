cmake_minimum_required(VERSION 3.21)
project(t49 C)

set(CMAKE_C_STANDARD 11)
set(CPU -mcpu=cortex-m3 -mthumb)

add_library(common OBJECT src/startup.c src/clock.c src/rtt.c
    src/board.c src/usb_cdc.c src/crc32.c src/image.c)
target_include_directories(common PUBLIC include src)
target_compile_options(common PUBLIC ${CPU} -g3 -Wall -Wextra -Wshadow
    -ffunction-sections -fdata-sections -ffreestanding)

# t49_image(<name> <linker script> <sources...>)
function(t49_image name script)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE common)
  target_link_options(${name} PRIVATE ${CPU} -nostartfiles --specs=nano.specs
      -Wl,--gc-sections -Wl,-Map=${name}.map
      -L${CMAKE_SOURCE_DIR}/ld -T${CMAKE_SOURCE_DIR}/ld/${script})
  set_target_properties(${name} PROPERTIES SUFFIX .elf
      LINK_DEPENDS "${CMAKE_SOURCE_DIR}/ld/${script};${CMAKE_SOURCE_DIR}/ld/sections.ld")
  add_custom_command(TARGET ${name} POST_BUILD
      COMMAND ${CMAKE_OBJCOPY} -O binary ${name}.elf ${name}.bin
      COMMAND ${CMAKE_SIZE} ${name}.elf)
endfunction()

# version.h: git hash and build date, checked on every build
set(GENERATED ${CMAKE_BINARY_DIR}/generated)
add_custom_target(version BYPRODUCTS ${GENERATED}/version.h
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${GENERATED}/version.h
            -P ${CMAKE_SOURCE_DIR}/cmake/version.cmake)
add_library(ui OBJECT src/display.c src/font.c src/status.c src/shell.c)
target_link_libraries(ui PRIVATE common)
target_include_directories(ui PRIVATE ${GENERATED})
add_dependencies(ui version)

set(APP src/main.c src/kline.c src/bridge.c src/trace.c $<TARGET_OBJECTS:ui>)
t49_image(t49 flash.ld ${APP} src/kline_hal.c src/header.c # the firmware
    src/mode.c src/elm.c src/reader.c src/menu.c src/settings.c src/flash.c)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(TARGET t49 POST_BUILD
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/addcrc.py t49.bin)
t49_image(boot boot.ld boot/main.c src/flash.c boot/screen.c src/display.c) # USB bootloader
# For testing, from RAM. The other modes do not fit there; tests/run.sh tests them on the PC.
t49_image(t49_ram ram.ld ${APP} src/kline_hal.c tools/sim/raw_only.c)
t49_image(t49_sim ram.ld ${APP} tools/sim/kline_hal_sim.c tools/sim/raw_only.c) # simulated K-line
t49_image(usbecho ram.ld tools/usbecho/usbecho.c)   # USB test
t49_image(probe ram.ld tools/probe/probe.c)   # hardware bring-up helper, RAM only

add_custom_target(flash
    COMMAND JLinkExe -NoGui 1 -device MM32F103RBT -if SWD -speed 2000 -autoconnect 1
            -ExitOnError 1 -CommandFile ${CMAKE_SOURCE_DIR}/tools/flash.jlink
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    DEPENDS boot t49 USES_TERMINAL)

add_custom_target(update # over USB, through the bootloader
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/update.py t49.bin
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    DEPENDS t49 USES_TERMINAL)
