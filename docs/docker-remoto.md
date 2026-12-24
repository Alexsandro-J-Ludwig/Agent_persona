# Servidor remoto com Docker

Este guia descreve o `docker-compose.yml` deste repositório. Ele é uma referência para o **servidor**; a cópia em seu computador não altera automaticamente o servidor remoto.

## Componentes

| Serviço | Função | Porta publicada no servidor |
| --- | --- | --- |
| `llama-cpp` | Router e API dos modelos | `127.0.0.1:8000` |
| `searxng` | Pesquisa na web | `127.0.0.1:8888` |
| `cloudflared` | Acesso remoto pelo Cloudflare Tunnel | Conexão de saída |
| `fish-speech` | Serviço de áudio opcional, perfil `audio` | `127.0.0.1:8091` |

O Compose solicita GPU com `gpus: all`. Prepare Docker com suporte à GPU NVIDIA e verifique o funcionamento no servidor antes de carregar modelos. O `depends_on` usa `service_started`: iniciar o container não significa que o modelo já está pronto.

## Arquivos no servidor

Coloque juntos o `docker-compose.yml`, o `.env`, o `models.ini` e a pasta `searxng/`. O arquivo `models.ini` **não está incluído nesta cópia do repositório**: crie-o ou mantenha a versão que já usa no servidor. Os modelos ficam em `MODELS_PATH`, montado como `/models` em modo somente leitura.

Exemplo de organização, ajuste aos seus arquivos reais:

```text
servidor/
├── docker-compose.yml
├── .env
├── models.ini
├── searxng/settings.yml
└── models/
    ├── agent/
    ├── general/
    └── think/
```

## Variáveis do servidor

Crie o `.env` no servidor com seus próprios valores:

```dotenv
LLAMA_VERSION=server-cuda
LLAMA_MAX_MODELS=1
MODELS_PATH=./models
LLAMA_API_KEY=SUBSTITUA_POR_UMA_CHAVE_FORTE
HF_TOKEN=
SEARXNG_VERSION=latest
CLOUDFLARED_VERSION=latest
CLOUDFLARE_TUNNEL_TOKEN=SUBSTITUA_PELO_TOKEN_DO_TUNNEL
FISH_SPEECH_VERSION=server-cuda
```

`LLAMA_MAX_MODELS` limita quantos modelos o router mantém carregados; aumentar esse valor também aumenta a demanda de memória. `HF_TOKEN` é opcional para acesso a modelos que o exijam. `LLAMA_MEMORY_LIMIT`, se estiver no seu `.env`, **não é aplicado pelo Compose atual**, pois não é referenciado nele. A chave do SearXNG está em `searxng/settings.yml`; `SEARXNG_KEY` não é consumida pelo Compose atual.

Não reutilize valores de exemplo como credenciais reais e não publique o `.env`.

## Presets dos modelos

O serviço inicia em modo router com `--models-preset /config/models.ini`. Exemplo baseado nos nomes usados pelo cliente; confirme caminhos, compatibilidade dos modelos e opções aceitas pela versão da imagem:

```ini
version = 1

[*]
n-gpu-layers = auto
flash-attn = on
cache-type-k = q8_0
cache-type-v = q8_0
parallel = 1
jinja = true

[qwen3.5-9b:LATEST]
model = /models/agent/Qwen3.5-9B-Q4_K_M.gguf
ctx-size = 262144
load-on-startup = false

[qwen4-35b-a3b:LATEST]
model = /models/general/UD-Q4_K_M/Qwen4-35B-A3B-UD-Q4_K_M-00001-of-00002.gguf
ctx-size = 131072
load-on-startup = false

[qwen3-next-80b-a3b-thinking:LATEST]
model = /models/think/Qwen3-Next-80B-A3B-Thinking-Q4_K_M.gguf
ctx-size = 131072
load-on-startup = false
```

Os nomes entre colchetes precisam corresponder aos IDs enviados pelo cliente, inclusive maiúsculas e minúsculas. Para um GGUF dividido, informe a primeira parte e mantenha as demais no mesmo diretório. Os contextos acima são exemplos da configuração compartilhada, não uma garantia de que caibam na memória: ajuste conforme o hardware, o modelo e a versão do servidor. Alterações no preset exigem que o servidor as reconheça; reiniciar o serviço é uma forma de reaplicá-las.

## Cloudflare e acesso

Configure o Tunnel para encaminhar os hostnames desejados aos serviços na rede Docker, por exemplo `http://llama-cpp:8000` e `http://searxng:8080`. Configure também as políticas do Cloudflare Access e as credenciais de serviço que o cliente utilizará. Ajuste os endereços remotos em `v2/src/configs/generalconfig.h` para os seus hostnames.

No **cliente**, o `.env` é separado do servidor e precisa das credenciais Access e da chave da API:

```dotenv
CF-Access-Client-Id=SUBSTITUA_PELO_CLIENT_ID
CF-Access-Client-Secret=SUBSTITUA_PELO_CLIENT_SECRET
LLAMA_API_KEY=MESMA_CHAVE_CONFIGURADA_NO_SERVIDOR
```

O código também aceita `VLLM_API_KEY` como alternativa legada quando `LLAMA_API_KEY` está vazia. Sem as duas credenciais Access, ele escolhe os endereços locais, ainda que o `.env` exista. Credenciais também podem vir do ambiente.

## Iniciar e inspecionar

No diretório do Compose **no servidor**:

```powershell
docker compose config --quiet
docker compose up -d
docker compose ps
docker compose logs -f llama-cpp cloudflared
```

Para incluir o serviço de áudio opcional:

```powershell
docker compose --profile audio up -d
```

O Fish Speech requer os checkpoints e referências montados no Compose; sua configuração de imagem e os arquivos do modelo devem corresponder à versão utilizada.

## Diagnóstico

- **Modelo demora e a conexão remota cai:** confira os horários de carregamento e cancelamento nos logs. Como teste, carregue o modelo antecipadamente no servidor e consulte a API remota quando ele estiver pronto. O router pode descarregar outro modelo para liberar espaço.
- **API não encontra o modelo:** compare o alias solicitado com o preset e confira o caminho montado em `/models` e todas as partes do GGUF.
- **Busca local não conecta:** o Compose publica `8888`, enquanto `generalconfig.h` aponta para `localhost:8081`. Ajuste uma das pontas de acordo com o ambiente.
- **Servidor iniciado, modelo indisponível:** acompanhe os logs; o container pode estar ativo enquanto o modelo ainda está carregando ou falhou.
- **Alterou imagem ou preset:** confira os logs e a configuração em uso no servidor; a cópia local do repositório pode ser diferente.
