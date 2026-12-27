idf_component_register(SRCS "main.cpp"
                            "code_log.cpp"
                            "ir_receiver.cpp"
                            "web_server.cpp"
                            "wifi_manager.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_app_format
                                     esp_http_server
                                     esp_netif
                                     esp_timer
                                     esp_wifi
                                     nvs_flash
                       EMBED_FILES "www/index.html")
