#pragma once
#include <string>

namespace Prompts
{
    // "question" é sempre a pergunta ORIGINAL do usuário, literal.
    std::string judge_prompt(const std::string &question, const std::string &discussion);
    std::string opponent_prompt(const std::string &question, const std::string &discussion);
    std::string defense_prompt(const std::string &question, const std::string &discussion);
    std::string researcher_prompt(const std::string &question, const std::string &discussion);
    std::string socrates_prompt(const std::string &question, const std::string &discussion);
    std::string aristotle_prompt(const std::string &question, const std::string &discussion);
    std::string schopenhauer_prompt(const std::string &question, const std::string &discussion);

    std::string moderator_prompt(
        const std::string &question,
        const std::string &discussion);

    std::string search_prompt(const std::string &request);

    std::string rank_sources_prompt(const std::string &request, const std::string &results);

    std::string summarize_search_prompt(
        const std::string &request,
        const std::string &sources,
        const std::string &content);
}
