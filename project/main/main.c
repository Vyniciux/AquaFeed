#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"

// Includes do projeto
#include "web_server.h"

static const char *TAG = "MAIN";

// Estados do AquaFeed (Inicialmente)
typedef enum {
    STATE_INIT,		  // Se preparando para começar
    STATE_CONFIG_WIFI,    // Configurar o dispositivo
    STATE_IDLE,           // Aguardar ciclo 
    STATE_FEEDING         // Executar dosagem 
} aquafeed_state_t;

aquafeed_state_t current_state = STATE_INIT;

// Variável que sinaliza que a configuração terminou
// volatile para garantir que o compilador mantenha a variável viva
volatile bool configuracao_concluida = false;

void app_main(void) {
    ESP_LOGI(TAG, "Iniciando AquaFeed...");

    // Inicializa a memória não-volátil para salvar configurações
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    current_state = STATE_CONFIG_WIFI;

    // Loop principal (Máquina de Estados)
    while (1) {
        switch (current_state) {
            
            case STATE_CONFIG_WIFI:
                ESP_LOGI(TAG, "Iniciando configuração do sistema!");
                // Inicia o Access Point e o Servidor Web
                start_wifi_ap_and_server();
                
                // Aguarda o usuário preencher o formulário no celular
                while (!configuracao_concluida) {
                    vTaskDelay(pdMS_TO_TICKS(500));
                }
                
                ESP_LOGI(TAG, "Configuração recebida!");
               	// Desligar o ap e o wifi
		stop_wifi_ap_and_server();
                current_state = STATE_IDLE;
                break;

            case STATE_IDLE:
                ESP_LOGI(TAG, "Aguardando o próximo ciclo...");
                // TODO: Ler o RTC ou Timer para verificar se o intervalo configurado passou
                // TODO: Verificar se o botão de acionamento manual foi pressionado
                
                // Simulação de espera para testes (Mude de estado quando o tempo passar)
                vTaskDelay(pdMS_TO_TICKS(5000)); 
                // current_state = STATE_FEEDING; 
                break;

            case STATE_FEEDING:
                ESP_LOGI(TAG, "Estado: ALIMENTANDO");
                // TODO: motor_liberar_porcao();
                // TODO: sensor_ler_nivel();
                // TODO: camera_capturar_imagem();
                // TODO: enviar_pacote_de_dados();
                
                current_state = STATE_IDLE; // Retorna para a espera
                break;

            default:
                break;
	}
        vTaskDelay(pdMS_TO_TICKS(100)); // Previne o acionamento do Watchdog
    }
}
