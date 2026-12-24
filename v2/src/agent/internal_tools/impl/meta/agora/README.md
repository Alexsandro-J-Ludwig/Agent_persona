# Ágora

![Ilustração da Ágora com filósofos e agentes debatendo ao redor de uma mesa](agora.png)

> **Ζητῶμεν τὴν ἀλήθειαν.** Busquemos a verdade.

A Ágora é a ferramenta de deliberação do **Incube Agent**. Ela reúne participantes com papéis diferentes para examinar uma questão, confrontar argumentos, buscar evidências e produzir um julgamento fundamentado. É uma consulta que apoia a resposta do agente, não uma garantia de consenso ou de verdade.

## Como funciona

1. O agente chama a ferramenta `agora` com um campo `topic` contendo o assunto e seu contexto.
2. O moderador examina o histórico e escolhe a próxima contribuição conforme as questões ainda abertas.
3. Os participantes formulam argumentos, objeções, perguntas e análises. Quando necessário, o pesquisador busca fontes externas.
4. O juiz recebe o material da discussão e apresenta um veredito, que pode ser inconclusivo.
5. O resultado retorna ao agente, que continua responsável pela resposta ao usuário.

O sistema administra o limite de 32 rodadas válidas. Defesa e oposição precisam ter participado antes de uma convocação antecipada do juiz. O moderador pode pedir o julgamento quando considerar que os pontos relevantes foram suficientemente explorados; o sistema também o convoca ao atingir o limite. Respostas vazias e falhas têm limites próprios de tentativa.

## Participantes

| Participante | Contribuição |
| --- | --- |
| **Moderador** | Organiza a discussão, escolhe o próximo participante e fornece uma instrução para a contribuição. |
| **Defesa** | Desenvolve e pode revisar uma tese em resposta a objeções e evidências, mantendo relação com a questão central. |
| **Oposição** | Examina a tese da defesa e apresenta objeções e contraexemplos. |
| **Pesquisador** | Investiga alegações, identifica fontes e expõe evidências e limitações. |
| **Sócrates** | Explora definições, premissas e contradições por meio de perguntas. |
| **Aristóteles** | Reconstrói argumentos e examina premissas, conclusões e validade das inferências. |
| **Schopenhauer** | Examina possíveis falácias e estratégias retóricas. |
| **Juiz** | Avalia a discussão e apresenta um julgamento fundamentado. |

Esses personagens são papéis orientados por prompts. Não são filósofos reais nem especialistas humanos independentes. O código usa o modelo configurado como **Agent** para conduzir a discussão e o modelo **Think** para o julgamento.

## Pesquisa e fontes

Quando convocado, o pesquisador formula consultas, usa o SearXNG por meio de `getUrls`, classifica os resultados e coleta o conteúdo selecionado com `getHTML`. A ferramenta pode extrair texto de páginas HTML e PDFs acessíveis.

A busca acadêmica procura trabalhos pertinentes e fontes identificáveis. A seleção direta exclui domínios do Reddit. A síntese deve distinguir o conteúdo efetivamente coletado de resumos de busca, opiniões e inferências, além de informar lacunas e documentos truncados.

A classificação é uma estimativa, não uma verificação automática de qualidade. A disponibilidade dos resultados depende do SearXNG, da rede e do acesso às páginas. PDFs extensos podem ser truncados, e uma fonte coletada pode não responder à questão.

## Acompanhar o debate

Durante uma sessão da Ágora, o terminal principal disponibiliza o botão **Abrir discussão da Ágora**. No Windows, ele abre uma janela FTXUI separada e somente para leitura. As falas são apresentadas progressivamente, com suporte a Markdown e nomes identificados por cores. É possível rolar com o teclado ou o mouse e fechar a janela sem encerrar o debate.

O moderador produz JSON para a coordenação interna. Na janela são apresentados os campos interpretados, como participante escolhido, motivo e instrução.

## Organização do código

| Arquivo | Responsabilidade |
| --- | --- |
| [agora.cpp](agora.cpp) | Coordenação do debate, histórico, tratamento de erros e julgamento. |
| [agoraPrompts.cpp](agoraPrompts.cpp) e [agoraPrompts.hpp](agoraPrompts.hpp) | Instruções dos participantes, consultas e análise das fontes. |
| [agoraResearch.cpp](agoraResearch.cpp) e [agoraResearch.hpp](agoraResearch.hpp) | Busca, seleção, coleta e síntese de evidências. |
| [agoraStream.cpp](agoraStream.cpp) e [agoraStream.hpp](agoraStream.hpp) | Publicação progressiva das respostas geradas. |
| [agoraTerminal.cpp](agoraTerminal.cpp) e [agoraTerminal.hpp](agoraTerminal.hpp) | Registro e apresentação da discussão na janela de terminal. |

## Limites e cuidados de interpretação

- O tópico recebido pela ferramenta é produzido na chamada do agente. Ele pode conter contexto e não ser uma transcrição literal da mensagem do usuário.
- Os participantes compartilham histórico e instruções. Suas respostas não são revisões independentes no sentido humano.
- Modelos podem errar, interpretar fontes incorretamente ou concluir sem evidência suficiente. Confira as fontes quando a resposta exigir precisão.
- O tempo do debate depende dos modelos, do carregamento no servidor, da pesquisa web e da duração de cada resposta.

[Voltar ao README principal](../../../../../../../README.md)
