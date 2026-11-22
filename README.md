# AquaFeed 🐟🤖

Sistema embarcado inteligente para alimentação automatizada de aquários e monitoramento do reservatório de ração.

An intelligent embedded system for automated aquarium feeding and reservoir monitoring.

![Esboço físico do AquaFeed](images/esboco.png)

---

## 📌 Sobre o Projeto

Enquanto os alimentadores automáticos comerciais operam de forma "cega" (apenas despejando a ração), o AquaFeed usa conectividade Wi-Fi para informar sobre os animaizinhos. Ele não apenas dosam a ração em horários programados, mas também analisa imagens da água para evitar a superalimentação.

---

## 🔑 Modo de uso

1. **Primeira configuração:** Ao energizar o dispositivo, conecte-se pelo celular à rede Wi-Fi **`AquaFeed_Config`**.
2. **Parâmetros:** Na tela de configuração que abrirá automaticamente, informe o nome e a senha da sua rede Wi-Fi, o token/chat do Telegram, o intervalo entre alimentações e o tamanho da porção.
3. **Operação:** Salve as configurações e abasteça o reservatório com ração. O AquaFeed entrará em modo de baixo consumo e realizará as dosagens nos horários programados.

---

## 🚀 Funcionalidades Principais

* **Configuração Inicial**: O ESP32 cria a sua própria rede Wi-Fi (AquaFeed_Config) para que o usuário configure o equipamento diretamente pelo celular.
* **Dosagem Automática e Manual**: Acionamento eletromecânico preciso via motor para liberar porções calibradas de ração seca.
* **Monitoramento de Nível**: Aferição do volume restante no reservatório através de sensor óptico com indicação de níveis aproximados (100%, 75%, 50%, 25%).
* **Visão Computacional na Borda (Edge AI)**: Captura de imagens e processamento local via modelo TinyML para detecção de ração não consumida. (Desejável que tenha, função mais audaciosa)
* **Zero Custo de Nuvem**: Como todo o processamento de imagem e inferência ocorre diretamente no ESP32 e utiliza a rede Wi-Fi residencial, a arquitetura elimina a necessidade de servidores em nuvem ou mensalidades.

---

## 🛠️ Arquitetura de Hardware

O projeto utiliza um microcontrolador da família ESP32 integrado aos seguintes periféricos:

* **ESP32 Core**: Orquestra a temporização, tarefas FreeRTOS, servidor web e comunicação.
* **Sensor Óptico (TCRT5000)**: Mede o nível de ração no reservatório.
* **Servo Motor / Motor**: Mecanismo dosador rotativo.
* **Módulo de Câmera**: Captura fotos da superfície da água durante/após a alimentação.

---

## ⚙️  Como Compilar e Executar

> **Nota:** Certifique-se de ter o ambiente de desenvolvimento **ESP-IDF (v6.1+)** instalado e exportado no seu terminal.

```bash
git clone [https://github.com/seu-usuario/aquafeed.git](https://github.com/seu-usuario/aquafeed.git)
cd aquafeed/project
idf.py build
idf.py flash monitor
