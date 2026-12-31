#include "src/agent/internal_tools/internalTools.h"
#include "definitions.h"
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

    struct InitDockerResult
    {
        bool ok = false;
        int exit_code = -1;
        std::string container_id;
        std::string workspace_path;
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

        std::pair<int, std::string> run_cmd_capture(const std::string &cmd)
        {
            std::string output;
            FILE *pipe = ::popen(cmd.c_str(), "r");
            if (!pipe)
            {
                return {-1, "Falha ao abrir pipe para executar comando Docker."};
            }

            std::array<char, 4096> buf{};
            while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr)
            {
                output += buf.data();
            }

            const int status = ::pclose(pipe);
            int code = -1;
#ifndef _WIN32
            if (WIFEXITED(status))
            {
                code = WEXITSTATUS(status);
            }
            else if (WIFSIGNALED(status))
            {
                code = 128 + WTERMSIG(status);
            }
#else
            code = (status == -1) ? -1 : status;
#endif
            return {code, output};
        }

    } // namespace

    InitDockerResult init_docker(const fs::path &compose_dir = fs::path("src/agent/internal_tools/impl/sandbox/docker"))
    {
        InitDockerResult res;

        try
        {
            // Garante que o espelho aponta exclusivamente para a workspace do definitions.h
            const fs::path ws_path = fs::weakly_canonical(Definitions::ensure_workspace());
            res.workspace_path = ws_path.string();

            const fs::path compose_file = fs::weakly_canonical(compose_dir / "docker-compose.yml");
            if (!fs::exists(compose_file))
            {
                res.error = "docker-compose.yml nao encontrado em: " + compose_file.string();
                return res;
            }

            std::ostringstream up_cmd;
#ifndef _WIN32
            up_cmd << "HOST_UID=" << ::getuid() << " "
                   << "HOST_GID=" << ::getgid() << " ";
#else
            up_cmd << "HOST_UID=1000 "
                   << "HOST_GID=1000 ";
#endif
            up_cmd << "AGENT_WORKSPACE_DIR=" << shell_quote(ws_path.string()) << " "
                   << "docker compose --env-file " << shell_quote((compose_file.parent_path() / "docker.env").string()) << " "
                   << "-f " << shell_quote(compose_file.string()) << " "
                   << "up -d --build --wait 2>&1";

            const auto [up_code, up_out] = run_cmd_capture(up_cmd.str());
            res.exit_code = up_code;
            if (up_code != 0)
            {
                res.error = trim_copy(up_out);
                return res;
            }

            const auto [id_code, id_out] = run_cmd_capture(
                "docker ps -q --filter name=^/incube_agent_sandbox$ 2>&1");
            if (id_code != 0)
            {
                res.error = "Container subiu, mas falhou ao obter o ID: " + trim_copy(id_out);
                return res;
            }

            res.container_id = trim_copy(id_out);
            if (res.container_id.empty())
            {
                res.error = "Container incube_agent_sandbox nao encontrado apos up.";
                return res;
            }

            res.ok = true;
            return res;
        }
        catch (const std::exception &ex)
        {
            res.error = ex.what();
            return res;
        }
    }

} // namespace AgentSandboxDocker

ToolResult InternalTools::initDocker(const std::string & /*arguments*/)
{
    const auto r = AgentSandboxDocker::init_docker();
    nlohmann::json payload = {
        {"ok", r.ok},
        {"exit_code", r.exit_code},
        {"container_id", r.container_id},
        {"workspace_path", r.workspace_path}};
    return ToolResult{r.ok, payload.dump(), r.error};
}