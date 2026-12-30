idf_component_register(SRCS "main.cpp"
                            "ac/ac_controller.cpp"
                            "ac/ac_timer.cpp"
                            "ac/islandaire.cpp"
                            "ir/button_store.cpp"
                            "ir/code_log.cpp"
                            "ir/ir_receiver.cpp"
                            "ir/ir_sender.cpp"
                            "ir/remote.cpp"
                            "network/google_home.cpp"
                            "network/web_server.cpp"
                            "network/wifi_manager.cpp"
                            "system/storage.cpp"
                            "system/wall_clock.cpp"
                       INCLUDE_DIRS "ac" "ir" "network" "system"
                       PRIV_REQUIRES esp_app_format
                                     esp_driver_gpio
                                     esp_driver_rmt
                                     esp_http_server
                                     esp_netif
                                     esp_timer
                                     esp_wifi
                                     nvs_flash
                       EMBED_FILES "www/index.html")

# google_home.cpp handles Sinric Pro's commands itself, with functions the component
# does not offer publicly. Check them when changing the component's version.
idf_component_get_property(sinricpro_dir sinricpro__esp-idf COMPONENT_DIR)
target_include_directories(${COMPONENT_LIB} PRIVATE "${sinricpro_dir}/src/core")
