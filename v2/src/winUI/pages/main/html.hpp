#pragma once

#include <string>

#include <src/winUI/pages/main/css.hpp>
#include <src/winUI/pages/main/js.hpp>

inline std::string html()
{
    std::string html = R"HTML(
<!DOCTYPE html>
<html lang="pt-BR">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>IncubeAgent</title>
    <style>
    )HTML";
    html += css;
    html += R"HTML(
    </style>
</head>
<body>
    <aside class="sidebar collapsed" id="sidebar">
        <div class="sidebar-header">
            <button class="brand-btn" id="closeSidebar">Incube Agent</button>
        </div>
        <div class="sidebar-content">
            <button type="button" class="new-chat-btn" id="newChatBtn">Novo chat</button>
            <div class="chat-section">
                <h2 class="chat-section-title">Chats e tarefas</h2>
                <div class="chat-list" id="chatsList"></div>
            </div>
        </div>
    </aside>

    <main class="main-content">
        <button class="open-sidebar-btn" id="openSidebar">Incube Agent</button>
        <div class="messages-container initial" id="messagesContainer">
            <div class="welcome-message" id="welcomeMessage">
                <h1>👋 Bem-vindo!</h1>
            </div>
        </div>
        <div class="input-container centered" id="inputContainer">
            <div class="input-wrapper centered" id="inputWrapper">
                <div class="chat-status">
                    <span id="chatStatus" role="status"></span>
                    <span id="thinkingStatus"></span>
                    <span id="audioStatus">Modo de fala desativado</span>
                </div>
                <p class="speech-caption" id="speechCaption" aria-live="polite"></p>
                <p class="input-error" id="inputError" role="alert"></p>
                <div class="attached-files" id="attachedFiles" hidden></div>
                <div class="input-group">
                    <button class="attach-btn" id="attachBtn" title="Anexar arquivo">+</button>
                    <input type="file" id="fileInput" accept="image/*,.txt,text/plain" multiple>
                    <textarea
                        rows="1"
                        class="message-input"
                        id="messageInput"
                        placeholder="Digite sua mensagem..."
                    ></textarea>
                    <div class="model-picker" id="modelPicker">
                        <button class="model-trigger" id="modelTrigger" type="button" title="Selecionar modelo e cognição">
                            <span id="modelTriggerLabel">Agent - low</span>
                            <span class="model-caret">^</span>
                        </button>
                        <div class="model-popup" id="modelPopup" hidden>
                            <div class="model-popup-section">
                                <span class="model-popup-title">Modelo</span>
                                <div class="model-list" id="modelList">
                                    <button class="model-option" type="button" data-model="Agent">Agent</button>
                                    <button class="model-option" type="button" data-model="Coder">Coder</button>
                                    <button class="model-option" type="button" data-model="Think">Think</button>
                                    <button class="model-option" type="button" data-model="Auto">Auto</button>
                                </div>
                            </div>
                            <div class="model-popup-section" id="cognitionSection">
                                <span class="model-popup-title">Cognição</span>
                                <input type="range" class="cognition-range" id="cognitionRange" min="0" max="4" step="1" value="1">
                                <div class="range-labels" id="rangeLabels"></div>
                            </div>
                            <p class="auto-note" id="autoNote" hidden>Este modo é mais lento por envolver a troca dinâmica de modelos.</p>
                        </div>
                    </div>
                    <button class="send-btn-inner" id="sendBtn" title="Enviar">➤</button>
                </div>
            </div>
        </div>
    </main>

    <script>
    )HTML";
    html += js;
    html += R"HTML(
    </script>
</body>
</html>
)HTML";

    return html;
}