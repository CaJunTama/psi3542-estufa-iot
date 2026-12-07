# Backend AWS e cliente web — PSI3542 Estufa

Versão funcional P6–P7: `6865fbd`. Este documento descreve a configuração efetivamente utilizada na PoC e orienta o provisionamento manual. Não é um template de infraestrutura automatizado validado. A referência didática original de CloudFormation não integra esta distribuição. O provisionamento descrito neste documento deve ser realizado manualmente.

## Recursos e fluxos

Região: US East (Ohio), `us-east-2`. Thing: `psi3542-monitor-estufa`.

| Recurso | Nome ou configuração |
|---|---|
| AWS IoT Core | Thing com certificado X.509 ativo e policy específica |
| IoT Rule | `psi3542_a11_telemetry_ingest` |
| Lambda Ingest | `psi3542-a11-ingest` |
| DynamoDB | `PSI3542Telemetry`, chave de partição `thingName` (String), chave de ordenação `ingestionKey` (String) |
| Lambda API | `psi3542-a11-api` |
| Lambda Authorizer | `psi3542-estufa-authorizer` |
| HTTP API | `psi3542-a11-api`, stage `$default`, auto deploy |
| Authorizer da HTTP API | `psi3542-estufa-auth`, tipo REQUEST, formato 2.0, respostas simples, cache TTL 0 |
| Cliente Web | GitHub Pages, repositório separado `CaJunTama/psi3542-estufa-web` |

O código atualizado das três funções está nos diretórios `lambda_ingest`, `lambda_api` e `lambda_authorizer`. Usar Python 3.12 na Lambda, com handler `lambda_function.lambda_handler` se o arquivo tiver esse nome. Conferir o handler configurado antes de implantar; a infraestrutura histórica pode usar `index.lambda_handler`. Não substituir recursos em operação apenas para reproduzir este documento.

## MQTT e provisionamento do dispositivo

Obter o endpoint Data-ATS na conta AWS e configurar hostname no ESP32. Criar ou reutilizar o Thing, ativar um certificado exclusivo, anexá-lo ao Thing e associar uma policy restrita ao dispositivo. Armazenar certificado e chave privada localmente fora do Git; não reutilizar as credenciais antigas do histórico.

Tópicos (substituir `<thingName>` quando necessário):

| Tópico | Direção | QoS |
|---|---|---:|
| `psi3542/<thingName>/telemetry` | ESP32 → AWS | 0 |
| `psi3542/<thingName>/event` | ESP32 → AWS | 1 |
| `psi3542/<thingName>/health` | ESP32 → AWS | 0 |
| `psi3542/<thingName>/command` | AWS → ESP32 | 1 |

A policy do dispositivo deve restringir `iot:Connect` ao client ID correspondente ao Thing, `iot:Publish` aos três tópicos de saída e `iot:Subscribe`/`iot:Receive` ao tópico de comando, observando a diferença de ARN `topicfilter` e `topic`. A implantação utilizou `psi3542-estufa-device-policy` e condição de vínculo ao Thing no Connect. Não usar policy genérica de acesso irrestrito.

## Ingestão

Configurar a IoT Rule (SQL 2016-03-23) com ação Lambda de ingestão e permissão para o serviço IoT invocá-la:

```sql
SELECT *, topic(2) AS thingName, timestamp() AS ingested_at_ms,
       traceid() AS message_trace_id
FROM 'psi3542/+/telemetry'
```

A Lambda Ingest recebe `TABLE_NAME=PSI3542Telemetry` e necessita de `dynamodb:PutItem` na tabela e permissões de logs. A chave de ordenação combina timestamp de ingestão, sequência e trace ID. A função valida o contrato de telemetria e utiliza escrita condicional; a mesma chave não é gravada novamente. Não confundir isso com deduplicação global por sequência.

A telemetria atual inclui `device_id`, `seq`, `temperature_c`, `humidity_pct`, `valid`, `sample_uptime_ms`, `state_uptime_ms`, `last_valid_uptime_ms`, `alarm_state`, `buzzer_requested`, `causes` e `limits`. O backend aceita os registros legados previstos pelos testes. O tempo absoluto armazenado é o da ingestão; os uptimes são relativos à inicialização.

## API e autorização

A Lambda API recebe `TABLE_NAME` e `IOT_DATA_ENDPOINT` (URL HTTPS do endpoint Data-ATS). O papel de execução precisa de `dynamodb:Query` na tabela, `iot:Publish` no tópico de comando permitido e logs. Preferir escopo mínimo. Integrar as rotas à Lambda via AWS_PROXY com payload 2.0 e conceder a permissão de invocação pelo API Gateway.

| Método e caminho | Autorização |
|---|---|
| GET `/devices/{thingName}/telemetry/latest` | NONE (consulta pública na PoC) |
| GET `/devices/{thingName}/telemetry/history` | NONE (consulta pública na PoC) |
| POST `/devices/{thingName}/command` | CUSTOM (Lambda Authorizer) |

Histórico: ordenação por ingestão decrescente, `limit` de 1 a 200 (padrão 60), paginação por `cursor` opaco, devolvido como `next_cursor`. A API retorna `items`, `count`, `thingName` e `next_cursor`. O POST recebe JSON com os quatro limites inteiros:

```json
{"temp_min":20,"temp_max":30,"humidity_min":40,"humidity_max":80}
```

Validação: T 0–50 °C, UR 0–100%, intervalo mínimo de T 3 °C e de UR 5 pontos percentuais. Publicação QoS 1 sem retain. HTTP 202 significa aceitação do comando para envio; confirmar a alteração pela telemetria do dispositivo.

A função Authorizer compara SHA-256 do token com `TOKEN_SHA256` configurado como variável de ambiente e restringe a autorização à rota POST e ao Thing específico. Gerar um token aleatório com 32 bytes e guardar somente em local seguro; configurar o hash na Lambda, não no código-fonte. Configurar identity source `$request.header.Authorization`, payload 2.0, respostas simples e TTL 0. Conceder ao API Gateway permissão de invocação dessa função e associar o autorizador somente ao POST. O token deve ser enviado como `Authorization: Bearer <token>`. Não publicar nem o token nem o hash, e não registrar o cabeçalho Authorization em logs. O token compartilhado é uma simplificação da PoC.

CORS da HTTP API: origens `http://127.0.0.1:8000` e `https://cajuntama.github.io`, métodos GET, POST, OPTIONS, cabeçalhos `content-type`, `authorization`, max-age 300 s, sem credenciais de navegador. Ajustar as origens ao endereço real de hospedagem. CORS não é controle de autenticação.

## Cliente web

`web_client/` contém `index.html`, `app.js`, `style.css`, `config.js`. Configurar `apiBaseUrl` e `defaultThingName` no `config.js` (não são segredos). Não embutir token ou hash. Executar localmente na raiz do repositório:

```powershell
python -m http.server 8000 --bind 127.0.0.1 --directory 02_cloud_aws/web_client
```

Abrir `http://127.0.0.1:8000`. Para acesso remoto, publicar apenas os quatro arquivos estáticos em repositório separado, configurar GitHub Pages a partir da raiz da branch `main` com HTTPS e, se necessário, `.nojekyll`. Não publicar o repositório principal nem seu histórico. A interface validada está em https://cajuntama.github.io/psi3542-estufa-web/.

## Verificação de funcionamento

1. Confirmar Wi-Fi/IP, SNTP, MQTT_ONLINE e COMMAND_SUBSCRIBED no log do ESP32.
2. Verificar a publicação no tópico de telemetria, a ingestão e a presença de registros no DynamoDB.
3. Abrir a interface web, confirmar estado recente e consultar o histórico e páginas anteriores.
4. Verificar rejeição de comandos sem token ou com token inválido. Inserir token válido localmente, alterar limite de UR de modo a provocar alarme, confirmar aplicação na telemetria, restaurar os limites originais.
5. Interromper o Wi-Fi sem reset; verificar monitoramento e alarme locais. Restabelecer a rede e confirmar nova telemetria e recebimento de comandos. A fila volátil não garante recuperação completa das amostras.

A configuração AWS foi validada funcionalmente, incluindo a interface em smartphone. Os testes unitários locais não substituem provisionamento e testes reais. A reprodução integral em uma conta nova não foi ensaiada. Revisar custos e desligar recursos após o período de avaliação somente com concordância da equipe e respeitando as exigências da disciplina.
