# Retro_Metro: allocate the Arduino loopTask stack in PSRAM.
#
# The loop task is mostly idle while a game runs (the emulator lives on
# rm_game), so a PSRAM stack costs ~nothing — but it frees ~24 KB of
# contiguous internal RAM, which is what lets the GBA iwram (32 KB, the
# emulated ARM stack) stay in zero-wait SRAM.
#
# This runs before every build, is idempotent, and re-applies the patch
# automatically after an Arduino framework update wipes it.

Import("env")
import os

MARKER = "Retro_Metro: keep the loop task stack in PSRAM"

OLD = (
    "  loopTaskWDTEnabled = false;\n"
    "  initArduino();\n"
    "  xTaskCreateUniversal(loopTask, \"loopTask\", getArduinoLoopTaskStackSize(), NULL, 1, &loopTaskHandle, ARDUINO_RUNNING_CORE);"
)

NEW = (
    "  loopTaskWDTEnabled = false;\n"
    "  initArduino();\n"
    "#if defined(CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY)\n"
    "  // " + MARKER + " to leave contiguous\n"
    "  // internal RAM for emulator hot buffers (e.g. GBA iwram).\n"
    "  xTaskCreatePinnedToCoreWithCaps(loopTask, \"loopTask\", getArduinoLoopTaskStackSize(), NULL, 1, &loopTaskHandle, ARDUINO_RUNNING_CORE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);\n"
    "#else\n"
    "  xTaskCreateUniversal(loopTask, \"loopTask\", getArduinoLoopTaskStackSize(), NULL, 1, &loopTaskHandle, ARDUINO_RUNNING_CORE);\n"
    "#endif"
)


def apply_patch():
    pkg_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    if not pkg_dir:
        return
    main_cpp = os.path.join(pkg_dir, "cores", "esp32", "main.cpp")
    if not os.path.isfile(main_cpp):
        return
    with open(main_cpp, "r") as f:
        src = f.read()
    if MARKER in src:
        return
    if OLD not in src:
        print("[patch_arduino_loopstack] WARNING: main.cpp pattern not found, "
              "loopTask stack patch NOT applied")
        return
    with open(main_cpp, "w") as f:
        f.write(src.replace(OLD, NEW, 1))
    print("[patch_arduino_loopstack] applied: loopTask stack -> PSRAM")


apply_patch()
