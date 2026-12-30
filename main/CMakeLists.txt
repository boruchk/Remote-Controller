idf_component_register(SRCS "main.cpp"
                            "ac_controller.cpp"
                            "ac_timer.cpp"
                            "button_store.cpp"
                            "code_log.cpp"
                            "ir_receiver.cpp"
                            "ir_sender.cpp"
                            "islandaire.cpp"
                            "remote.cpp"
                            "storage.cpp"
                            "wall_clock.cpp"
                            "web_server.cpp"
                            "wifi_manager.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_app_format
                                     esp_driver_gpio
                                     esp_driver_rmt
                                     esp_http_server
                                     esp_netif
                                     esp_timer
                                     esp_wifi
                                     nvs_flash
                       EMBED_FILES "www/index.html")
