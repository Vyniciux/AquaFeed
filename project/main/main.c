#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"

// Includes do projeto
#include "web_server.h"
#include "wifi_manager.h"
#include "tests.h"

#define PINO_BOTAO_MANUAL GPIO_NUM_0
#define LED_PLACA GPIO_NUM_2

static const char *TAG = "MAIN";

// Estados do AquaFeed (Inicialmente)
typedef enum {
    STATE_INIT,		 		// Se preparando para começar
    STATE_CONFIG,    		// Configurar o dispositivo
    STATE_IDLE,           	// Aguardar ciclo 
    STATE_FEEDING,         	// Executar dosagem 
    STATE_REPORTING			// Junta as informações e manda pro usuário
} aquafeed_state_t;

aquafeed_state_t current_state = STATE_INIT;

// Variável que sinaliza que a configuração terminou
// volatile para garantir que o compilador mantenha a variável viva
volatile bool configuracao_concluida = false;

// Variáveis para o calculo do intervalo de alimentação
static uint64_t ultimo_disparo_us = 0;	
static uint64_t intervalo_configurado_min = 0;

// Funções
void inicializar_nvs(void);
void configurar_led(void);
void configurar_botao_wakeup(void);
int64_t tempo_restante(void);
void uint32_para_binario(uint32_t valor, char *buffer);
 
void app_main(void) {
    ESP_LOGI(TAG, "Iniciando AquaFeed...");
    current_state = STATE_IDLE;

	inicializar_nvs(); // Inicializa a memória não volátio
	configurar_led();
	configurar_botao_wakeup();
	
    // Loop principal (Máquina de Estados)
    while (1) {
        switch (current_state) {
            
            case STATE_CONFIG: {
                ESP_LOGI(TAG, "Iniciando configuração do sistema!");
                // Inicia o Access Point e o Servidor Web
                start_wifi_ap_and_server();
                
                // Aguarda o usuário preencher o formulário no celular
                while (!configuracao_concluida) {
                    vTaskDelay(pdMS_TO_TICKS(500));
                }
              
                test_memory(); // Teste 
                
                ESP_LOGI(TAG, "Configuração recebida!");
				stop_wifi_ap_and_server();	// Desligar o ap e o wifi
				
                current_state = STATE_IDLE;
                break;
			}
			
            case STATE_IDLE: {
                ESP_LOGI(TAG, "Aguardando o próximo ciclo...");
                
                uint64_t contagem = tempo_restante();
				ESP_LOGI(TAG, "Tempo restante: %lld segundos", contagem / 1000000ULL);
				
                // Garante que o log acima termine de sair na serial antes de pausar os clocks
				uart_wait_tx_idle_polling(CONFIG_ESP_CONSOLE_UART_NUM);
			
                // Cameça dormir e acorda na hora de alimentar
				ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(contagem));
				esp_light_sleep_start();
                
                // Continua após acordar
				uint32_t causas = esp_sleep_get_wakeup_causes();
				char causas_bin[70];
				uint32_para_binario(causas, causas_bin);
				ESP_LOGI(TAG, "Bitmask retornada pelo esp: %s", causas_bin);
				
                if (causas & (1U << ESP_SLEEP_WAKEUP_GPIO)) {
                    ESP_LOGI(TAG, "Botão de alimentação pressionado!");
                    // Aguarda soltar o botão + debounce para não disparar duas vezes seguidas
                    while (gpio_get_level(PINO_BOTAO_MANUAL) == 0) {
                        vTaskDelay(pdMS_TO_TICKS(50));
                    }
                    vTaskDelay(pdMS_TO_TICKS(200));
                    current_state = STATE_FEEDING;
                }
                else if (causas & (1U << ESP_SLEEP_WAKEUP_TIMER)) {
                    ESP_LOGI(TAG, "Intervalo de espera acabou!");
                    ultimo_disparo_us = esp_timer_get_time();
                    current_state = STATE_FEEDING;
                }
                
                break;
			}
			
            case STATE_FEEDING: {
                ESP_LOGI(TAG, "Estado: ALIMENTANDO");
                // TODO: motor_liberar_porcao();
                // TODO: sensor_ler_nivel();
                // TODO: camera_capturar_imagem();
                // TODO: enviar_pacote_de_dados();
                
                // Pisca o led para visualizar o acionamento
				for(int i=0; i < 25; i++){
					gpio_set_level(LED_PLACA, i%2);
					vTaskDelay(pdMS_TO_TICKS(500));
				}
				
                current_state = STATE_REPORTING; // Retorna para a espera
                break;
			}
			
            case STATE_REPORTING: {
                ESP_LOGI(TAG, "Estado: REPORTANDO");
                
                // Está tudo mockado, ainda não puxo da configuração
                conectar_wifi_sta("","");
                // TODO: reunir_todas_as_informações();
                // TODO: enviar_todos_todos_os_dados();
                
                enviar_mensagem_telegram("", 
										"",
										"Peixe hipotético tecnicamente alimentado!");
										
                vTaskDelay(pdMS_TO_TICKS(10000));
                
                desligar_wifi_sta();
                current_state = STATE_IDLE; // Retorna para a espera
                break;
            }

            default: {
                break;
            }
            
		}
		
        vTaskDelay(pdMS_TO_TICKS(100)); // Previne o acionamento do Watchdog
    }
}

void configurar_led(void) {
    gpio_reset_pin(LED_PLACA);
    gpio_set_direction(LED_PLACA, GPIO_MODE_OUTPUT);
}

void inicializar_nvs(void){
	// Inicializa a memória não-volátil para salvar configurações
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

 int64_t tempo_restante(void){
	// Calcula o tempo para a próxima alimentação
	uint64_t agora_us = esp_timer_get_time();
	uint64_t tempo_passado_us = agora_us - ultimo_disparo_us;
	uint64_t intervalo = intervalo_configurado_min * 60000000ULL;
	if(intervalo_configurado_min == 0) intervalo = 3600000000ULL;
	
	if(tempo_passado_us > intervalo) return 0;
	return intervalo - tempo_passado_us;
}

void configurar_botao_wakeup(void) {
	// Configura o pino do botão como entrada com pull-up
    gpio_reset_pin(PINO_BOTAO_MANUAL);
    gpio_set_direction(PINO_BOTAO_MANUAL, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PINO_BOTAO_MANUAL, GPIO_PULLUP_ONLY);

	// Habilita o despertar quando o botão for pressionado
    ESP_ERROR_CHECK(gpio_wakeup_enable(PINO_BOTAO_MANUAL, GPIO_INTR_LOW_LEVEL));
    ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
}

void uint32_para_binario(uint32_t valor, char *buffer) {
    for (int i = 31; i >= 0; i--) {
        *buffer++ = (valor & (1U << i)) ? '1' : '0';
        
        // Adiciona um espaço a cada 8 bits para facilitar a contagem das posições
        if (i > 0 && (i % 8 == 0)) {
            *buffer++ = ' ';
        }
    }
    *buffer = '\0';
}
