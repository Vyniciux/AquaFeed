#ifndef CAMERA_H
#define CAMERA_H

esp_err_t inicializar_camera(void);
bool validar_jpeg(const camera_fb_t *fb);
void capturar_imagem(camera_fb_t **imagem);

#endif // CAMERA_H

