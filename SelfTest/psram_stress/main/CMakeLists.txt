idf_component_register(
  SRCS "main.cpp"
  PRIV_REQUIRES esp_mm esp_timer heap esp_driver_dma esp_driver_tsens esp_hal_mspi esp_psram soc
)
