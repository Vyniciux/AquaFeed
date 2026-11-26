idf_component_register(SRCS "main.c"
		       INCLUDE_DIRS "." 
		       PRIV_REQUIRES web_server tests esp_driver_gpio esp_driver_uart esp_timer wifi_manager esp_adc camera espressif__esp32-camera)

