#pragma once

inline constexpr const char *chatControlsScript = R"Javascript(
window.addEventListener('DOMContentLoaded', () => {
    const view = window.chatView;
    const sidebar = document.querySelector('.sidebar-content');
    const errors = document.getElementById('inputError');
    const send = document.getElementById('sendBtn');
    const container = document.getElementById('messagesContainer');
    const welcome = document.getElementById('welcomeMessage');
    if (!view || !sidebar || !errors || !send || !container || !welcome)
        return;

    let newChat = document.getElementById('newChatBtn');
    if (!newChat) {
        newChat = document.createElement('button');
        newChat.type = 'button';
        newChat.className = 'chat-item';
        newChat.textContent = 'Novo chat';
        newChat.addEventListener('click', () => window.onNewChat());
        sidebar.appendChild(newChat);
    }
    let list = document.getElementById('chatsList');
    if (!list) {
        list = document.createElement('div');
        list.className = 'chat-list';
        sidebar.appendChild(list);
    }

    function showError(error) {
        errors.textContent = typeof error === 'string' ? error : (error?.message || 'Falha no controle do chat.');
    }

    const stop = document.createElement('button');
    stop.type = 'button';
    stop.className = send.className;
    stop.textContent = 'Parar';
    stop.hidden = true;
    send.before(stop);
    stop.addEventListener('click', async () => {
        stop.disabled = true;
        try {
            await window.chatControl('stop');
        } catch (error) {
            showError(error);
            stop.disabled = false;
        }
    });

    async function refreshChats() {
        try {
            const chats = await window.chatControl('list');
            if (typeof renderChatsList === 'function') {
                renderChatsList(chats);
                return;
            }
            list.replaceChildren();
            for (const chat of chats) {
                const button = document.createElement('button');
                button.type = 'button';
                button.className = 'chat-item';
                button.textContent = chat.title || 'Sem título';
                button.addEventListener('click', () => window.onChatSelect(chat.id));
                list.appendChild(button);
            }
        } catch (error) {
            showError(error);
        }
    }

    async function switchChat(action, id) {
        if (send.disabled)
            return;

        send.disabled = true;
        errors.textContent = '';
        try {
            const history = await window.chatControl(action, id);
            view.receive(['finishToolGroup']);
            view.receive(['stopThinking']);
            view.receive(['setStatus', '']);
            document.getElementById('speechCaption')?.replaceChildren();
            if (typeof messages !== 'undefined' && messages instanceof Map)
                messages.clear();
            container.replaceChildren(welcome);
            welcome.hidden = false;
            container.classList.add('initial');
            document.getElementById('inputContainer')?.classList.add('centered');
            document.getElementById('inputWrapper')?.classList.add('centered');

            history.forEach((message, index) => {
                view.receive(['addMessage', 'saved-' + index, message.role, message.content, false]);
            });
        } catch (error) {
            showError(error);
        } finally {
            send.disabled = false;
        }
    }

    window.onNewChat = () => switchChat('new', 0);
    window.onChatSelect = id => switchChat('open', Number(id));
    const receive = view.receive.bind(view);
    view.receive = event => {
        receive(event);
        if (event[0] === 'startThinking') {
            stop.disabled = false;
            stop.hidden = false;
        } else if (event[0] === 'stopThinking') {
            stop.hidden = true;
            refreshChats();
        }
    };
    refreshChats();
});
)Javascript";
