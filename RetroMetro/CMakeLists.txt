file(GLOB_RECURSE app_sources
  "${CMAKE_CURRENT_LIST_DIR}/*.c"
  "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
  "${CMAKE_SOURCE_DIR}/src/*.c"
  "${CMAKE_SOURCE_DIR}/src/*.cpp"
  "${CMAKE_SOURCE_DIR}/src/*.S"
)

idf_component_register(
  SRCS ${app_sources}
  INCLUDE_DIRS "."
  REQUIRES lvgl
)

# The firmware is built with -msave-restore to save space. In the GBA core those
# calls took a tenth of the time, so it saves its registers inline.
file(GLOB_RECURSE gba_core_sources "${CMAKE_SOURCE_DIR}/src/machines/gba/core/src/*.c")
set_source_files_properties(${gba_core_sources} PROPERTIES COMPILE_OPTIONS "-mno-save-restore")

# Stops the link if the code in internal RAM reaches the bootloader's code.
target_linker_script(${COMPONENT_LIB} INTERFACE "${CMAKE_CURRENT_LIST_DIR}/iram_limit.ld")
