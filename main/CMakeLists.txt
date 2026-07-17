idf_component_register(SRCS "main.c"
                    INCLUDE_DIRS "."
                    REQUIRES 
                        esp_wifi 
                        esp_event 
                        nvs_flash 
                        esp_http_server 
                        esp_http_client
                        app_update
                        esp_driver_gpio
                        esp_https_ota
                        mbedtls
                    )
