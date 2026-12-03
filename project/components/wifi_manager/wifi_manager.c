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
#include "esp_camera.h"
#include "esp_heap_caps.h"

#include "wifi_manager.h"

static const char *TAG = "WIFI_MANAGER";

#define MAX_TENTATIVAS_RECONEXAO 5

#define BOUNDARY "ESP32CamAquaFeedBoundary12345"



// Bits de controle do EventGroup
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static EventGroupHandle_t s_wifi_event_group;
static esp_netif_t *sta_netif = NULL;
static int s_retry_num = 0;
static bool radio_inicializado = false;
static bool sta_inicializado = false;

typedef struct {
    char buf[512];
    int len;
} tg_resp_t;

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

static esp_err_t tg_photo_event_handler(esp_http_client_event_t *evt) {
    tg_resp_t *resp = (tg_resp_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && resp && evt->data_len > 0) {
        int espaco = (int)sizeof(resp->buf) - 1 - resp->len;
        if (espaco > 0) {
            int copiar = evt->data_len < espaco ? evt->data_len : espaco;
            memcpy(resp->buf + resp->len, evt->data, copiar);
            resp->len += copiar;
            resp->buf[resp->len] = '\0';
        }
    }
    return ESP_OK;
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

// Envia mensagens para o telegram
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

bool enviar_foto_telegram(const char *bot_token, const char *chat_id,
                          const char *legenda, camera_fb_t *fb) {
    if (!fb || !fb->buf || fb->len < 4 || !bot_token || !chat_id) {
        ESP_LOGE(TAG, "Parametros ou frame buffer invalidos");
        return false;
    }

    // Valida inicio JPEG (SOI: FF D8)
    if (fb->buf[0] != 0xFF || fb->buf[1] != 0xD8) {
        ESP_LOGE(TAG, "Cabecalho JPEG invalido! Inicio=%02X%02X", fb->buf[0], fb->buf[1]);
        return false;
    }

    // Procura o marcador real de fim (EOI: FF D9) ignorando padding 0x00 final
    size_t jpeg_len_real = 0;
    size_t limite_busca = (fb->len > 64) ? (fb->len - 64) : 2;
    for (size_t i = fb->len - 1; i >= limite_busca; i--) {
        if (fb->buf[i - 1] == 0xFF && fb->buf[i] == 0xD9) {
            jpeg_len_real = i + 1;
            break;
        }
    }

    if (jpeg_len_real == 0) {
        ESP_LOGE(TAG, "Marcador FF D9 ausente (frame truncado). Fim=%02X%02X",
                 fb->buf[fb->len - 2], fb->buf[fb->len - 1]);
        return false;
    }

    ESP_LOGI(TAG, "JPEG valido: tamanho buffer=%zu | tamanho real=%zu", fb->len, jpeg_len_real);

    // Limpa espacos, tabs e quebras de linha do token e chat_id
    char token_limpo[96] = {0};
    char chat_limpo[32] = {0};
    strncpy(token_limpo, bot_token, sizeof(token_limpo) - 1);
    strncpy(chat_limpo, chat_id, sizeof(chat_limpo) - 1);
    token_limpo[strcspn(token_limpo, "\r\n\t ")] = '\0';
    chat_limpo[strcspn(chat_limpo, "\r\n\t ")] = '\0';

    char url[180];
    snprintf(url, sizeof(url), "https://api.telegram.org/bot%s/sendPhoto", token_limpo);

    // Monta cabecalho e rodape multipart
    char header_parte1[512];
    int header_len = snprintf(
        header_parte1, sizeof(header_parte1),
        "--" BOUNDARY "\r\n"
        "Content-Disposition: form-data; name=\"chat_id\"\r\n\r\n"
        "%s\r\n"
        "--" BOUNDARY "\r\n"
        "Content-Disposition: form-data; name=\"caption\"\r\n\r\n"
        "%s\r\n"
        "--" BOUNDARY "\r\n"
        "Content-Disposition: form-data; name=\"photo\"; filename=\"aquafeed.jpg\"\r\n"
        "Content-Type: image/jpeg\r\n\r\n",
        chat_limpo, (legenda && legenda[0] != '\0') ? legenda : "\xF0\x9F\x90\xA0 \xE2\x9C\x85"
    );

    const char *footer_parte3 = "\r\n--" BOUNDARY "--\r\n";
    int footer_len = strlen(footer_parte3);
    size_t total_len = header_len + fb->len + footer_len;

    // 4. Aloca o pacote completo na PSRAM (4 MB disponiveis)
    uint8_t *payload = heap_caps_malloc(total_len, MALLOC_CAP_SPIRAM);
    if (!payload) {
        ESP_LOGE(TAG, "Falha ao alocar %zu bytes na PSRAM", total_len);
        return false;
    }

    memcpy(payload, header_parte1, header_len);
    memcpy(payload + header_len, fb->buf, fb->len);
    memcpy(payload + header_len + fb->len, footer_parte3, footer_len);

    tg_resp_t resp = {0};
    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = tg_photo_event_handler,
        .user_data = &resp,
        .timeout_ms = 20000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        free(payload);
        return false;
    }

    char content_type[72];
    snprintf(content_type, sizeof(content_type), "multipart/form-data; boundary=%s", BOUNDARY);
    esp_http_client_set_header(client, "Content-Type", content_type);
    esp_http_client_set_post_field(client, (const char *)payload, total_len);

    esp_err_t err = esp_http_client_perform(client);
    int status_code = esp_http_client_get_status_code(client);

    ESP_LOGI(TAG, "sendPhoto -> err=%s | HTTP Status=%d | Resp=%s",
             esp_err_to_name(err), status_code, resp.len > 0 ? resp.buf : "(vazia)");

    esp_http_client_cleanup(client);
    free(payload);

    return (err == ESP_OK && status_code == 200);
}

// Envia os dados de telemetria em JSON para /api/device/dados
bool enviar_dados_site(const char *servidor_url, const char *email, const char *password,
                       const char *horario, const char *data, int nivel,
                       const char *aviso, const char *proxima_alimentacao) {
    if (!servidor_url || !email || !password || !horario || !data || !proxima_alimentacao) {
        ESP_LOGE(TAG, "Parametros invalidos para enviar_dados_site");
        return false;
    }

    char url[256];
    char payload[512];

    snprintf(url, sizeof(url), "%s/api/device/dados", servidor_url);

    snprintf(payload, sizeof(payload),
             "{\"email\":\"%s\",\"password\":\"%s\",\"horario\":\"%s\","
             "\"data\":\"%s\",\"nivel\":%d,\"aviso\":\"%s\",\"proxima_alimentacao\":\"%s\"}",
             email,
             password,
             horario,
             data,
             nivel,
             (aviso != NULL) ? aviso : "",
             proxima_alimentacao);

    tg_resp_t resp = {0};
    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .event_handler = tg_photo_event_handler,
        .user_data = &resp,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Falha ao inicializar cliente HTTP para o site");
        return false;
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, payload, strlen(payload));

    esp_err_t err = esp_http_client_perform(client);
    int status_code = esp_http_client_get_status_code(client);

    ESP_LOGI(TAG, "Site /dados -> err=%s | HTTP Status=%d | Resp=%s",
             esp_err_to_name(err), status_code, resp.len > 0 ? resp.buf : "(vazia)");

    esp_http_client_cleanup(client);
    return (err == ESP_OK && (status_code == 200 || status_code == 201));
}

// Envia uma foto individual (indice 1, 2 ou 3) para /api/device/fotos
bool enviar_foto_site(const char *servidor_url, const char *email, const char *password,
                      int indice, camera_fb_t *fb) {
    if (!servidor_url || !email || !password || !fb || !fb->buf || fb->len < 4) {
        ESP_LOGE(TAG, "Parametros ou frame buffer invalidos para enviar_foto_site");
        return false;
    }

    // Valida inicio JPEG (SOI: FF D8)
    if (fb->buf[0] != 0xFF || fb->buf[1] != 0xD8) {
        ESP_LOGE(TAG, "Cabecalho JPEG invalido! Inicio=%02X%02X", fb->buf[0], fb->buf[1]);
        return false;
    }

    // Procura o marcador real de fim (EOI: FF D9) ignorando padding 0x00 final
    size_t jpeg_len_real = 0;
    size_t limite_busca = (fb->len > 64) ? (fb->len - 64) : 2;
    for (size_t i = fb->len - 1; i >= limite_busca; i--) {
        if (fb->buf[i - 1] == 0xFF && fb->buf[i] == 0xD9) {
            jpeg_len_real = i + 1;
            break;
        }
    }

    if (jpeg_len_real == 0) {
        ESP_LOGE(TAG, "Marcador FF D9 ausente (frame truncado). Fim=%02X%02X",
                 fb->buf[fb->len - 2], fb->buf[fb->len - 1]);
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "%s/api/device/fotos", servidor_url);

    // Monta o cabecalho multipart com os campos "indice" e "foto"
    char header_parte1[512];
    int header_len = snprintf(
        header_parte1, sizeof(header_parte1),
        "--" BOUNDARY "\r\n"
        "Content-Disposition: form-data; name=\"indice\"\r\n\r\n"
        "%d\r\n"
        "--" BOUNDARY "\r\n"
        "Content-Disposition: form-data; name=\"foto\"; filename=\"peixe%d.jpg\"\r\n"
        "Content-Type: image/jpeg\r\n\r\n",
        indice, indice
    );

    const char *footer_parte3 = "\r\n--" BOUNDARY "--\r\n";
    int footer_len = strlen(footer_parte3);
    size_t total_len = header_len + jpeg_len_real + footer_len;

    // Aloca o pacote completo na PSRAM
    uint8_t *payload = heap_caps_malloc(total_len, MALLOC_CAP_SPIRAM);
    if (!payload) {
        ESP_LOGE(TAG, "Falha ao alocar %zu bytes na PSRAM para foto %d", total_len, indice);
        return false;
    }

    memcpy(payload, header_parte1, header_len);
    memcpy(payload + header_len, fb->buf, jpeg_len_real);
    memcpy(payload + header_len + jpeg_len_real, footer_parte3, footer_len);

    tg_resp_t resp = {0};
    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .event_handler = tg_photo_event_handler,
        .user_data = &resp,
        .timeout_ms = 20000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        free(payload);
        return false;
    }

    char content_type[72];
    snprintf(content_type, sizeof(content_type), "multipart/form-data; boundary=%s", BOUNDARY);

    // Credenciais nos headers X-Email e X-Password conforme especificado para ESP32
    esp_http_client_set_header(client, "Content-Type", content_type);
    esp_http_client_set_header(client, "X-Email", email);
    esp_http_client_set_header(client, "X-Password", password);
    esp_http_client_set_post_field(client, (const char *)payload, total_len);

    esp_err_t err = esp_http_client_perform(client);
    int status_code = esp_http_client_get_status_code(client);

    ESP_LOGI(TAG, "Site /fotos (indice=%d) -> err=%s | HTTP Status=%d | Resp=%s",
             indice, esp_err_to_name(err), status_code, resp.len > 0 ? resp.buf : "(vazia)");

    esp_http_client_cleanup(client);
    free(payload);

    return (err == ESP_OK && (status_code == 200 || status_code == 201));
}
