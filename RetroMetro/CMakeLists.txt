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

# Keep mGBA's instruction dispatch loop at the ESP-IDF performance default
# (O2) while investigating the GBA save-time heap-corruption panic.
