#include "agoraTerminal.hpp"

#include "src/logging/logger.h"
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/node.hpp>
#include <ftxui/screen/screen.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <src/markdown/markdownFtxui.h>
#include <json.hpp>
#include <vector>

#ifdef _WIN32
#if defined(_WIN32)
#include <windows.h>
#endif
#endif

namespace
{
    std::mutex mutexRegistro;
    std::filesystem::path arquivoAtual;
    std::atomic<bool> existeRegistro{false};

    // Remove apenas a cor do texto renderizado, sem alterar o Markdown compartilhado.
    class TextoSemCor : public ftxui::Node
    {
    public:
        explicit TextoSemCor(ftxui::Element conteudo)
            : Node(ftxui::Elements{std::move(conteudo)}) {}

        void ComputeRequirement() override
        {
            Node::ComputeRequirement();
            requirement_ = children_[0]->requirement();
        }

        void SetBox(ftxui::Box caixa) override
        {
            Node::SetBox(caixa);
            children_[0]->SetBox(caixa);
        }

        void Render(ftxui::Screen &tela) override
        {
            Node::Render(tela);
            for (int y = std::max(0, box_.y_min); y <= std::min(box_.y_max, tela.dimy() - 1); ++y)
                for (int x = std::max(0, box_.x_min); x <= std::min(box_.x_max, tela.dimx() - 1); ++x)
                    tela.CellAt(x, y).foreground_color = ftxui::Color::Default;
        }
    };

    // Cada evento ocupa uma linha, preservando quebras e caracteres dos fragmentos.
    void gravarEvento(const nlohmann::json &evento)
    {
        std::lock_guard lock(mutexRegistro);
        if (!existeRegistro)
            return;

        std::ofstream arquivo(arquivoAtual, std::ios::binary | std::ios::app);
        arquivo << evento.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
        if (!arquivo)
            Log::write("ÁGORA", "Falha ao atualizar o registro de leitura.");
    }
}

void AgoraTerminal::iniciar(const std::string &topico)
{
    try
    {
        std::lock_guard lock(mutexRegistro);
        const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
        arquivoAtual = std::filesystem::temp_directory_path() /
                       ("incube-agora-" + std::to_string(id) + ".txt");
        std::ofstream arquivo(arquivoAtual, std::ios::binary | std::ios::trunc);
        arquivo << nlohmann::json({{"tipo", "texto"}, {"texto", "TÓPICO: " + topico}}).dump(
                       -1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
        arquivo.flush();
        existeRegistro = arquivo.good();
    }
    catch (const std::exception &e)
    {
        existeRegistro = false;
        Log::write("ÁGORA", std::string("Falha ao criar registro de leitura: ") + e.what());
    }
}

void AgoraTerminal::registrar(const std::string &texto)
{
    gravarEvento({{"tipo", "texto"}, {"texto", texto}});
}

void AgoraTerminal::iniciarFala(const std::string &participante)
{
    gravarEvento({{"tipo", "inicio"}, {"participante", participante}});
}

void AgoraTerminal::registrarFragmento(const std::string &fragmento)
{
    gravarEvento({{"tipo", "fragmento"}, {"texto", fragmento}});
}

void AgoraTerminal::terminarFala()
{
    gravarEvento({{"tipo", "fim"}});
}

void AgoraTerminal::encerrar()
{
    registrar("\n--- Discussão encerrada ---\n");
}

bool AgoraTerminal::disponivel()
{
    return existeRegistro.load();
}

bool AgoraTerminal::abrir()
{
    std::lock_guard lock(mutexRegistro);
    if (!existeRegistro)
        return false;

#ifdef _WIN32
    wchar_t executavel[32768];
    if (!GetModuleFileNameW(nullptr, executavel, 32768))
        return false;

    std::wstring comando = L"\"" + std::wstring(executavel) +
                           L"\" --agora-leitor \"" + arquivoAtual.wstring() + L"\"";
    STARTUPINFOW inicio{};
    inicio.cb = sizeof(inicio);
    PROCESS_INFORMATION processo{};
    if (!CreateProcessW(executavel, comando.data(), nullptr, nullptr, FALSE,
                        CREATE_NEW_CONSOLE, nullptr, nullptr, &inicio, &processo))
    {
        Log::write("ÁGORA", "Não foi possível abrir o terminal de leitura.");
        return false;
    }
    CloseHandle(processo.hThread);
    CloseHandle(processo.hProcess);
    return true;
#else
    Log::write("ÁGORA", "A abertura da janela da Ágora está disponível no Windows.");
    return false;
#endif
}

int AgoraTerminal::executarLeitor(const std::string &caminho)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleW(L"Ágora - discussão");
#endif
    std::ifstream arquivo(std::filesystem::path(caminho), std::ios::binary);
    if (!arquivo)
    {
        std::cerr << "Não foi possível abrir o registro da Ágora.\n";
        return 1;
    }

    using namespace ftxui;

    auto tela = ScreenInteractive::Fullscreen();
    std::mutex mutexConteudo;
    std::string pendentes;
    float posicao = 1.0f;

    struct Mensagem
    {
        std::string participante;
        MarkdownRenderer markdown;
    };
    std::vector<Mensagem> mensagens;

    // A leitura ocorre em outra thread para manter a interface responsiva.
    std::jthread acompanhamento([&](std::stop_token parada)
                                {
        while (!parada.stop_requested())
        {
            char buffer[4096];
            arquivo.read(buffer, sizeof(buffer));
            const auto quantidade = arquivo.gcount();
            arquivo.clear();

            if (quantidade > 0)
            {
                {
                    std::lock_guard lock(mutexConteudo);
                    pendentes.append(buffer, static_cast<std::size_t>(quantidade));
                }
                tela.PostEvent(Event::Custom);
            }
            else
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
        } });

    auto sair = Button("Fechar janela", tela.ExitLoopClosure());
    auto interface = Renderer(sair, [&]
                              {
        std::string eventosCompletos;
        {
            std::lock_guard lock(mutexConteudo);
            const auto fim = pendentes.find_last_of('\n');
            if (fim != std::string::npos)
            {
                eventosCompletos = pendentes.substr(0, fim + 1);
                pendentes.erase(0, fim + 1);
            }
        }

        // Os eventos são aplicados na thread da interface, em ordem de chegada.
        std::istringstream fluxo(eventosCompletos);
        std::string linha;
        while (std::getline(fluxo, linha))
        {
            const auto evento = nlohmann::json::parse(linha, nullptr, false);
            if (!evento.is_object())
                continue;
            const auto tipo = evento.value("tipo", "");
            if (tipo == "inicio")
            {
                mensagens.emplace_back();
                mensagens.back().participante = evento.value("participante", "");
            }
            else if (tipo == "texto")
            {
                mensagens.emplace_back();
                mensagens.back().markdown.append(evento.value("texto", ""));
                mensagens.back().markdown.finish();
            }
            else if (tipo == "fragmento" && !mensagens.empty())
                mensagens.back().markdown.append(evento.value("texto", ""));
            else if (tipo == "fim" && !mensagens.empty())
                mensagens.back().markdown.finish();
        }

        const auto nomeCor = [](const std::string &nome) -> std::pair<std::string, Color>
        {
            if (nome.starts_with("judge")) return std::pair{std::string("Juiz"), Color::RedLight};
            if (nome.starts_with("moderator")) return std::pair{std::string("Moderador"), Color(255, 165, 0)};
            if (nome.starts_with("defense")) return std::pair{std::string("Defesa"), Color::BlueLight};
            if (nome.starts_with("opponent")) return std::pair{std::string("Oposição"), Color::Magenta};
            if (nome.starts_with("researcher")) return std::pair{std::string("Pesquisador"), Color::Cyan};
            if (nome.starts_with("socrates")) return std::pair{std::string("Sócrates"), Color::GreenLight};
            if (nome.starts_with("aristotle")) return std::pair{std::string("Aristóteles"), Color::Yellow};
            if (nome.starts_with("schopenhauer")) return std::pair{std::string("Schopenhauer"), Color::MagentaLight};
            return std::pair{nome, Color::Default};
        };

        Elements linhas;
        for (const auto &mensagem : mensagens)
        {
            if (!linhas.empty())
                linhas.push_back(text(""));
            if (!mensagem.participante.empty())
            {
                const auto [nome, cor] = nomeCor(mensagem.participante);
                const auto separador = mensagem.participante.find(" — ");
                const auto sufixo = separador == std::string::npos ? "" : mensagem.participante.substr(separador);
                linhas.push_back(hbox({text(nome) | bold | color(cor), text(sufixo)}));
            }
            linhas.push_back(std::make_shared<TextoSemCor>(
                terminal_markdown::render(mensagem.markdown.document())));
        }
        if (linhas.empty())
            linhas.push_back(text("Aguardando a discussão..."));

        return vbox({
            text(" ÁGORA — DISCUSSÃO ") | bold | center,
            separator(),
            vbox(std::move(linhas)) | focusPositionRelative(0.0f, posicao) |
                vscroll_indicator | yframe | flex,
            separator(),
            text("Setas, Page Up/Down ou roda do mouse: rolar | Q: fechar"),
            sair->Render() | center,
        }) | borderRounded; });

    auto eventos = CatchEvent(interface, [&](Event evento)
                              {
        if (evento == Event::Character('q') || evento == Event::Character('Q') ||
            evento == Event::Escape)
        {
            tela.Exit();
            return true;
        }
        if (evento == Event::ArrowUp || evento == Event::PageUp ||
            (evento.is_mouse() && evento.mouse().button == Mouse::WheelUp))
        {
            posicao = std::max(0.0f, posicao - 0.05f);
            return true;
        }
        if (evento == Event::ArrowDown || evento == Event::PageDown ||
            (evento.is_mouse() && evento.mouse().button == Mouse::WheelDown))
        {
            posicao = std::min(1.0f, posicao + 0.05f);
            return true;
        }
        if (evento == Event::Home)
        {
            posicao = 0.0f;
            return true;
        }
        if (evento == Event::End)
        {
            posicao = 1.0f;
            return true;
        }
        return false; });

    tela.TrackMouse(true);
    tela.Loop(eventos);
    acompanhamento.request_stop();
    acompanhamento.join();
    return 0;
}
