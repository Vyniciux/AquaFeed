#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#ifdef __cplusplus
extern "C" {
#endif

// Inicia o AP (Access Point) e o Servidor Web para receber a configuração via celular
void start_wifi_ap_and_server(void);
void stop_wifi_ap_and_server(void);

#ifdef __cplusplus
}
#endif

#endif // WEB_SERVER_H
