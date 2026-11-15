#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "dns_server.h"

static const char *TAG = "DNS_SERVER";

static TaskHandle_t dns_task_handle = NULL;
static int dns_sock = -1;

static void dns_server_task(void *pvParameters) {
    uint8_t rx_buffer[512];
    struct sockaddr_in dest_addr;
    dest_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(53);

    dns_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (dns_sock < 0) {
        ESP_LOGE(TAG, "Falha ao criar socket DNS");
        vTaskDelete(NULL);
        return;
    }

    if (bind(dns_sock, (struct sockaddr *)&dest_addr, sizeof(dest_addr)) < 0) {
        ESP_LOGE(TAG, "Falha ao fazer bind na porta 53");
        close(dns_sock);
        vTaskDelete(NULL);
        return;
    }

    // Obtém o IP atual da interface SoftAP (padrão 192.168.4.1)
    esp_netif_ip_info_t ip_info;
    esp_netif_t *ap_netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    esp_netif_get_ip_info(ap_netif, &ip_info);

    ESP_LOGI(TAG, "Servidor DNS (Captive Portal) rodando na porta 53...");

    while (1) {
        struct sockaddr_in source_addr;
        socklen_t socklen = sizeof(source_addr);
        int len = recvfrom(dns_sock, rx_buffer, sizeof(rx_buffer) - 16, 0,
                           (struct sockaddr *)&source_addr, &socklen);

        // Cabeçalho DNS mínimo tem 12 bytes
        if (len >= 12) {
            // Modifica o cabeçalho da requisição para transformá-la em resposta
            rx_buffer[2] |= 0x80; // Flag QR = 1 (Resposta)
            rx_buffer[3] = (rx_buffer[3] & 0xF0); // RCODE = 0 (Sem erro)
            rx_buffer[6] = rx_buffer[4]; // ANCOUNT = QDCOUNT (byte alto)
            rx_buffer[7] = rx_buffer[5]; // ANCOUNT = QDCOUNT (byte baixo)
            rx_buffer[8] = 0; rx_buffer[9] = 0;   // NSCOUNT = 0
            rx_buffer[10] = 0; rx_buffer[11] = 0; // ARCOUNT = 0

            // Anexa a resposta DNS (16 bytes) apontando para o IP do ESP32
            uint8_t answer[16] = {
                0xC0, 0x0C,             // Ponteiro para o nome do domínio na pergunta
                0x00, 0x01,             // Tipo A (Endereço IPv4)
                0x00, 0x01,             // Classe IN (Internet)
                0x00, 0x00, 0x00, 0x3C, // TTL = 60 segundos
                0x00, 0x04,             // Tamanho dos dados = 4 bytes
                0, 0, 0, 0              // Placeholder para os 4 bytes do IP
            };
            memcpy(&answer[12], &ip_info.ip.addr, 4);
            memcpy(&rx_buffer[len], answer, 16);

            sendto(dns_sock, rx_buffer, len + 16, 0,
                   (struct sockaddr *)&source_addr, socklen);
        }
    }
}

void start_dns_server(void) {
    if (dns_task_handle == NULL) {
        xTaskCreate(dns_server_task, "dns_server", 4096, NULL, 5, &dns_task_handle);
    }
}

void stop_dns_server(void) {
    if (dns_task_handle != NULL) {
        vTaskDelete(dns_task_handle);
        dns_task_handle = NULL;
    }
    if (dns_sock != -1) {
        close(dns_sock);
        dns_sock = -1;
    }
}
