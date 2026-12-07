# Sistema IoT de Monitoramento Climático de Estufas

**ESP32 · ESP-IDF 6.0.2 · FreeRTOS · C · MQTT/TLS · AWS · Python · JavaScript**

Trabalho final da disciplina PSI3542 — Sistemas Embarcados para IoT, Escola Politécnica da USP (2026).

Prova de conceito de um sistema embarcado conectado à nuvem para monitoramento de temperatura e umidade relativa, alerta sonoro local, consulta de histórico e ajuste remoto dos limites climáticos. A operação local é mantida mesmo durante a perda da conectividade.

**Autores:** Enzo Gevartosky e Cauê Junji Tamagusku.

**[Acessar a interface web da demonstração](https://cajuntama.github.io/psi3542-estufa-iot/)** — a exibição de novas medições depende de o dispositivo estar conectado; comandos remotos exigem autorização.

## Resultados em destaque

| Verificação | Resultado registrado |
|---|---|
| Requisitos funcionais | R1–R4 demonstrados em bancada |
| Operação pelo smartphone | 9 de 9 critérios aprovados |
| Recuperação de conectividade | 10 de 10 critérios aprovados |
| Testes Python | 50 de 50 aprovados (API, ingestão e autorização) |
| Testes JavaScript | 4 grupos de verificações aprovados |
| Reprodução do firmware | Compilação limpa com ESP-IDF 6.0.2, dependências regeneradas e sem credenciais privadas |

Os resultados referem-se à PoC e aos ensaios de bancada, não à qualificação de um produto para uso agrícola.

## Objetivo e requisitos

Monitorar temperatura (T) e umidade relativa (UR) de uma estufa, indicar condições anormais localmente e permitir consulta e configuração remotas. A PoC não controla automaticamente o clima da estufa.

| Requisito | Implementação |
|---|---|
| R1 | Aquisição periódica de T e UR e apresentação das medidas e estado do alarme no LCD. |
| R2 | Buzzer acionado quando T ou UR sai dos limites; silenciamento local por SELECT sem interromper o monitoramento. |
| R3 | Publicação de T, UR, limites e estado do alarme via MQTT/TLS, com histórico na AWS. |
| R4 | Consulta de estado e histórico e alteração remota de limites pelo navegador do smartphone. |

## Hardware e montagem

ESP32 DevKit V1, DHT11 (módulo SENS010), LCD Keypad Shield 16×2 (MOD018), buzzer TMB12A05 (5 V), transistor NPN 2N2222, resistor de base de 1 kΩ, diodo 1N4007 e alimentação USB de 5 V para a placa. Todos os GNDs devem estar em comum.

| Sinal | GPIO ESP32 | Observação |
|---|---:|---|
| DHT11 DATA | 4 | Módulo alimentado em 3,3 V. |
| Buzzer | 18 | Saída ativa em nível alto, via transistor. |
| LCD RS | 23 | Modo paralelo de 4 bits. |
| LCD E | 22 | |
| LCD DB4 | 21 | |
| LCD DB5 | 19 | |
| LCD DB6 | 25 | |
| LCD DB7 | 26 | |
| Teclado A0 | 34 | ADC1, seleção por faixa de tensão. |

LCD e teclado alimentados em 3,3 V, condição validada experimentalmente neste exemplar; contraste limitado. Não alimentar o shield em 5 V com os sinais conectados diretamente ao ESP32. R/W do LCD em GND. Ajustar o potenciômetro de contraste do shield. O transistor tem emissor no GND, coletor no terminal negativo do buzzer, base ligada ao GPIO18 por 1 kΩ; terminal positivo do buzzer em 5 V. Diodo em paralelo com o buzzer, cátodo em +5 V. Confirmar a pinagem física do transistor antes da montagem. A solução final usa transistor, não relé.

## Arquitetura

```mermaid
flowchart LR
 D[DHT11] --> S[sensor_task]
 K[Teclado SELECT / ADC] --> KT[keypad_task]
 KT -->|Notificação| S
 S --> A[Lógica de alarme]
 A --> L[LCD e buzzer]
 S --> ST[device_state / mutex]
 ST --> Q[publish_queue]
 Q --> M[mqtt_task / service / adapter]
 M <-->|MQTT/TLS| I[AWS IoT Core]
 I --> R[IoT Rule]
 R --> N[Lambda Ingest]
 N --> DB[(DynamoDB)]
 DB --> P[Lambda API]
 P <-->|HTTP API| G[API Gateway]
 G <-->|HTTPS| W[Navegador]
 G -.->|Autorização POST| AU[Lambda Authorizer]
 P -->|MQTT publish| I
 M --> C[cloud_command / command_queue]
 C --> S
```

A tarefa `sensor_task` mantém a aquisição, a lógica de alarme, a atualização do painel e a aplicação dos comandos de limites. A tarefa `keypad_task` consulta a entrada ADC periodicamente, aplica debounce e notifica `sensor_task` quando SELECT é acionado. A tarefa `mqtt_task` executa o serviço de comunicação MQTT. O estado compartilhado é protegido por mutex. A comunicação é desacoplada por filas. A conectividade Wi-Fi, a sincronização de tempo, a sessão MQTT e a inscrição no tópico de comandos são condições distintas. A perda da rede não impede a operação local. A reconexão Wi-Fi é solicitada após a desconexão; a FSM permite recuperação de LOCAL_ONLY para ASSOCIATED e ONLINE.

## Operação

- Período nominal de aquisição: 3 s. O módulo DHT11 utilizado apresentou palavras de 16 bits em décimos; o firmware converte para valores inteiros e mantém a verificação de checksum.
- Limites iniciais: T 20–30 °C; UR 40–80%; histerese de 1 °C e 2 pontos percentuais, respectivamente.
- Estados do alarme: NORMAL, ACTIVE e SILENCED. O acionamento ocorre fora dos limites; a normalização exige que todas as causas sejam eliminadas, considerando a histerese. SELECT silencia o buzzer sem cancelar a indicação de alarme. O alarme pode ser reativado após a normalização.
- Leitura inválida não é tratada como leitura normal; o estado de alarme é preservado, com indicação de falha. A telemetria MQTT periódica é enfileirada quando válida; a observabilidade operacional inclui health e eventos de falha/recuperação.
- A configuração remota exige quatro limites inteiros, com T em 0–50 °C, UR em 0–100%, diferença mínima de 3 °C e 5 pontos percentuais. Os limites são aplicados em conjunto, permanecem em RAM e retornam aos padrões após reset.

## Instalação, compilação e gravação

Ambiente validado: Windows 11, VS Code com extensão ESP-IDF, ESP-IDF 6.0.2, ESP32 DevKit V1, flash de 4 MiB. Usar o terminal ESP-IDF e configurar o target `esp32`. Os manifestos `idf_component.yml` e o `dependencies.lock` permitem recuperar cJSON 1.7.19~2 e ESP-MQTT 1.1.0 automaticamente. O diretório `managed_components/` é regenerado e não deve ser versionado.

Após obter o código, abra a raiz do projeto no ambiente ESP-IDF. Para a operação local sem AWS, mantenha o endpoint vazio e não forneça credenciais do dispositivo. Para habilitar a comunicação em nuvem, siga também o guia AWS.

```powershell
idf.py set-target esp32
idf.py menuconfig
idf.py build
idf.py -p COMx flash monitor
```

Substituir `COMx` pela porta detectada. Em menuconfig, configurar a rede Wi-Fi e, para uso cloud, endpoint AWS IoT (hostname sem protocolo), Thing name e servidor SNTP quando necessário. Não versionar `sdkconfig`, credenciais ou builds. Copiar o certificado e a chave exclusivos do dispositivo para `components/aws_iot_credentials/certs/device.crt.pem` e `private.key`, respectivamente. Se ambos estiverem ausentes, a compilação é permitida e o caminho MQTT/AWS fica desabilitado. Se somente um existir, completar o provisionamento antes de compilar. Após provisionar, executar `idf.py reconfigure` e `idf.py build`.

Consultar [documentação AWS](02_cloud_aws/README.md) para provisionamento, comandos e interface web. O provisionamento AWS é manual; a referência didática antiga de CloudFormation não integra esta distribuição.

## Validação e testes

Resultados da versão funcional: R1–R4 demonstrados em bancada; nove critérios de operação pelo smartphone e dez critérios da recuperação de conectividade aprovados por verificação experimental. O último ciclo de reconexão confirmou Wi-Fi, MQTT/TLS, nova inscrição, novas telemetrias e aplicação de comandos sem reset. Não se trata de validação metrológica do sensor nem teste de campo em estufa real.

Executar os testes Python a partir da raiz, em ambiente com boto3 (na validação: Python 3.11.15 e boto3 1.43.18):

```powershell
python -m unittest discover -s tests/lambda_api -v
$previousPythonPath = $env:PYTHONPATH
try {
    $env:PYTHONPATH = "$PWD\02_cloud_aws\lambda_ingest"
    python -m unittest discover -s tests/lambda_ingest -v
} finally {
    $env:PYTHONPATH = $previousPythonPath
}
python -m unittest discover -s tests/lambda_authorizer -v
node --check 02_cloud_aws/web_client/app.js
node --test tests/web_client/test_web.cjs
python tests/host_regression/verify_sources.py
idf.py build
```

Resultados registrados: API 21/21, Ingest 21/21, Authorizer 8/8, quatro grupos de verificações JavaScript aprovados. Testes C de alarme, telemetria, teclado, LCD, limites remotos e FSM executados em ambiente host de referência; a comparação de 25 arquivos por SHA-256 com finais de linha normalizados coincidiu no ambiente local. O verificador de hashes não executa os testes C; ele compara as fontes com a referência. O build utilizado na demonstração foi concluído com sucesso (imagem de aplicação `0xf7f20` bytes em partição de `0x100000` bytes). A reprodução em cópia limpa, sem as credenciais AWS, também foi concluída com sucesso (`0x86070` bytes; cerca de 52,35% da partição). A diferença de tamanho reflete as configurações de compilação e não representa uma otimização medida.

## Limitações e evolução

- Fila FIFO volátil com política `drop_new`: não garante histórico completo durante indisponibilidade prolongada; QoS 0 não confirma armazenamento na nuvem. A data registrada na AWS é a de ingestão, não necessariamente a de aquisição; registros acumulados podem ser publicados depois da reconexão.
- Limites não persistidos após reset; não há identificador individual de comando nem confirmação transacional. HTTP 202 indica aceitação para publicação, não aplicação física; a confirmação ocorre pela telemetria.
- Consultas cloud públicas e comandos protegidos por token compartilhado, sem identidade individual ou expiração. Não há garantia de segurança de produção. A distribuição pública não deve incluir credenciais privadas, configurações locais ou o histórico de desenvolvimento original.
- Reconexão validada em bancada; não há backoff progressivo nem garantia para todos os tipos de falha. Há inconsistências ocasionais de caracteres no log serial, cuja origem não foi definitivamente isolada.
- Margem reduzida na partição da aplicação no build com AWS (aproximadamente 3,15% livre). Não foi necessário modificar a partição para a PoC.
- Precisão e resposta dinâmica do DHT11 não foram calibradas. LCD operado a 3,3 V no exemplar ensaiado, sem qualificação de produção.
- Consumo de energia não medido. Evoluções: medição de consumo e avaliação de duty cycle; autenticação individual, controle de acesso, armazenamento local persistente, timestamps de aquisição absolutos, confirmação de comandos e ampliação de margem de flash conforme necessidade.

## Organização do código

| Caminho | Conteúdo |
|---|---|
| `main/` | Tarefas FreeRTOS, configuração e integração do firmware |
| `components/` | Drivers, lógica de alarme, telemetria, conectividade e comunicação |
| `02_cloud_aws/` | Lambdas, interface web e guia de provisionamento AWS |
| `aws/` | Política IoT parametrizada de referência |
| `tests/` | Testes de lógica, backend, interface e verificação de fontes |
| `sdkconfig.defaults` | Configuração padrão sem credenciais |
| `dependencies.lock` | Versões e hashes das dependências do ESP-IDF |

## Créditos

Desenvolvido por Enzo Gevartosky e Cauê Junji Tamagusku como trabalho acadêmico da disciplina PSI3542, com base na aplicação ESP32–AWS–Web das aulas 10 e 11. As bibliotecas de terceiros mantêm suas licenças próprias. Não se atribui uma licença aberta ao código-base didático sem a autorização dos titulares.

## Documentação e demonstração

- [Relatório técnico](documentation/relatorio_tecnico.pdf)
- [Apresentação](documentation/apresentacao.pdf)
- [Fotografia do protótipo](documentation/evidencias/prototipo.jpg)
- [Vídeo de demonstração](https://github.com/CaJunTama/psi3542-estufa-iot/releases/tag/v1.0.0)
