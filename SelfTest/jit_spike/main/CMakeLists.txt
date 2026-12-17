# gba_core is a link to the firmware's core. PlatformIO names the objects of
# sources outside the project by file name only, and several of these share one.
# It is not in main/, which PlatformIO would compile a second time.
file(GLOB_RECURSE gba_sources
  "${CMAKE_CURRENT_LIST_DIR}/../gba_core/*.c"
  "${CMAKE_CURRENT_LIST_DIR}/../gba_core/*.S"
)

idf_component_register(
  SRCS "main.cpp" "jit_buffer.cpp" "mixer_bench.cpp" "mixer_guest.c" ${gba_sources}
  INCLUDE_DIRS "."
  PRIV_REQUIRES esp_mm esp_timer heap
)
