#include "router.h"

Router::Router(InternalTools &tools)
    : tools(tools)
{
}

bool Router::isToolInventoryRequest(std::string_view prompt)
{
    const auto first = prompt.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return false;

    const auto last = prompt.find_last_not_of(" \t\r\n.?!");
    if (last == std::string_view::npos)
        return false;

    std::string text(prompt.substr(first, last - first + 1));
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c)
                   { return static_cast<char>(std::tolower(c)); });

    return text == "liste todas as suas ferramentas" ||
           text == "liste suas ferramentas" ||
           text == "quais são as suas ferramentas" ||
           text == "quais são suas ferramentas";
}

void Router::select(ModelRole role, std::string_view thinking)
{
    agent.model = role;
    agent.thinking = supportsThinkingLevel(getModel(role).think_tags, thinking) ? thinking : "off";
}

// =========================================================
// Forca o pensmento a partir de mensagens contidas no texto
// =========================================================
void Router::applyHeuristic(const std::string &prompt)
{
    select(ModelRole::Agent, "off");

    std::string texto = prompt;

    std::transform(
        texto.begin(),
        texto.end(),
        texto.begin(),
        [](unsigned char c)
        {
            return static_cast<char>(std::tolower(c));
        });

    int maiorPeso = 0;

    for (const auto &termo : busca)
    {
        if (texto.find(termo.term) != std::string::npos)
        {
            maiorPeso = std::max(maiorPeso, termo.weight);
        }
    }

    if (maiorPeso >= 6)
    {
        select(ModelRole::Think, maiorPeso >= 8 ? "max" : "high");
    }
    else if (maiorPeso >= 4)
    {
        select(ModelRole::Think, "off");
    }
    else if (maiorPeso >= 2)
    {
        select(ModelRole::Agent, maiorPeso == 3 ? "medium" : "low");
    }
}

// =============================================================
// Decide a rota de pensamento a partir do usuario
// =============================================================
std::pair<bool, std::string> Router::routeDecide(const std::string &prompt)
{
    std::string texto = prompt;

    if (prompt.find("/fast") != std::string::npos)
    {
        select(ModelRole::Agent, "off");

        texto.erase(0, 5);

        return {true, texto};
    }
    if (prompt.find("/think") != std::string::npos)
    {
        select(ModelRole::Think, "high");

        texto.erase(0, 6);

        return {true, texto};
    }
    if (prompt.find("/Coder") != std::string::npos)
    {
        select(ModelRole::Coder, "high");

        texto.erase(0, 6);

        return {true, texto};
    }
    if (prompt.find("/audio") != std::string::npos)
    {
        agent.audio = !agent.audio;

        texto.erase(0, 6);

        if (texto.empty())
            return {false, ""};
    }

    auto toggleTool = [&](const std::string &cmd, bool enable) -> bool
    {
        if (prompt.rfind(cmd, 0) != 0)
            return false;

        std::string name = prompt.substr(cmd.size());
        name.erase(0, name.find_first_not_of(" \t\r\n"));
        name.erase(name.find_last_not_of(" \t\r\n") + 1);

        if (!name.empty())
            tools.setToolEnabled(name, enable);

        return true;
    };

    if (toggleTool("/disable ", false) || toggleTool("/enable ", true))
        return {false, ""};

    return {false, texto};
}

void Router::decideThink(const std::string &prompt)
{
    ToolResult result = tools.execute(
                                 ToolCaller::System,
                                 "decide_think",
                                 prompt)
                            .get();

    if (!result.success)
        return; // Preserva a decisão heurística.

    try
    {
        const auto decision = json::parse(result.output);
        const auto role = chatModelRole(decision.at("model").get<std::string>());
        const auto thinking = decision.at("thinking").get<std::string>();
        if (role && supportsThinkingLevel(getModel(*role).think_tags, thinking))
            select(*role, thinking);
    }
    catch (const json::exception &)
    {
        // Mantém a decisão heurística.
    }
}
// ==============================================================
// Rota de orquestracao
// ==============================================================
std::tuple<ModelRole, std::string, bool, std::string> Router::route(
    const RequestRoute &request)
{
    auto [select, texto] = routeDecide(request.prompt);

    if (texto.find_first_not_of(" \t\r\n") == std::string::npos)
        return {agent.model, agent.thinking, agent.audio, ""};

    // Comando explícito tem prioridade.
    if (select)
        return {agent.model, agent.thinking, agent.audio, texto};

    if (!request.model.empty())
    {
        const auto role = chatModelRole(request.model);
        if (!role)
            throw std::invalid_argument("Modelo de chat desconhecido");

        const auto thinking = request.cognition.empty() ? std::string("off") : request.cognition;

        if (!supportsThinkingLevel(getModel(*role).think_tags, thinking))
            throw std::invalid_argument("Nível de raciocínio incompatível com o modelo selecionado");

        return {*role, thinking, agent.audio, texto};
    }

    // Classificação heurística inicial.
    applyHeuristic(texto);
    if (isToolInventoryRequest(texto))
        return {agent.model, agent.thinking, agent.audio, texto};

    // Classificação semântica quando a heurística
    // não selecionou o modelo Think.
    if (agent.model == ModelRole::Agent)
    {
        decideThink(texto);
    }

    return {agent.model, agent.thinking, agent.audio, texto};
}
