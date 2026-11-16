#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

void init_radio(void);
bool conectar_wifi_sta(const char *ssid, const char *senha);
void desligar_wifi_sta(void);
bool enviar_mensagem_telegram(const char *bot_token, const char *chat_id, const char *mensagem);


#endif // WIFI_MANAGER_H

