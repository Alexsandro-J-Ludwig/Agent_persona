#include "internalTools.h"
#include "agoraPrompts.hpp"
#include "agoraResearch.hpp"
#include "agoraTerminal.hpp"
#include "agoraStream.hpp"
#include "src/logging/logger.h"

namespace
{
    bool isBlank(const std::string &s)
    {
        return std::all_of(s.begin(), s.end(), [](unsigned char c)
                           { return std::isspace(c); });
    }
}

/* =============== ÁGORA ==================
Uma ferramenta criada para o agente fornecer uma resposta
debatida com várias instâncias de si mesmo.
Com capacidade de defender, se opor, pesquisar, julgar e filosofar
entre si sobre um tópico específico.

(dev): particularmente falando, é uma das minhas ferramentas
preferidas e consigo facilmente imaginar uma mesa de bar onde, por
algum motivo e uma quebra na barreira do espaço-tempo, Sócrates e
Schopenhauer estão junto a um opositor, um defensor, um pesquisador
e um juiz, quase caindo no soco.
*/

ToolResult InternalTools::agora(const std::string &arguments)
{
    constexpr int maxRounds = 32;
    constexpr int maxEmptyRounds = 3;
    constexpr int maxErrorRounds = 3;

    int currentRound = 0;
    int currentEmptyRound = 0;
    int currentErrorRound = 0;
    bool defenseHeard = false;
    bool opponentHeard = false;

    std::string discussion;
    std::string judgeVeredict;
    std::string moderatorFeedback;

    try
    {
        const auto args = json::parse(arguments);

        if (!args.is_object() ||
            !args.contains("topic") ||
            !args.at("topic").is_string())
        {
            return {
                false,
                "",
                "O argumento 'topic' é obrigatório."};
        }

        const std::string topic =
            args.at("topic").get<std::string>();

        if (isBlank(topic))
        {
            return {
                false,
                "",
                "O tópico da Ágora não pode estar vazio."};
        }

        AgoraTerminal::iniciar(topic);
        // Garante que a janela registre o encerramento em qualquer retorno.
        struct EncerramentoTerminal
        {
            ~EncerramentoTerminal() { AgoraTerminal::encerrar(); }
        } encerramentoTerminal;

        // O agente conduz a discussão. O juiz usa o modelo Think.
        const auto model = getModel(ModelRole::Agent);

        discussion = std::format(
            "TÓPICO ORIGINAL:\n{}\n\n"
            "HISTÓRICO DA DISCUSSÃO:\n",
            topic);

        Log::write(
            "ÁGORA",
            "Ágora iniciada. Tópico: " + topic);

        /*
- Executa o julgamento final.
- Pode ser chamado pelo moderador ou pelo limite de rodadas.
         */
        auto conclude = [&](const std::string &reason) -> ToolResult
        {
            Log::write(
                "ÁGORA",
                "[JUDGE] Convocado. Motivo: " + reason);

            for (int attempt = 0; attempt < maxErrorRounds; ++attempt)
            {
                try
                {
                    const std::string verdict = gerarFalaAgora(
                        llama, getModel(ModelRole::Think), Prompts::judge_prompt(topic, judgeVeredict), "judge", "high");

                    if (isBlank(verdict))
                    {
                        Log::write(
                            "ÁGORA",
                            "[JUDGE] Veredito vazio. Tentando novamente.");

                        continue;
                    }

                    Log::write(
                        "ÁGORA",
                        "[JUDGE] Veredito:\n" + verdict);

                    Log::write(
                        "ÁGORA",
                        std::format(
                            "Discussão encerrada após {} rodadas.",
                            currentRound));

                    return {
                        true,
                        std::format(
                            "TÓPICO:\n{}\n\n"
                            "RODADAS: {}\n\n"
                            "MOTIVO DO ENCERRAMENTO:\n{}\n\n"
                            "VEREDITO DA ÁGORA:\n{}",
                            topic,
                            currentRound,
                            reason,
                            verdict),
                        ""};
                }
                catch (const std::exception &e)
                {
                    Log::write(
                        "ÁGORA",
                        std::string("[JUDGE] Erro: ") + e.what());
                }
            }

            return {
                false,
                discussion,
                "O juiz não conseguiu emitir um veredito."};
        };

        /*
- Loop principal da discussão.
         *
- Apenas participações válidas incrementam currentRound.
- Erros de geração não consomem uma rodada.
         */
        while (currentRound < maxRounds)
        {
            std::string nextSpeaker;
            std::string reason;
            std::string instruction;
            std::string researchEvidence;

            try
            {
                std::string moderatorContext = discussion;

                if (!moderatorFeedback.empty())
                {
                    moderatorContext += std::format(
                        "\n\nFEEDBACK DO SISTEMA:\n{}\n",
                        moderatorFeedback);
                }

                // ================= MODERADOR =================

                Log::write(
                    "ÁGORA",
                    std::format(
                        "[MODERATOR] Selecionando participante "
                        "para a rodada {}/{}.",
                        currentRound + 1,
                        maxRounds));

                // O moderador responde em JSON para a lógica interna da Ágora.
                const std::string response = Llama::content(
                    llama.generate(
                        model,
                        Prompts::moderator_prompt(topic, moderatorContext)));

                // Verifica respostas vazias.
                if (isBlank(response))
                {
                    ++currentEmptyRound;

                    moderatorFeedback =
                        "Sua resposta anterior estava vazia. "
                        "Retorne exclusivamente um JSON válido.";

                    Log::write(
                        "ÁGORA",
                        "[MODERATOR] Resposta vazia.");

                    if (currentEmptyRound >= maxEmptyRounds)
                    {
                        return {
                            false,
                            discussion,
                            "O moderador retornou respostas vazias "
                            "consecutivamente."};
                    }

                    continue;
                }

                currentEmptyRound = 0;

                // Parse sem lançar exceção em caso de JSON inválido.
                const auto jsonResponse =
                    json::parse(response, nullptr, false);

                if (jsonResponse.is_discarded() ||
                    !jsonResponse.is_object() ||
                    !jsonResponse.contains("next_speaker") ||
                    !jsonResponse.contains("reason") ||
                    !jsonResponse.contains("instruction") ||
                    !jsonResponse.at("next_speaker").is_string() ||
                    !jsonResponse.at("reason").is_string() ||
                    !jsonResponse.at("instruction").is_string())
                {
                    throw std::runtime_error(
                        "O moderador retornou um JSON inválido. "
                        "São obrigatórios os campos next_speaker, "
                        "reason e instruction.");
                }

                nextSpeaker =
                    jsonResponse.at("next_speaker").get<std::string>();

                reason =
                    jsonResponse.at("reason").get<std::string>();

                instruction =
                    jsonResponse.at("instruction").get<std::string>();

                // Uma convocação prematura não consome tentativas nem encerra o debate.
                if (nextSpeaker == "judge" && (!defenseHeard || !opponentHeard))
                {
                    nextSpeaker = !defenseHeard ? "defense" : "opponent";
                    reason = "Falta ouvir uma das posições sobre a pergunta original.";
                    instruction = !defenseHeard
                        ? "Formule a tese mais defensável sobre a questão central e justifique seu alcance."
                        : "Examine a tese da defesa e apresente a objeção mais forte à sua justificativa.";
                }

                Log::write(
                    "ÁGORA",
                    std::format(
                        "[MODERATOR] Próximo participante: {}\n"
                        "Motivo: {}\n"
                        "Instrução: {}",
                        nextSpeaker,
                        reason,
                        instruction));
                // Exibe somente os campos já validados, uma vez e em formato legível.
                AgoraTerminal::iniciarFala("moderator");
                AgoraTerminal::registrarFragmento(std::format(
                    "**Próximo participante:** {}\n\n"
                    "**Motivo:** {}\n\n"
                    "**Instrução:** {}",
                    nextSpeaker, reason, instruction));
                AgoraTerminal::terminarFala();

                // ================= JUIZ =================

                if (nextSpeaker == "judge")
                    return conclude(reason);

                // ================= PARTICIPANTES =================

                const std::string participantContext =
                    std::format(
                        "{}\n\n"
                        "INSTRUÇÃO DO MODERADOR PARA ESTE TURNO:\n"
                        "{}\n",
                        discussion,
                        instruction);

                std::string prompt;

                if (nextSpeaker == "defense")
                {
                    prompt =
                        Prompts::defense_prompt(topic, participantContext);
                }
                else if (nextSpeaker == "opponent")
                {
                    prompt =
                        Prompts::opponent_prompt(topic, participantContext);
                }
                else if (nextSpeaker == "researcher")
                {
                    const std::string research = runResearch(
                        this->llama,
                        this,
                        std::format(
                            "Tópico original: {}\n"
                            "Questão a investigar: {}",
                            topic,
                            instruction));

                    researchEvidence = research;

                    prompt = Prompts::researcher_prompt(
                        topic,
                        std::format(
                            "{}\n\n"
                            "EVIDÊNCIAS COLETADAS NA INTERNET:\n{}",
                            participantContext,
                            research));
                }
                else if (nextSpeaker == "socrates")
                {
                    prompt =
                        Prompts::socrates_prompt(topic, participantContext);
                }
                else if (nextSpeaker == "aristotle")
                {
                    prompt =
                        Prompts::aristotle_prompt(topic, participantContext);
                }
                else if (nextSpeaker == "schopenhauer")
                {
                    prompt =
                        Prompts::schopenhauer_prompt(topic, participantContext);
                }
                else
                {
                    throw std::runtime_error(
                        "Participante desconhecido: " + nextSpeaker);
                }

                Log::write(
                    "ÁGORA",
                    std::format(
                        "[{}] Iniciando participação.",
                        nextSpeaker));

                const std::string participantResponse = gerarFalaAgora(
                    llama, model, prompt, nextSpeaker);

                if (isBlank(participantResponse))
                {
                    throw std::runtime_error(
                        "O participante " + nextSpeaker +
                        " retornou uma resposta vazia.");
                }

                // ================= HISTÓRICO =================

                ++currentRound;
                defenseHeard |= nextSpeaker == "defense";
                opponentHeard |= nextSpeaker == "opponent";

                // O histórico preserva a ordem das falas sem revelar contadores aos modelos.
                discussion += std::format(
                    "\n========== FALA ==========\n"
                    "PARTICIPANTE: {}\n"
                    "MOTIVO DA CONVOCAÇÃO: {}\n"
                    "INSTRUÇÃO: {}\n"
                    "ARGUMENTO:\n{}\n",
                    nextSpeaker,
                    reason,
                    instruction,
                    participantResponse);

                judgeVeredict += std::format(
                    "\n========== FALA ==========\n"
                    "PARTICIPANTE: {}\n"
                    "ARGUMENTO:\n{}\n",
                    nextSpeaker,
                    participantResponse);

                if (nextSpeaker == "researcher" &&
                    !isBlank(researchEvidence))
                {
                    judgeVeredict += std::format(
                        "\nSÍNTESE DA PESQUISA (NÃO VERIFICADA):\n"
                        "{}\n",
                        researchEvidence);
                }

                Log::write(
                    "ÁGORA",
                    std::format(
                        "[{}] {}\n",
                        nextSpeaker,
                        participantResponse));

                // Uma rodada válida reinicia os contadores.
                currentErrorRound = 0;
                currentEmptyRound = 0;
                moderatorFeedback.clear();
            }
            catch (const std::exception &e)
            {
                ++currentErrorRound;
                AgoraTerminal::registrar(std::string("\n[ERRO] ") + e.what());

                moderatorFeedback = std::format(
                    "A tentativa anterior falhou: {}\n"
                    "Selecione um participante válido e retorne "
                    "exclusivamente o JSON solicitado.",
                    e.what());

                Log::write(
                    "ÁGORA",
                    std::format(
                        "Erro na discussão ({}/{}): {}",
                        currentErrorRound,
                        maxErrorRounds,
                        e.what()));

                if (currentErrorRound >= maxErrorRounds)
                {
                    return {
                        false,
                        discussion,
                        std::string("A Ágora falhou: ") + e.what()};
                }
            }
        }

        // O moderador não encerrou a discussão voluntariamente.
        // O backend força a convocação do juiz.
        return conclude("Limite máximo de rodadas atingido.");
    }
    catch (const std::exception &e)
    {
        Log::write(
            "ÁGORA",
            std::string("Erro fatal: ") + e.what());

        return {
            false,
            discussion,
            std::string("Erro na execução da Ágora: ") + e.what()};
    }
}
