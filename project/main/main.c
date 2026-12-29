#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "hal/adc_types.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_camera.h"
#include "esp_adc/adc_oneshot.h"
#include <time.h>
#include "esp_netif_sntp.h"

// Includes do projeto
#include "web_server.h"
#include "wifi_manager.h"
#include "tests.h"
#include "camera.h"

#define PINO_BOTAO_MANUAL GPIO_NUM_14 // Ative em 0
#define LED_PLACA GPIO_NUM_4  // Led de alerta, setado como o da placa
#define PINO_MOTOR GPIO_NUM_13 // Pino de controle do motor / ativação
#define PINO_SENSOR_VCC GPIO_NUM_15 // Pino que alimenta o sensor
#define CANAL_SENSOR_ADC  ADC_CHANNEL_5 // Pino para leitura do sensor - GPIO 12 no ESP32-cam
#define MS_POR_PORCAO 100 // Tempo base por unidade de porção / 250ms

static const char *TAG = "MAIN";

// Estados do AquaFeed (Inicialmente)
typedef enum {
    STATE_INIT,		 		// Se preparando para começar
    STATE_CONFIG,    		// Configurar o dispositivo
    STATE_IDLE,           	// Aguardar ciclo 
    STATE_FEEDING,         	// Executar dosagem 
    STATE_REPORTING			// Junta as informações e manda pro usuário
} aquafeed_state_t;

typedef struct {
    char ssid[32];
    char senha[64];
    char bot_token[64];
    char chat_id[32];
    int32_t intervalo;
    int32_t porcao;
} dados_aquafeed_t;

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
void configurar_motor(void);
void configurar_sensor(void);
int64_t tempo_restante(uint64_t intervalo);
void uint32_para_binario(uint32_t valor, char *buffer);
int ler_sensor(void);
void motor_liberar_porcao(int32_t porcao);
bool dispositivo_ja_configurado(void);
void carregar_dados_nvs(dados_aquafeed_t *dados);
void obter_data_hora_automatica(int32_t intervalo_horas, char *hora, char *data, char *proxima);
 
void app_main(void) {
    ESP_LOGI(TAG, "Iniciando AquaFeed...");

	inicializar_nvs(); // Inicializa a memória não volátio
    
    // Configurar pinos 
	configurar_led();
	configurar_botao_wakeup();
	configurar_motor();
    configurar_sensor();
    
    dados_aquafeed_t dados;
    
    if(dispositivo_ja_configurado()){
        carregar_dados_nvs(&dados);
        current_state = STATE_IDLE;
        ESP_LOGI(TAG, "Dispositivo já configurado!");
    }
    else{
        current_state = STATE_CONFIG;
    }   
    
    test_memory();
				
    // Pisca o LED indicador
    for(int i = 0; i<3; i++){
        gpio_set_level(LED_PLACA, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level(LED_PLACA, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    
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
              
                carregar_dados_nvs(&dados); // Carrega os novos dados
                
                ESP_LOGI(TAG, "Configuração recebida!");
				stop_wifi_ap_and_server();	// Desligar o ap e o wifi
				
                current_state = STATE_IDLE;
                break;
			}
			
            case STATE_IDLE: {
                ESP_LOGI(TAG, "Aguardando o próximo ciclo...");
                
                uint64_t contagem = tempo_restante((uint64_t) dados.intervalo);
				ESP_LOGI(TAG, "Tempo restante: %lld segundos", contagem / 1000000ULL);
				
                // Garante que o log acima termine de sair na serial antes de pausar os clocks
				uart_wait_tx_idle_polling(CONFIG_ESP_CONSOLE_UART_NUM);
			
                if(contagem > 0){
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
                    }
                    else if (causas & (1U << ESP_SLEEP_WAKEUP_TIMER)) {
                        ESP_LOGI(TAG, "Intervalo de espera acabou!");
                        
                    }
                } 
                
                current_state = STATE_FEEDING;
                
                break;
			}
			
            case STATE_FEEDING: {
                ESP_LOGI(TAG, "Estado: ALIMENTANDO");
                
                // Pisca o LED indicador
				gpio_set_level(LED_PLACA, 1);
                vTaskDelay(pdMS_TO_TICKS(100));
				gpio_set_level(LED_PLACA, 0);
                
				// Aciona o motor pelo tempo proporcional à porção configurada na NVS
				motor_liberar_porcao((int32_t)dados.porcao);
				
                ultimo_disparo_us = esp_timer_get_time();
                
                // Pula para parte de comunicação e envio dos dados
                current_state = STATE_REPORTING; 
                break;
			}
			
            case STATE_REPORTING: {
                ESP_LOGI(TAG, "Estado: REPORTANDO");
                
                // Lê o sensor óptico para estimar a quantidade de ração
                // Tem que ler antes do wifi por causa do pino do esp32-cam
				int nivel = ler_sensor();
                
                // Liga a câmera, tira a foto logo após cair a ração
                inicializar_camera();
                vTaskDelay(pdMS_TO_TICKS(3000));
                
                int numFotos = 2;
                camera_fb_t fotos[numFotos];

                for (int i = 0; i < numFotos; i++) {
                    // Acende o LED
                    gpio_set_level(LED_PLACA, 1);
                    vTaskDelay(pdMS_TO_TICKS(100));   
                                     
                    camera_fb_t *imagem = NULL;
                    capturar_imagem(&imagem);
                    gpio_set_level(LED_PLACA, 0);
                    
                    if (imagem != NULL && imagem->buf != NULL && imagem->len > 0) {
                        fotos[i].buf = heap_caps_malloc(imagem->len, MALLOC_CAP_SPIRAM);
                        if (fotos[i].buf != NULL) {
                            memcpy(fotos[i].buf, imagem->buf, imagem->len);
                            fotos[i].len = imagem->len;
                        }
                        esp_camera_fb_return(imagem); // Devolve o buffer ANTES de desligar a câmera
                    }
                    
                    if (i < numFotos-1) {
                        vTaskDelay(pdMS_TO_TICKS(3000));
                    }
                }

                // Desliga a câmera ANTES de ligar o Wi-Fi 
                esp_camera_deinit();
        
                // Conecta no Wi-Fi 
                if (conectar_wifi_sta(dados.ssid, dados.senha)) {
                    char hora_atual[6], data_atual[6], proxima_hora[6];
                    obter_data_hora_automatica(dados.intervalo, hora_atual, data_atual, proxima_hora);

                    char msg[100];
                    snprintf(msg, sizeof(msg), "Peixes alimentados às %s!\nPróxima alimentação às %s\nNível do reservatório: %d%%", hora_atual, proxima_hora, nivel);
                    ESP_LOGI(TAG, "%s", msg);

                    // Envia texto e a foto para o Telegram
                    enviar_mensagem_telegram(dados.bot_token,
                                             dados.chat_id,
                                             msg);
                    
                    for (int i = 0; i < numFotos; i++) {
                        enviar_foto_telegram(dados.bot_token,
                                             dados.chat_id,
                                             "",
                                             &fotos[i]);
                    }
                } 
                else {
                    ESP_LOGE(TAG, "Falha no Wi-Fi: descartando envio deste ciclo.");
                }
                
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

void configurar_sensor(void){
    gpio_reset_pin(PINO_SENSOR_VCC);
    gpio_set_direction(PINO_SENSOR_VCC, GPIO_MODE_OUTPUT);
    gpio_set_level(PINO_SENSOR_VCC, 0);
}

 int64_t tempo_restante(uint64_t intervalo){
	// Calcula o tempo para a próxima alimentação
	uint64_t agora_us = esp_timer_get_time();
	uint64_t tempo_passado_us = agora_us - ultimo_disparo_us;
	uint64_t intervalo_ticks = intervalo * 60000000ULL;
	if(intervalo_ticks == 0) intervalo_ticks = 3600000000ULL;
	
	if(tempo_passado_us > intervalo_ticks) return 0;
	return intervalo_ticks - tempo_passado_us;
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

void configurar_motor(void) {
    gpio_reset_pin(PINO_MOTOR);
    gpio_set_direction(PINO_MOTOR, GPIO_MODE_OUTPUT);
    gpio_set_level(PINO_MOTOR, 0); // Garante que o motor comece desligado
}

void motor_liberar_porcao(int32_t porcao) {

    if (porcao <= 0) {
        porcao = 1; 
    }

    uint32_t tempo_ligado_ms = (uint32_t)porcao * MS_POR_PORCAO;

    // Limite máximo de segurança / 15 segundos
    if (tempo_ligado_ms > 15000) {
        tempo_ligado_ms = 15000;
    }

    ESP_LOGI(TAG, "Acionando motor por %lu ms (Porcao: %ld)...", tempo_ligado_ms, porcao);

    // Liga os 3.3V
    gpio_set_level(PINO_MOTOR, 1);

    // Aguarda o tempo da dosagem
    vTaskDelay(pdMS_TO_TICKS(tempo_ligado_ms));

    gpio_set_level(PINO_MOTOR, 0);

    ESP_LOGI(TAG, "Dosagem concluida. Motor desligado.");
}

int ler_sensor(void) {
    int leitura_off = 0;
    int leitura_raw = -1;
    adc_oneshot_unit_handle_t adc_handle = NULL;

    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = ADC_UNIT_2,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    if (adc_oneshot_new_unit(&init_config, &adc_handle) != ESP_OK) {
        return -1;
    }

    adc_oneshot_chan_cfg_t config = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = ADC_ATTEN_DB_12, // Permite ler ate ~3,1V sem saturar com o resistor de 82k
    };
    adc_oneshot_config_channel(adc_handle, CANAL_SENSOR_ADC, &config);

    // Liga o emissor IR e aguarda 15 ms para estabilizar
    gpio_set_level(PINO_SENSOR_VCC, 1);
    vTaskDelay(pdMS_TO_TICKS(150));

    int media = 0;
    for (int i = 0; i < 10; i++) {
        adc_oneshot_read(adc_handle, CANAL_SENSOR_ADC, &leitura_raw);
        media += leitura_raw;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    media /= 10;

    gpio_set_level(PINO_SENSOR_VCC, 0);
    adc_oneshot_del_unit(adc_handle); // Libera o ADC2 antes do Wi-Fi iniciar
    
    // Estimar o valor do tanque/reservatório

    ESP_LOGI(TAG, "Resultado sensor: %d",media);

    if (media <= 0) {
        return 0;
    }

    // Valores reais: ~69 (cheio) e ~80 (vazio), com margem de 2 unidades nas pontas
    const int CAL_CHEIO = 35;
    const int CAL_VAZIO = 80;

    // Trava nos extremos: leitura baixa = cheio (100%), leitura alta = vazio (0%)
    if (media <= CAL_CHEIO) {
        return 100;
    }
    if (media >= CAL_VAZIO) {
        return 0;
    }

    // Interpola proporcionalmente de 100% (71) ate 0% (78)
    return ((CAL_VAZIO - media) * 100) / (CAL_VAZIO - CAL_CHEIO);
    
}

bool dispositivo_ja_configurado(void){
    nvs_handle_t nvs_handle;
    uint8_t configurado = 0;

    if (nvs_open("storage", NVS_READONLY, &nvs_handle) != ESP_OK) {
        return false;
    }

    esp_err_t err = nvs_get_u8(nvs_handle, "configurado", &configurado);
    nvs_close(nvs_handle);

    return (err == ESP_OK && configurado == 1);
}

void carregar_dados_nvs(dados_aquafeed_t *dados){
    if (dados == NULL) {
        return;
    }
    memset(dados, 0, sizeof(dados_aquafeed_t));

    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open("storage", NVS_READONLY, &nvs_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Erro ao abrir NVS para leitura: %s", esp_err_to_name(err));
        return;
    }

    // O tamanho precisa ser reatribuido antes de cada chamada de nvs_get_str
    size_t tam = sizeof(dados->ssid);
    nvs_get_str(nvs_handle, "ssid", dados->ssid, &tam);

    tam = sizeof(dados->senha);
    nvs_get_str(nvs_handle, "senha", dados->senha, &tam);

    tam = sizeof(dados->bot_token);
    nvs_get_str(nvs_handle, "bot_token", dados->bot_token, &tam);

    tam = sizeof(dados->chat_id);
    nvs_get_str(nvs_handle, "chat_id", dados->chat_id, &tam);

    if (nvs_get_i32(nvs_handle, "intervalo", &dados->intervalo) != ESP_OK) {
        dados->intervalo = 480; // Valor de seguranca caso falhe
    }

    if (nvs_get_i32(nvs_handle, "porcao", &dados->porcao) != ESP_OK) {
        dados->porcao = 1; // Valor de seguranca caso falhe
    }

    nvs_close(nvs_handle);

    return;
}

void obter_data_hora_automatica(int32_t intervalo_horas, char *hora, char *data, char *proxima) {
    setenv("TZ", "<-03>3", 1);
    tzset();

    time_t agora = 0;
    struct tm info_tempo = {0};
    time(&agora);
    localtime_r(&agora, &info_tempo);

    // Sincroniza pela internet apenas se o relogio ainda nao estiver atualizado
    if (info_tempo.tm_year < (2026 - 1900)) {
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("a.st1.ntp.br");
        esp_netif_sntp_init(&config);
        esp_netif_sntp_sync_wait(pdMS_TO_TICKS(8000));
        esp_netif_sntp_deinit();

        time(&agora);
        localtime_r(&agora, &info_tempo);
    }

    // Fallback caso esteja sem acesso a internet
    if (info_tempo.tm_year < (2026 - 1900)) {
        strcpy(hora, "00:00");
        strcpy(data, "01/01");
        strcpy(proxima, "00:00");
        return;
    }

    strftime(hora, 6, "%H:%M", &info_tempo);
    strftime(data, 6, "%d/%m", &info_tempo);

    // Soma o intervalo em horas (3600 em horas e 60 para minutos)
    time_t futuro = agora + (intervalo_horas * 60);
    struct tm info_futuro = {0};
    localtime_r(&futuro, &info_futuro);
    strftime(proxima, 6, "%H:%M", &info_futuro);
}
