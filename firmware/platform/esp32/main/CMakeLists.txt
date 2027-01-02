# The shared module code (firmware/core, firmware/net) plus this platform layer.
set(FW ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(CORE proto manchester objects controller api auth crypto tunnel weather smart api_smart limits feeding api_feeding mowing api_mowing api_valves api_backup alerts mqtt api_mqtt api_calendar api_web api_clock api_dry tz_table seal api_wifi ble_setup debug api_debug esphome api_esphome api_release)
set(SRCS main.cpp link_esp32.cpp tls_esp.cpp wifi.cpp captive_dns.cpp ble.cpp ota.cpp button.cpp board.cpp web_page.cpp)
foreach(f ${CORE})
  list(APPEND SRCS ${FW}/core/${f}.cpp)
endforeach()
list(APPEND SRCS ${FW}/net/http_server.cpp ${FW}/net/relay_client.cpp ${FW}/net/https_get.cpp ${FW}/net/mqtt_client.cpp ${FW}/net/esphome_server.cpp
                 ${FW}/third_party/micro-ecc/uECC.c)

idf_component_register(SRCS ${SRCS}
                       INCLUDE_DIRS . ${FW}/core ${FW}/net
                       EMBED_TXTFILES ${FW}/web/index.html
                       REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_timer esp_driver_gpio esp_driver_uart
                                mbedtls fatfs wear_levelling lwip esp_hw_support app_update pthread bt)
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wno-missing-field-initializers)
