#AquaFeed 🐟🤖

An intelligent embedded system for automated aquarium feeding and reservoir monitoring.

![Esboço físico do AquaFeed](images/esboco.png)

##📌 Sobre o Projeto

Enquanto os alimentadores automáticos comerciais operam de forma "cega" (apenas despejando a ração), o AquaFeed usa conectividade Wi-Fi para informar sobre os animaizinhos. Ele não apenas dosam a ração em horários programados, mas também analisa imagens da água para evitar a superalimentação.

##🔑 Modo de uso

* Ao ligar o dispositivo ele gera uma rede de wifi, ao conectar no seu celular uma tela de configuração será aberta, digite as informações e clique em salvar.

* Recarregue o tanque com ração e o AquaFeed irá despejá-la no intervalo configurado.

##🚀 Funcionalidades Principais

Configuração Inicial: O ESP32 cria a sua própria rede Wi-Fi (AquaFeed_Config) para que o usuário configure o equipamento diretamente pelo celular.

Dosagem Automática e Manual: Acionamento eletromecânico preciso via motor para liberar porções calibradas de ração seca.

Monitoramento de Nível: Aferição do volume restante no reservatório através de sensor óptico com indicação de níveis aproximados (100%, 75%, 50%, 25%).

Visão Computacional na Borda (Edge AI): Captura de imagens e processamento local via modelo TinyML para detecção de ração não consumida. (Desejável que tenha, função mais audaciosa)

Zero Custo de Nuvem: Como todo o processamento de imagem e inferência ocorre diretamente no ESP32 e utiliza a rede Wi-Fi residencial, a arquitetura elimina a necessidade de servidores em nuvem ou mensalidades.

##🛠️ Arquitetura de Hardware

O projeto utiliza um microcontrolador da família ESP32 integrado aos seguintes periféricos:

ESP32 Core: Orquestra a temporização, tarefas FreeRTOS, servidor web e comunicação.

Sensor Óptico (TCRT5000): Mede o nível de ração no reservatório.

Servo Motor / Motor: Mecanismo dosador rotativo.

Módulo de Câmera: Captura fotos da superfície da água durante/após a alimentação.

##⚙️  Como Compilar e Executar

! Certifique-se de ter o ambiente de desenvolvimento ESP-IDF instalado e configurado no seu terminal.

Com isso siga os seguintes comandos:

`git clone https://github.com/seu-usuario/aquafeed.git`

`cd aquafeed/projeto`

`idf.py build`

`idf.py flash monitor`
