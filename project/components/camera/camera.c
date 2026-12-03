#include <stdio.h>
#include "esp_log.h"
#include "esp_camera.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "camera.h"

static const char *TAG = "CAMERA";

// Pinagem padrão da placa AI-Thinker ESP32-CAM
#define CAM_PIN_PWDN    32
#define CAM_PIN_RESET   -1 // Reset por software
#define CAM_PIN_XCLK     0
#define CAM_PIN_SIOD    26
#define CAM_PIN_SIOC    27

#define CAM_PIN_D7      35
#define CAM_PIN_D6      34
#define CAM_PIN_D5      39
#define CAM_PIN_D4      36
#define CAM_PIN_D3      21
#define CAM_PIN_D2      19
#define CAM_PIN_D1      18
#define CAM_PIN_D0       5
#define CAM_PIN_VSYNC   25
#define CAM_PIN_HREF    23
#define CAM_PIN_PCLK    22

extern volatile bool camera_inicializada; // Acessa a flag definida na main

esp_err_t inicializar_camera(void) {
    camera_config_t config = {
        .pin_pwdn = CAM_PIN_PWDN,
        .pin_reset = CAM_PIN_RESET,
        .pin_xclk = CAM_PIN_XCLK,
        .pin_sccb_sda = CAM_PIN_SIOD,
        .pin_sccb_scl = CAM_PIN_SIOC,

        .pin_d7 = CAM_PIN_D7,
        .pin_d6 = CAM_PIN_D6,
        .pin_d5 = CAM_PIN_D5,
        .pin_d4 = CAM_PIN_D4,
        .pin_d3 = CAM_PIN_D3,
        .pin_d2 = CAM_PIN_D2,
        .pin_d1 = CAM_PIN_D1,
        .pin_d0 = CAM_PIN_D0,
        .pin_vsync = CAM_PIN_VSYNC,
        .pin_href = CAM_PIN_HREF,
        .pin_pclk = CAM_PIN_PCLK,

        .xclk_freq_hz = 10000000, // 10 MHz
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,

        .pixel_format = PIXFORMAT_JPEG, // Saída já comprimida em JPEG
        .frame_size = FRAMESIZE_VGA,    // 640x480 (bom equilíbrio para Telegram/ML)
        .jpeg_quality = 15,             // 0-63 (menor número = maior qualidade)
        .fb_count = 2,                  // 1 framebuffers usando a PSRAM
        .fb_location = CAMERA_FB_IN_PSRAM,
        .grab_mode = CAMERA_GRAB_LATEST
    };

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Falha ao inicializar camera: 0x%x", err);
        return err;
    }
    
    ESP_LOGI(TAG, "Camera inicializada com sucesso!");
    camera_inicializada = true;
    
    return ESP_OK;
}

bool validar_jpeg(const camera_fb_t *fb) {
    if (!fb || !fb->buf || fb->len < 4) {
        return false;
    }

    // Verifica marcador de inicio JPEG (SOI: FF D8)
    if (fb->buf[0] != 0xFF || fb->buf[1] != 0xD8) {
        return false;
    }

    // Procura marcador de fim JPEG (EOI: FF D9) nos ultimos 64 bytes (ignora padding 0x00)
    size_t limite = (fb->len > 64) ? (fb->len - 64) : 2;
    for (size_t i = fb->len - 1; i >= limite; i--) {
        if (fb->buf[i - 1] == 0xFF && fb->buf[i] == 0xD9) {
            return true;
        }
    }

    return false;
}

void capturar_imagem(camera_fb_t **imagem) {
    if (imagem == NULL) {
        return;
    }
    *imagem = NULL;

    // Descarta 1 frame antigo da fila DMA e aguarda estabilizacao de exposicao (AEC/AGC)
    camera_fb_t *fb_descarte = esp_camera_fb_get();
    if (fb_descarte != NULL) {
        esp_camera_fb_return(fb_descarte);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // Tenta capturar um frame JPEG integro 
    for (int tentativa = 1; tentativa <= 3; tentativa++) {
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb == NULL) {
            ESP_LOGW(TAG, "Tentativa %d: falha ao obter frame", tentativa);
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (validar_jpeg(fb)) {
            ESP_LOGI(TAG, "Foto capturada! Resolucao: %zux%zu | Tamanho buffer: %zu bytes",
                     fb->width, fb->height, fb->len);
            *imagem = fb; // Transfere a posse do buffer para quem chamou a funcao
            return;
        }

        // Frame truncado/corrompido: devolve o buffer imediatamente antes de tentar de novo
        ESP_LOGW(TAG, "Tentativa %d: JPEG incompleto (Inicio=%02X%02X Fim=%02X%02X)",
                 tentativa, fb->buf[0], fb->buf[1], fb->buf[fb->len - 2], fb->buf[fb->len - 1]);
        esp_camera_fb_return(fb);
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    ESP_LOGE(TAG, "Nao foi possivel capturar um JPEG valido apos 3 tentativas");
    return;
}

