#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include "esp_camera.h"

void init_radio(void);
bool conectar_wifi_sta(const char *ssid, const char *senha);
void desligar_wifi_sta(void);
bool enviar_mensagem_telegram(const char *bot_token, const char *chat_id, const char *mensagem);
bool enviar_foto_telegram(const char *bot_token, const char *chat_id,
                               const char *legenda, camera_fb_t *fb);
bool enviar_dados_site(const char *servidor_url, const char *email, const char *password,
                       const char *horario, const char *data, int nivel,
                       const char *aviso, const char *proxima_alimentacao);
bool enviar_foto_site(const char *servidor_url, const char *email, const char *password,
                      int indice, camera_fb_t *fb);

#endif // WIFI_MANAGER_H

