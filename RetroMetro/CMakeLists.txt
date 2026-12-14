file(GLOB_RECURSE app_sources
  "${CMAKE_CURRENT_LIST_DIR}/*.c"
  "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
  "${CMAKE_SOURCE_DIR}/src/*.c"
  "${CMAKE_SOURCE_DIR}/src/*.cpp"
)

idf_component_register(
  SRCS ${app_sources}
  INCLUDE_DIRS "."
  REQUIRES lvgl
)

# Raise optimization only for mGBA's instruction dispatch loop. The
# instruction handlers already request O3 locally; keep the memory bus,
# renderer, and all other systems at the ESP-IDF default.
set(gba_hotpath_sources
  "${CMAKE_SOURCE_DIR}/src/machines/gba/core/src/arm/arm.c"
)
set_source_files_properties(${gba_hotpath_sources} PROPERTIES COMPILE_OPTIONS "-O3")
