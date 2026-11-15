#include <string.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "nvs_flash.h"
#include "nvs.h"

#include "web_server.h"
#include "dns_server.h"

static const char *TAG = "WEB_SERVER";

extern volatile bool configuracao_concluida; // Acessa a flag definida na main

const char* html_page = // Página HTML de configuração 
    "<!DOCTYPE html><html>"
    "<head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\" charset=\"UTF-8\">"
    "<title>AquaFeed Setup</title></head>"
    "<body style=\"font-family: Arial; text-align: center; margin-top: 30px; background-color: #f4f4f9;\">"
    "<div style=\"max-width: 400px; margin: auto; background: white; padding: 20px; border-radius: 8px; box-shadow: 0px 0px 10px rgba(0,0,0,0.1);\">"
    "<h2>Configuração AquaFeed</h2>"
    "<form action=\"/salvar\" method=\"POST\">"
    "<div style=\"margin-bottom: 12px; text-align: left;\">"
      "<label><b>Nome do Wi-Fi (SSID):</b></label><br>"
      "<input type=\"text\" name=\"ssid\" style=\"width: 100%; padding: 8px; box-sizing: border-box;\" required>"
    "</div>"
    "<div style=\"margin-bottom: 12px; text-align: left;\">"
      "<label><b>Senha do Wi-Fi:</b></label><br>"
      "<input type=\"password\" name=\"senha\" style=\"width: 100%; padding: 8px; box-sizing: border-box;\">"
    "</div>"
    "<div style=\"margin-bottom: 12px; text-align: left;\">"
      "<label><b>Link de Comunicação:</b></label><br>"
      "<input type=\"text\" name=\"link\" style=\"width: 100%; padding: 8px; box-sizing: border-box;\" required>"
    "</div>"
    "<div style=\"margin-bottom: 12px; text-align: left;\">"
      "<label><b>Intervalo entre alimentações (horas):</b></label><br>"
      "<input type=\"number\" name=\"intervalo\" min=\"1\" style=\"width: 100%; padding: 8px; box-sizing: border-box;\" required>"
    "</div>"
    "<div style=\"margin-bottom: 20px; text-align: left;\">"
      "<label><b>Porcao de ração (1 a 3):</b></label><br>"
      "<input type=\"number\" name=\"porcao\" min=\"1\" max=\"3\" style=\"width: 100%; padding: 8px; box-sizing: border-box;\" required>"
    "</div>"
    "<input type=\"submit\" value=\"Salvar\" style=\"background-color: #28a745; color: white; border: none; padding: 12px 20px; width: 100%; border-radius: 4px; cursor: pointer; font-size: 16px;\">"
    "</form></div></body></html>";

esp_err_t root_get_handler(httpd_req_t *req) {
    httpd_resp_send(req, html_page, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

esp_err_t salvar_post_handler(httpd_req_t *req) {
    char buf[400];
    int ret, remaining = req->content_len;

    int to_read = (remaining < sizeof(buf)) ? remaining : sizeof(buf);

    if ((ret = httpd_req_recv(req, buf, to_read)) <= 0) {
        return ESP_FAIL;
    }
    buf[ret] = '\0';
    
    char ssid[32] = {0};
    char senha[64] = {0};
    char intervalo_str[10] = {0};
    char porcao_str[10] = {0};
    char link[100] = {0};

    if (httpd_query_key_value(buf, "ssid", ssid, sizeof(ssid)) == ESP_OK &&
        httpd_query_key_value(buf, "intervalo", intervalo_str, sizeof(intervalo_str)) == ESP_OK &&
        httpd_query_key_value(buf, "porcao", porcao_str, sizeof(porcao_str)) == ESP_OK) {

        httpd_query_key_value(buf, "senha", senha, sizeof(senha));
        httpd_query_key_value(buf, "link", link, sizeof(link));

        ESP_LOGI(TAG, "Parâmetros Recebidos:");
        ESP_LOGI(TAG, "SSID: %s | Intervalo: %sh | Porcao: %s", ssid, intervalo_str, porcao_str);
        ESP_LOGI(TAG, "Senha: %s | link: %s", senha, link);

        // Guardar na memória não volátil
        nvs_handle_t nvs_handle;
        if (nvs_open("storage", NVS_READWRITE, &nvs_handle) == ESP_OK) {
            nvs_set_str(nvs_handle, "ssid", ssid);
            nvs_set_str(nvs_handle, "senha", senha);
            nvs_set_str(nvs_handle, "link", link);
            nvs_set_i32(nvs_handle, "intervalo", atoi(intervalo_str));
            nvs_set_i32(nvs_handle, "porcao", atoi(porcao_str));
            nvs_commit(nvs_handle);
            nvs_close(nvs_handle);
            ESP_LOGI(TAG, "Dados gravados na NVS com sucesso.");
        }

        const char* resp = "Configuracoes salvas! O AquaFeed inciara seu ciclo.";
        httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
        
        // Libera a máquina de estados na main.c
        configuracao_concluida = true;
    } else {
        httpd_resp_send_500(req);
    }
    return ESP_OK;
}

// Handler que captura /generate_204 (Android), /hotspot-detect.html (iOS),
// isso faz com que o esp32 devolva a página de configuração
esp_err_t http_404_error_handler(httpd_req_t *req, httpd_err_code_t err) {
    httpd_resp_set_status(req, "302 Temporary Redirect");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, "Redirecionando para configuracao do AquaFeed...", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

httpd_uri_t uri_get = { .uri = "/", .method = HTTP_GET, .handler = root_get_handler, .user_ctx = NULL };
httpd_uri_t uri_post = { .uri = "/salvar", .method = HTTP_POST, .handler = salvar_post_handler, .user_ctx = NULL };

static httpd_handle_t server = NULL;

void start_wifi_ap_and_server(void) {
    // Inicializa o Wi-Fi em modo Access Point
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = "AquaFeed_Config",
            .ssid_len = strlen("AquaFeed_Config"),
            .channel = 1,
            .password = "",
            .max_connection = 2,
            .authmode = WIFI_AUTH_OPEN
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "Rede AquaFeed_Config criada.");

    // Inicia o servidor HTTP
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    
    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_register_uri_handler(server, &uri_get);
        httpd_register_uri_handler(server, &uri_post);

	// Registra o redirecionamento automático do Captive Portal
        httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, http_404_error_handler);
        
        // Inicia o servidor DNS na porta 53
        start_dns_server();
        
        ESP_LOGI(TAG, "Servidor Web iniciado para configuração.");
    }
}

void stop_wifi_ap_and_server(void){
    // Para o servidor DNS e encerra sua task
    stop_dns_server();

    // Para o servidor HTTP e libera os sockets
    if (server != NULL) {
        httpd_stop(server);
        server = NULL;
        ESP_LOGI(TAG, "Servidor HTTP encerrado.");
    }

    // Desliga o rádio Wi-Fi
    esp_err_t err = esp_wifi_stop();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Wi-Fi SoftAP desligado com sucesso.");
    } else {
        ESP_LOGE(TAG, "Erro ao desligar Wi-Fi: %s", esp_err_to_name(err));
    }
}
