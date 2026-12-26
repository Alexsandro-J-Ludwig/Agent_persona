# Regras deste projeto

**NÃO EDITAR O QUE NÃO PRECISA.**

- Para pedidos de análise, diagnóstico ou explicação, leia os arquivos e apresente o resultado. Edite somente quando o usuário pedir ou autorizar a correção.
- Ao implementar uma mudança, altere apenas os trechos necessários para cumprir o pedido. Preserve a estrutura, os nomes, a formatação, os comentários e as alterações locais que estiverem fora do escopo.
- Respeite os contratos existentes e a arquitetura do projeto. Se a tarefa exigir mudar algum contrato, explique ao usuário por que a mudança é necessária, quais partes ela afeta e alinhe a decisão com ele antes de editar.
- Evite refatorações, renomeações, reorganizações e formatação em massa por conveniência. Se a correção exigir ampliar o escopo, explique por quê e peça autorização antes de ampliar.
- Revise o diff antes de concluir e retire as mudanças desnecessárias que você mesmo fez. Preserve as alterações preexistentes do usuário.
- Todas as ferramentas disponíveis ao modelo, inclusive as novas, devem compartilhar o orçamento de tokens da rodada ao enviar resultados ao histórico. Use o fluxo central de `ToolHistory`, preserve o resultado integral para a interface e mantenha o acesso aos trechos omitidos.
