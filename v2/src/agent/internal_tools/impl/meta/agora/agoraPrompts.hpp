#pragma once

#include <string>

// Instruções dos participantes e das etapas de pesquisa da Ágora.
namespace Prompts
{
    std::string judge_prompt(const std::string &discussion);
    std::string opponent_prompt(const std::string &discussion);
    std::string defense_prompt(const std::string &discussion);
    std::string researcher_prompt(const std::string &discussion);
    std::string socrates_prompt(const std::string &discussion);
    std::string aristotle_prompt(const std::string &discussion);
    std::string schopenhauer_prompt(const std::string &discussion);
    std::string moderator_prompt(const std::string &discussion, int currentRound, int maxRounds);
    std::string search_prompt(const std::string &request);
    std::string summarize_search_prompt(const std::string &request, const std::string &sources, const std::string &content);
}
