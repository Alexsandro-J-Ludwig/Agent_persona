<div align="center">

![Incube Agent — modelos especializados, ferramentas e memória](docs/assets/incube-agent.svg)

**Um agente de IA em C++ que conversa, usa ferramentas e escolhe o modelo adequado para cada tarefa.**

[Visão geral](#-visão-geral) · [Recursos](#-recursos) · [Arquitetura](#-arquitetura) · [Tecnologias](#-tecnologias) · [Começar](#-começar) · [Documentação](#-documentação)

![C++20](https://img.shields.io/badge/C%2B%2B-20-4f82c0?style=flat-square&logo=cplusplus&logoColor=white)
![CMake](https://img.shields.io/badge/build-CMake-4776a8?style=flat-square&logo=cmake&logoColor=white)
![llama.cpp](https://img.shields.io/badge/inferência-llama.cpp-7d6ed6?style=flat-square)
![SQLite](https://img.shields.io/badge/memória-SQLite-4fa9bf?style=flat-square&logo=sqlite&logoColor=white)

</div>

---

## ✨ Visão geral

O **Incube Agent** é um projeto de agente em C++ para interagir com modelos de linguagem por uma interface de terminal. Ele reúne conversa em streaming, roteamento entre modelos, ferramentas e memória persistente em uma aplicação que pode se conectar a uma API llama.cpp local ou remota.

A proposta é combinar modelos com papéis diferentes em uma mesma conversa: um agente para interação geral, um modelo voltado a código e outro para raciocínio mais complexo. O usuário conversa com o sistema; o roteador e o orquestrador cuidam da seleção, do histórico e das chamadas de ferramentas.

> O agente é uma camada sobre a API. O servidor llama.cpp é independente e continua responsável pelo carregamento e pela execução dos modelos.

## 🧭 Recursos

| Recurso                    | Descrição                                                                                                                                                    |
| -------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| **Modelos especializados** | Roteamento entre Agent, Coder e Think, com opção de thinking conforme a tarefa.                                                                              |
| **Ferramentas**            | Operações de arquivos, código, busca web, cálculo, fatos e áudio.                                                                                            |
| **Ágora**                  | Debate entre participantes com defesa, oposição, pesquisa, filosofia e julgamento. [Conheça a Ágora](v2/src/agent/internal_tools/impl/meta/agora/README.md). |
| **Memória persistente**    | Fatos, conversas e mensagens armazenados em SQLite no workspace do agente.                                                                                   |
| **Streaming**              | Apresentação progressiva das respostas e acompanhamento das chamadas de ferramentas.                                                                         |
| **Terminal interativo**    | Interface com FTXUI e renderização de conteúdo Markdown.                                                                                                     |
| **Local ou remoto**        | Conexão à API local ou a um servidor remoto com Cloudflare Access.                                                                                           |
| **Configuração em C++**    | Modelos e instruções em bibliotecas dinâmicas recompiláveis separadamente.                                                                                   |

### Três papéis, uma conversa

| Papel     | Responsabilidade                             | Modelo configurado atualmente        |
| --------- | -------------------------------------------- | ------------------------------------ |
| **Agent** | Conversas e tarefas gerais                   | `qwen3.5-9b:LATEST`                  |
| **Coder** | Implementação, depuração e revisão de código | `qwen4-35b-a3b:LATEST`               |
| **Think** | Análise e raciocínio mais complexo           | `qwen3-next-80b-a3b-thinking:LATEST` |

Esses nomes são configurações do cliente, não modelos incluídos no repositório. Eles devem corresponder aos aliases disponíveis na API do servidor. A troca de modelo continua a mesma conversa; não representa uma consulta independente ou uma revisão automática.

### Ferramentas e memória

O agente pode utilizar ferramentas para explorar diretórios, ler e modificar arquivos, trabalhar com código, fazer buscas, consultar páginas e executar cálculos. Ferramentas de memória permitem registrar, procurar, listar e esquecer fatos. O histórico de conversas e os fatos ficam em `memory.db`, dentro do workspace configurado.

O código também inclui componentes de execução em sandbox e integração de áudio. A disponibilidade prática depende do sistema, das dependências instaladas e da configuração de cada serviço.

## 🏗️ Arquitetura

```mermaid
flowchart LR
    U[Usuário] --> T[Terminal · FTXUI]
    T --> C[Chat]
    C --> O[Orquestrador]
    O --> R[Router]
    R --> A[Agent]
    R --> D[Coder]
    R --> H[Think]
    O --> F[Ferramentas]
    F --> M[(SQLite · memória)]
    F --> W[Arquivos · código · web · áudio]
    O --> L[Cliente API llama.cpp]
    L --> S[Servidor local ou remoto]
```

O cliente escolhe o endereço remoto quando encontra **ambas** as credenciais Cloudflare Access; sem elas, usa o endereço local. As credenciais podem vir do `.env` no diretório de execução ou das variáveis do ambiente. Os endereços ficam em [`generalconfig.h`](v2/src/configs/generalconfig.h).

No servidor remoto, o Compose organiza llama.cpp, SearXNG e Cloudflare Tunnel em uma rede Docker. O Fish Speech está disponível como serviço opcional pelo perfil `audio`.

## 🛠️ Tecnologias

| Tecnologia                        | Papel no projeto                                            |
| --------------------------------- | ----------------------------------------------------------- |
| **C++20 + CMake**                 | Aplicação, organização e compilação.                        |
| **llama.cpp**                     | Servidor de inferência e API compatível com OpenAI.         |
| **FTXUI**                         | Interface interativa no terminal.                           |
| **SQLite**                        | Persistência de fatos e conversas.                          |
| **cpp-httplib + OpenSSL**         | Comunicação HTTP e HTTPS.                                   |
| **nlohmann/json**                 | Tratamento de dados JSON na comunicação e ferramentas.      |
| **MD4C + fmt**                    | Processamento de Markdown e formatação.                     |
| **Docker + Cloudflare Tunnel**    | Serviços e acesso remoto.                                   |
| **SearXNG**                       | Serviço de pesquisa web.                                    |
| **Piper, PortAudio e libsndfile** | Componentes de voz e áudio; dependem da configuração local. |

## 🚀 Começar

1. Prepare uma API llama.cpp local ou um servidor seguindo o [guia Docker](docs/docker-remoto.md).
2. Confira os aliases em [`models.cpp`](v2/src/configs/models/models.cpp) e os endereços em [`generalconfig.h`](v2/src/configs/generalconfig.h).
3. Instale as dependências e compile o agente conforme o [guia de compilação e uso](docs/compilacao-e-uso.md).
4. Execute o agente e use `/help` para abrir a ajuda da interface.

Com o ambiente C++ configurado, a compilação a partir da raiz do repositório começa com:

```powershell
cmake -S v2 -B v2/build-ninja -G Ninja
cmake --build v2/build-ninja -j <num_threads>
```

O guia de uso explica as dependências, o diretório de execução, as bibliotecas dinâmicas e a configuração de conexão.

## 📚 Documentação

| Guia                                                           | O que você encontra                                                        |
| -------------------------------------------------------------- | -------------------------------------------------------------------------- |
| [Servidor remoto com Docker](docs/docker-remoto.md)            | Serviços, variáveis, presets dos modelos, Cloudflare e diagnóstico.        |
| [Compilação e uso](docs/compilacao-e-uso.md)                   | Dependências, build, execução, comandos, workspace e atualização das DLLs. |
| [Ágora](v2/src/agent/internal_tools/impl/meta/agora/README.md) | Participantes, funcionamento, pesquisa e acompanhamento do debate.         |

## 🗂️ Organização do repositório

```text
.
├── docker-compose.yml       # Serviços de referência para o servidor
├── searxng/                 # Configuração de pesquisa
├── docs/                    # Guias e recursos visuais
├── v2/                      # Implementação atual em C++
│   ├── CMakeLists.txt
│   ├── libs/                # Cabeçalhos locais
│   └── src/
│       ├── AI_motor/        # Cliente da API llama.cpp
│       ├── agent/           # Orquestração, ferramentas e memória
│       ├── chat/            # Fluxo da conversa
│       ├── configs/         # Conexões, modelos e instruções
│       ├── markdown/        # Renderização de Markdown
│       └── terminal/        # Interface de terminal
└── oldest/                  # Implementação anterior em Python
```

## 💡 Ideias para evolução

Possíveis direções para o projeto, ainda não apresentadas como funcionalidades concluídas:

- Melhorar a experiência de acompanhamento do carregamento e da troca de modelos grandes.
- Explorar uma organização de ferramentas que permita expor apenas os schemas relevantes para cada tarefa.
- Ampliar testes de integração entre agente, servidor e ferramentas.
- Documentar configurações e exemplos para diferentes perfis de hardware.

---

<div align="center">
  <strong>Incube Agent</strong><br/>
  Uma interface para conectar modelos, ferramentas e memória.
</div>
