#include "src/agent/internal_tools/internalTools.h"
#include "definitions.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <string>
#ifndef _WIN32
#include <sys/wait.h>
#endif
#include <unistd.h>

namespace fs = std::filesystem;

namespace AgentSandboxDocker
{

    struct ExecDockerResult
    {
        bool ok = false;
        int exit_code = -1;
        bool timed_out = false;
        std::string workspace_path;
        std::string output;
        std::string error;
    };

    namespace
    {

        std::string shell_quote(const std::string &input)
        {
            std::string out = "'";
            for (char c : input)
            {
                if (c == '\'')
                {
                    out += "'\\''";
                }
                else
                {
                    out += c;
                }
            }
            out += "'";
            return out;
        }

        std::string trim_copy(const std::string &s)
        {
            const auto start = s.find_first_not_of(" \t\r\n");
            if (start == std::string::npos)
                return {};
            const auto end = s.find_last_not_of(" \t\r\n");
            return s.substr(start, end - start + 1);
        }

    } // namespace

    ExecDockerResult exec_docker(
        const std::string &command,
        int timeout_sec = 120,
        const fs::path &compose_dir = fs::path("src/agent/internal_tools/impl/sandbox/docker"))
    {
        ExecDockerResult res;

        try
        {
            if (trim_copy(command).empty())
            {
                res.error = "Comando vazio para exec_docker.";
                return res;
            }

            const fs::path ws_path = fs::weakly_canonical(Definitions::ensure_workspace());
            res.workspace_path = ws_path.string();

            const fs::path compose_file = fs::weakly_canonical(compose_dir / "docker-compose.yml");
            if (!fs::exists(compose_file))
            {
                res.error = "docker-compose.yml nao encontrado em: " + compose_file.string();
                return res;
            }

            const int safe_timeout = (timeout_sec > 0) ? std::clamp(timeout_sec, 5, 600) : 120;
            const int outer_timeout = safe_timeout + 15;

            std::ostringstream cmd;
            cmd << "timeout --foreground -k 5 " << outer_timeout << " "
#ifndef _WIN32
                << "env HOST_UID=" << ::getuid() << " "
                << "HOST_GID=" << ::getgid() << " "
#else
                << "env HOST_UID=1000 "
                << "HOST_GID=1000 "
#endif
                << "AGENT_WORKSPACE_DIR=" << shell_quote(ws_path.string()) << " "
                << "docker compose --env-file " << shell_quote((compose_file.parent_path() / "docker.env").string()) << " "
                << "-f " << shell_quote(compose_file.string()) << " "
#ifndef _WIN32
                << "exec -T -u " << ::getuid() << ":" << ::getgid() << " -w /workspace "
#else
                << "exec -T -u 1000:1000 -w /workspace "
#endif
                << "sandbox timeout -k 5 " << safe_timeout << " "
                << "bash -c " << shell_quote(
                    "if [ \"$SANDBOX_TERMINAL\" != 1 ]; then echo 'Terminal desabilitado em docker.env' >&2; exit 126; fi\n" + command) << " 2>&1";

            FILE *pipe = ::popen(cmd.str().c_str(), "r");
            if (!pipe)
            {
                res.error = "Falha ao abrir pipe para docker compose exec.";
                return res;
            }

            std::array<char, 4096> buf{};
            while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr)
            {
                res.output += buf.data();
            }

            const int status = ::pclose(pipe);
            if (status == -1)
            {
                res.error = "Falha ao obter status do processo em pclose.";
                return res;
            }

#ifndef _WIN32
            if (WIFEXITED(status))
            {
                res.exit_code = WEXITSTATUS(status);
                res.timed_out = (res.exit_code == 124);
            }
            else if (WIFSIGNALED(status))
            {
                res.exit_code = 128 + WTERMSIG(status);
            }
#else
            res.exit_code = status;
            res.timed_out = (res.exit_code == 124);
#endif

            res.ok = (!res.timed_out && res.exit_code == 0);
            return res;
        }
        catch (const std::exception &ex)
        {
            res.error = ex.what();
            return res;
        }
    }

} // namespace AgentSandboxDocker

ToolResult InternalTools::execDocker(const std::string &arguments)
{
    std::string command;
    int timeout_sec = 120;

    try
    {
        if (!arguments.empty())
        {
            const auto args = nlohmann::json::parse(arguments);
            if (args.contains("command") && args["command"].is_string())
            {
                command = args["command"].get<std::string>();
            }
            if (args.contains("timeout_sec") && args["timeout_sec"].is_number_integer())
            {
                timeout_sec = args["timeout_sec"].get<int>();
            }
        }
    }
    catch (const std::exception &ex)
    {
        return ToolResult{false, "", std::string("JSON invalido em execDocker: ") + ex.what()};
    }

    const auto r = AgentSandboxDocker::exec_docker(command, timeout_sec);
    nlohmann::json payload = {
        {"ok", r.ok},
        {"exit_code", r.exit_code},
        {"timed_out", r.timed_out},
        {"workspace_path", r.workspace_path},
        {"output", r.output}};
    return ToolResult{r.ok, payload.dump(), r.error};
}