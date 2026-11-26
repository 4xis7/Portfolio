idf_component_register(SRCS "main.c"
                            "app_nvs.c"
                            "app_spiffs.c"
                            "app_webserver.c"  # <-- เช็กตัวสะกดตรงนี้ให้ดีๆ
                            "app_ethernet.c"
                            "app_wifi.c"
                            "app_rs232.c"
                            "app_switch.c"
                       INCLUDE_DIRS ".")