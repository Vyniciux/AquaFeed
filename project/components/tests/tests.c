#include <stdio.h>
#include <stdbool.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"

static const char *TAG = "TESTS";

// Struct para agrupar todas as configurações lidas em memória
typedef struct {

} aquafeed_cfg_t;

void test_memory() {

    nvs_handle_t handle;

    // Abre o namespace "storage" em modo apenas leitura
    esp_err_t err = nvs_open("storage", NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Nenhum dado encontrado na NVS (Erro: %s)", esp_err_to_name(err));
        return;
    }
    
    // Onde os dados serão guardados
    char ssid[32];
    char senha[64];
    char email[64];
    char senha_conta[64];
    int32_t intervalo;
    int32_t porcao;

    // Tem que ter o tamanho dos itens
    size_t len_ssid = sizeof(ssid);
    size_t len_senha = sizeof(senha);
    size_t len_email = sizeof(email);
    size_t len_senha_conta = sizeof(senha_conta);
    
    // Lê cada chave individualmente
    esp_err_t res = ESP_OK;
    res |= nvs_get_str(handle, "ssid", ssid, &len_ssid);
    res |= nvs_get_str(handle, "senha", senha, &len_senha);
    res |= nvs_get_str(handle, "email", email, &len_email);
    res |= nvs_get_str(handle, "senha_conta", senha_conta, &len_senha_conta);
    res |= nvs_get_i32(handle, "intervalo", &intervalo);
    res |= nvs_get_i32(handle, "porcao", &porcao);

    nvs_close(handle);

    if (res != ESP_OK) {
        ESP_LOGW(TAG, "Configuração incompleta ou ausente na NVS.");
        return;
    }

    ESP_LOGI(TAG, "Dados carregados -> SSID: %s | Senha: %s | Intervalo: %ldh | Porção: %ld | email: %s | senha_conta: %s",
             ssid, senha, intervalo, porcao, email, senha_conta);
    return;
}

void test_wifi(){}
