# Compilação e uso

## Pré-requisitos

A versão atual em `v2/` usa C++20 e CMake 3.25 ou posterior. A configuração procura OpenSSL, libxml2, PortAudio, libsndfile, SQLite3, Boost Filesystem/System e pkg-config. O CMake baixa FTXUI, fmt e MD4C pelo `FetchContent` quando ainda não estão disponíveis no diretório de build; a primeira configuração precisa de acesso às fontes dessas dependências.

No Windows, a configuração existente do projeto usa MSYS2 UCRT64, com compilador C++, Ninja e as bibliotecas no mesmo ambiente. Instale as dependências correspondentes nesse ambiente e coloque as ferramentas no `PATH`; não misture bibliotecas de toolchains diferentes. No Linux, instale os pacotes de desenvolvimento equivalentes. Para a execução de código no sandbox Linux, o CMake procura `bwrap` (Bubblewrap).

## Compilar

No PowerShell, a partir da raiz do repositório, com o ambiente de compilação configurado:

```powershell
cmake -S v2 -B v2/build-ninja -G Ninja
cmake --build v2/build-ninja -j 4
```

O CMake também pode exigir `CMAKE_PREFIX_PATH` ou outras opções conforme a instalação das dependências. Se uma dependência não for encontrada, confira qual toolchain e quais diretórios estão ativos antes de repetir a configuração. A compilação produz o executável `v2/build-ninja/agent.exe` no Windows, além de `libmodels.dll` e `libinstructions.dll`; no Linux, os nomes correspondentes são `agent`, `libmodels.so` e `libinstructions.so`. As bibliotecas precisam estar ao lado do executável.

## Configurar a conexão

Os endereços local e remoto ficam em `v2/src/configs/generalconfig.h`. Alterá-los exige recompilar o agente.

O cliente procura `.env` no **diretório de trabalho** a partir do qual é iniciado e também lê variáveis do ambiente. Para o acesso remoto com Cloudflare Access:

```dotenv
CF-Access-Client-Id=SEU_CLIENT_ID
CF-Access-Client-Secret=SEU_CLIENT_SECRET
LLAMA_API_KEY=SUA_CHAVE_DO_SERVIDOR
```

Com ambas as credenciais Access preenchidas, o cliente escolhe o endereço remoto; caso contrário, usa o local. A ausência do arquivo, por si só, não força o modo local se as credenciais já estiverem no ambiente. O cliente envia a chave como Bearer; `VLLM_API_KEY` é aceita como alternativa legada se `LLAMA_API_KEY` estiver vazia.

Para executar localmente, deixe as credenciais Access ausentes e tenha um servidor llama.cpp acessível no endereço local configurado. O valor atual é `http://localhost:8000`. A busca local está configurada para `http://localhost:8081`; o Compose publica o SearXNG em `8888`, portanto confira as portas antes de usar a busca local.

O [guia do servidor](docker-remoto.md) detalha o outro lado da conexão. O `.env` do servidor e o `.env` do cliente têm funções diferentes.

## Executar

Por exemplo, a partir da pasta `v2`, mantendo o diretório de trabalho nela para que os caminhos relativos de recursos sejam resolvidos a partir daí:

```powershell
cd v2
.\build-ninja\agent.exe
```

O executável procura as bibliotecas dinâmicas ao lado dele. O log `logs.log` é criado no diretório de trabalho. Os caminhos do Piper e do modelo de voz também são relativos ao diretório de trabalho; o projeto espera os recursos mencionados em `src/agent/internal_tools/audio/platform.h` e `src/configs/models/models.cpp`. O áudio pode falhar se o executável Piper ou o modelo não estiverem disponíveis.

O arquivo de log é mantido entre execuções e usa linhas no formato `[AAAA-MM-DD|HH:MM:SS #TAG] mensagem`, com horário local. As tags incluem `USER`, `ASSISTENT`, `SYSTEM`, `LLAMA.CPP`, `TOOLS`, `RECOVERY`, `HIST` e `TTS`. As mensagens do usuário e as respostas completas do agente são registradas; o streaming não gera uma linha por token. Como o arquivo pode conter informações das conversas, mantenha-o em local apropriado.

No Linux, após compilar, use `./build-ninja/agent` a partir de `v2/`. A implementação atual dos carregadores Linux resolve o executável por `/proc/self/exe`.

## Operação

Digite sua mensagem e pressione Enter. O comando `/help` abre ou fecha a lista exibida pela interface. A tabela mostra `/fast`, `/think`, `/Coder`, `/models` e `/audio`; o roteador identifica `/fast`, `/think`, `/Coder` e `/audio` no texto enviado. A presença de `/models` na tabela de ajuda não garante que haja uma implementação correspondente no código atual.

As ferramentas permitem, entre outras ações, ler e editar arquivos, pesquisar na web, consultar fatos e executar código. O comportamento depende do modelo, das ferramentas disponíveis e dos limites de cada operação. A localização do servidor de inferência não muda o computador onde as ferramentas do agente são executadas.

## Memória e arquivos

O banco `memory.db` é criado no workspace do agente, junto dos dados de fatos, chats e mensagens. Por padrão:

- Windows: `%LOCALAPPDATA%\agent\workspace`
- Linux: `$XDG_DATA_HOME/agent/workspace`, se `XDG_DATA_HOME` existir; caso contrário, `~/.local/share/agent/workspace`

Defina `AGENT_WORKSPACE` antes de iniciar o programa para escolher outro diretório. Faça backup do banco se quiser preservar a memória ao mover ou reinstalar o agente.

## Alterar modelos e instruções

Os valores dos modelos estão em `src/configs/models/models.cpp`; as instruções estão em `src/configs/agent/modelInstructions.h`. Depois de alterar apenas esses valores, recompile a biblioteca correspondente, a partir da raiz do repositório:

```powershell
cmake --build v2/build-ninja --target models
cmake --build v2/build-ninja --target instructions
```

Para as duas juntas:

```powershell
cmake --build v2/build-ninja --target models instructions
```

O agente carrega as bibliotecas ao consultar os valores e copia os resultados antes de descarregá-las. Uma consulta posterior pode usar a nova versão sem reiniciar o agente. Durante uma consulta, o Windows pode impedir a substituição temporária da DLL; nesse caso, tente novamente. Alterações na interface C++ compartilhada ou em outros arquivos do agente podem exigir recompilar também o executável. O processo Piper já iniciado não é reiniciado automaticamente ao mudar suas configurações.

Com as ferramentas habilitadas, Agent, Coder e Think consultam a documentação do projeto antes de editar arquivos. Eles seguem a estrutura de pastas existente e atualizam a documentação Markdown relevante quando mudam a estrutura, o comportamento ou os passos para compilar, testar ou retomar o trabalho. Se um projeto sem documentação receber alterações em arquivos, o agente cria um `README.md` na raiz.

## Problemas comuns

- **Biblioteca não encontrada:** confirme que `libmodels` e `libinstructions` estão ao lado do executável, com a extensão da plataforma, e que suas dependências estão acessíveis.
- **Erro ao conectar:** confira endereço, porta, chave e credenciais Access. Consulte `logs.log` e os logs do servidor.
- **Troca de modelo muito lenta:** o servidor pode precisar descarregar um modelo e carregar outro; o timeout remoto pode expirar antes da resposta.
- **Falha na inicialização da memória:** confira o acesso de escrita ao workspace e ao `memory.db`.
- **Áudio indisponível:** confira o Piper, o caminho do modelo, os recursos de áudio e as mensagens em `logs.log`.
