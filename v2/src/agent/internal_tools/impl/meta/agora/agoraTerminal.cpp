#include "agoraTerminal.hpp"

#include "src/logging/logger.h"
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
    std::mutex mutexRegistro;
    std::filesystem::path arquivoAtual;
    std::atomic<bool> existeRegistro{false};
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
        arquivo << "ÁGORA\n\nTÓPICO: " << topico << "\n";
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
    std::lock_guard lock(mutexRegistro);
    if (!existeRegistro)
        return;

    std::ofstream arquivo(arquivoAtual, std::ios::binary | std::ios::app);
    arquivo << texto << '\n';
    if (!arquivo)
        Log::write("ÁGORA", "Falha ao atualizar o registro de leitura.");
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
    std::string conteudo;
    float posicao = 1.0f;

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
                    conteudo.append(buffer, static_cast<std::size_t>(quantidade));
                }
                tela.PostEvent(Event::Custom);
            }
            else
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
        }
    });

    auto sair = Button("Fechar janela", tela.ExitLoopClosure());
    auto interface = Renderer(sair, [&]
    {
        std::string copia;
        {
            std::lock_guard lock(mutexConteudo);
            copia = conteudo;
        }

        // Cada linha é renderizada separadamente para preservar as quebras.
        Elements linhas;
        std::istringstream fluxo(copia);
        std::string linha;
        while (std::getline(fluxo, linha))
            linhas.push_back(linha.empty() ? text(" ") : paragraph(linha));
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
        }) | borderRounded;
    });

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
        return false;
    });

    tela.TrackMouse(true);
    tela.Loop(eventos);
    acompanhamento.request_stop();
    acompanhamento.join();
    return 0;
}
