#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include <string.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"

#include "wifi_manager.h"

static const char *TAG = "WIFI_MANAGER";

#define MAX_TENTATIVAS_RECONEXAO 5

// Bits de controle do EventGroup
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static EventGroupHandle_t s_wifi_event_group;
static esp_netif_t *sta_netif = NULL;
static int s_retry_num = 0;
static bool radio_inicializado = false;
static bool sta_inicializado = false;

// Tratador de eventos assíncronos do Wi-Fi e do IP
static void event_handler(void *arg, esp_event_base_t event_base,
                          int32_t event_id, void *event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        // Rádio STA ligado, inicia tentativa de associação ao roteador
        esp_wifi_connect();
    } 
    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        // Caiu ou falhou ao conectar, tenta novamente até o limite
        if (s_retry_num < MAX_TENTATIVAS_RECONEXAO) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGW(TAG, "Tentando reconectar ao roteador (%d/%d)...", s_retry_num, MAX_TENTATIVAS_RECONEXAO);
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    } 
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        // Roteador entregou um IP válido
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Conectado! IP obtido: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

void init_radio(void){    
    // Inicializa pilha TCP/IP e loop de eventos / seguro chamar mesmo se já existir
    if(radio_inicializado) return;
    
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(err);
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(err);
    }
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(err);
    }
    radio_inicializado = true;
    return;
}

// Conectar ao wifi
bool conectar_wifi_sta(const char *ssid, const char *senha) {
    s_retry_num = 0;

    if (!sta_inicializado) {
        s_wifi_event_group = xEventGroupCreate();
        
        // Inicializa o hardware de wifi
        init_radio();

        sta_netif = esp_netif_create_default_wifi_sta();
        // Registra os callbacks para eventos de Wi-Fi e de obtenção de IP
        ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                            ESP_EVENT_ANY_ID,
                                                            &event_handler,
                                                            NULL,
                                                            NULL));
        ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                            IP_EVENT_STA_GOT_IP,
                                                            &event_handler,
                                                            NULL,
                                                            NULL));
        sta_inicializado = true;
    } else {
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    }

    // Configura SSID e Senha lidos da NVS
    wifi_config_t wifi_config = {0};
    strncpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, senha, sizeof(wifi_config.sta.password) - 1);

    // Aceita redes abertas se a senha estiver vazia, ou WPA2 se houver senha
    wifi_config.sta.threshold.authmode = (strlen(senha) == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Conectando à rede '%s'...", ssid);

    // Bloqueia esta task até conectar (WIFI_CONNECTED_BIT) ou estourar tentativas (WIFI_FAIL_BIT)
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                                           WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                           pdFALSE,
                                           pdFALSE,
                                           pdMS_TO_TICKS(15000)); // Timeout máximo de 15s

    if (bits & WIFI_CONNECTED_BIT) {
        return true;
    }

    ESP_LOGE(TAG, "Falha ao conectar no Wi-Fi '%s'.", ssid);
    return false;
}

// Desliga o wifi
void desligar_wifi_sta(void) {
    // Evita que o evento WIFI_EVENT_STA_DISCONNECTED tente reconectar durante o desligamento
    s_retry_num = MAX_TENTATIVAS_RECONEXAO;

    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_stop();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Rádio Wi-Fi desligado. Pronto para Light Sleep.");
    }
}

bool enviar_mensagem_telegram(const char *bot_token, const char *chat_id, const char *mensagem) {
    char url[256];
    char payload[512];

    // Monta a URL oficial da API de bots do telegram
    snprintf(url, sizeof(url), "https://api.telegram.org/bot%s/sendMessage", bot_token);

    // Monta o corpo JSON / Não usar aspas duplass
    snprintf(payload, sizeof(payload), "{\"chat_id\":\"%s\",\"text\":\"%s\"}", chat_id, mensagem);

    // Configura o cliente HTTPS usando o bundle de certificados padrão do ESP-IDF
    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000, // Timeout de 10 segundos
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Falha ao inicializar cliente HTTP");
        return false;
    }

    // Define o cabeçalho JSON e anexa o payload
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, payload, strlen(payload));

    // Executa a requisição síncrona
    esp_err_t err = esp_http_client_perform(client);
    bool sucesso = false;

    if (err == ESP_OK) {
        int status_code = esp_http_client_get_status_code(client);
        ESP_LOGI(TAG, "Resposta Telegram HTTP Status = %d", status_code);
        if (status_code == 200) {
            sucesso = true;
        }
    } else {
        ESP_LOGE(TAG, "Erro na requisição HTTPS: %s", esp_err_to_name(err));
    }

    // Libera os sockets e buffers TLS 
    esp_http_client_cleanup(client);
    return sucesso;
}
