idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES esp_eth esp_wifi esp_netif esp_event nvs_flash
                                     esp_driver_gpio esp_driver_uart esp_timer esp_app_format)
