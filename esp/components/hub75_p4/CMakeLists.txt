# ESP32-P4 HUB75 PARLIO streaming driver component (512x64 4x1 rotated 180°).

idf_component_register(
    SRCS
        "src/row_packer.cpp"
        "src/parlio_ring.cpp"
        "src/driver.cpp"
    INCLUDE_DIRS
        "include"
    REQUIRES
        esp_driver_dma
        esp_driver_gpio
        esp_driver_parlio
        esp_hal_dma
        esp_hw_support
        esp_mm
        esp_psram
        esp_timer
        freertos
)

target_compile_options(${COMPONENT_LIB} PRIVATE -O3)

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_20)
target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wall
    -Wextra
    -Werror=return-type
    -Werror=switch
    -Werror=implicit-fallthrough
    -Werror=unused-variable
)
