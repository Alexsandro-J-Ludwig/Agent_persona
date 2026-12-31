#pragma once

// clang-format off
inline constexpr const char *js = R"Javascript(
    const sidebar = document.getElementById('sidebar');
    const messagesContainer = document.getElementById('messagesContainer');
    const welcomeMessage = document.getElementById('welcomeMessage');
    const inputContainer = document.getElementById('inputContainer');
    const inputWrapper = document.getElementById('inputWrapper');
    const attachedFilesContainer = document.getElementById('attachedFiles');
    const messageInput = document.getElementById('messageInput');
    const sendBtn = document.getElementById('sendBtn');
    const fileInput = document.getElementById('fileInput');
    const chatStatus = document.getElementById('chatStatus');
    const audioStatus = document.getElementById('audioStatus');
    const thinkingStatus = document.getElementById('thinkingStatus');
    const speechCaption = document.getElementById('speechCaption');
    const inputError = document.getElementById('inputError');

    const messages = new Map();
    let toolGroup = null;
    let thinkingTimer = null;
    let captionTimer = null;
    let audioEnabled = false;
    let attachedFiles = [];
    const pendingMessageImages = [];
    let isGenerating = false;

    // Configuração de modelo e cognição
    const modelLevels = {
        Agent: ['off', 'low', 'medium', 'high', 'max'],
        Coder: ['off', 'low', 'high', 'max'],
        Think: ['off', 'low', 'medium', 'high', 'max']
    };
    function readPreference(key) {
        try {
            return window.localStorage.getItem(key);
        } catch {
            return null;
        }
    }

    function savePreference(key, value) {
        try {
            window.localStorage.setItem(key, value);
        } catch {
            // O seletor mantém o valor em memória se o WebView bloquear o armazenamento.
        }
    }

    let currentModel = readPreference('incube_model') || 'Agent';
    let currentCognition = readPreference('incube_cognition') || 'low';
    if (currentCognition === 'max') currentCognition = 'max';
    let isAutoMode = readPreference('incube_auto') === 'true';
    if (currentModel === 'Think') currentModel = 'Think';
    if (isAutoMode) currentModel = 'Auto';
    if (currentModel !== 'Auto' && !modelLevels[currentModel]) {
        currentModel = 'Agent';
        currentCognition = 'low';
    }
    if (currentModel !== 'Auto' && !modelLevels[currentModel].includes(currentCognition)) {
        currentCognition = modelLevels[currentModel][0];
    }

    const modelTrigger = document.getElementById('modelTrigger');
    const modelTriggerLabel = document.getElementById('modelTriggerLabel');
    const modelPopup = document.getElementById('modelPopup');
    const modelList = document.getElementById('modelList');
    const cognitionSection = document.getElementById('cognitionSection');
    const cognitionRange = document.getElementById('cognitionRange');
    const rangeLabels = document.getElementById('rangeLabels');
    const autoNote = document.getElementById('autoNote');

    function toggleSidebar() {
        sidebar.classList.toggle('collapsed');
    }

    document.getElementById('closeSidebar').addEventListener('click', toggleSidebar);
    document.getElementById('openSidebar').addEventListener('click', toggleSidebar);
    document.getElementById('newChatBtn').addEventListener('click', () => window.onNewChat?.());

    function autoResize() {
        messageInput.style.height = 'auto';
        messageInput.style.height = Math.min(messageInput.scrollHeight, 120) + 'px';
    }

    messageInput.addEventListener('input', autoResize);

    function scrollToEnd() {
        messagesContainer.scrollTop = messagesContainer.scrollHeight;
    }

    function appendToChat(element) {
        welcomeMessage.hidden = true;
        messagesContainer.classList.remove('initial');
        inputContainer.classList.remove('centered');
        inputWrapper.classList.remove('centered');
        messagesContainer.appendChild(element);
        scrollToEnd();
    }

    function markdownElement(node) {
        if (typeof node === 'string')
            return document.createTextNode(node);

        const element = document.createElement(node.tag);
        if (node.start !== undefined)
            element.start = node.start;
        if (node.alignment)
            element.style.textAlign = ['', 'left', 'center', 'right'][node.alignment];
        element.append(...node.children.map(markdownElement));
        return element;
    }

    function scheduleMarkdown(message) {
        if (message.entry?.open === false || message.timer !== undefined)
            return;

        message.timer = setTimeout(async () => {
            message.timer = undefined;
            if (message.entry?.open === false) return;
            const source = message.source;
            const version = (message.requestedVersion ?? 0) + 1;
            message.requestedVersion = version;
            try {
                const tree = await window.parseChatMarkdown(source);
                if (message.entry?.open !== false && version > (message.renderedVersion ?? 0)) {
                    message.content.replaceChildren(markdownElement(tree));
                    message.renderedVersion = version;
                    scrollToEnd();
                }
            } catch {
                if (message.entry?.open !== false && source === message.source)
                    message.content.textContent = source;
            }
        }, 80);
    }

    function addMessage(id, role, text, streaming) {
        finishToolGroup();

        const labels = {
            User: 'Você',
            IA: 'IA',
            Thinking: 'Raciocínio',
            Research: 'Relatório da pesquisa',
            Erro: 'Erro'
        };
        const collapsible = role === 'Research' || role === 'Thinking';
        const entry = document.createElement(collapsible ? 'details' : 'article');
        const label = document.createElement(collapsible ? 'summary' : 'h2');
        const content = document.createElement('div');

        entry.className = role === 'User' ? 'message user' : 'message other';
        entry.classList.toggle('streaming', streaming);
        if (role === 'Research')
            entry.open = true;

        label.className = 'message-label';
        label.textContent = labels[role] ?? role;
        content.className = 'message-text';
        if (role !== 'Thinking')
            content.textContent = text;
        if (role !== 'User' && role !== 'IA') {
            entry.append(label, content);
        } else {
            entry.appendChild(content);
        }
        if (role === 'User' && !String(id).startsWith('saved-')) {
            const images = pendingMessageImages.shift();
            if (images?.length) {
                const previews = document.createElement('div');
                previews.className = 'message-images';
                for (const image of images) {
                    const preview = document.createElement('img');
                    preview.alt = image.name;
                    preview.src = 'data:image/jpeg;base64,' + image.data;
                    preview.addEventListener('click', () => {
                        const popup = window.open();
                        if (popup) {
                            const fullSize = preview.cloneNode();
                            fullSize.style.maxWidth = '100%';
                            popup.document.body.appendChild(fullSize);
                        }
                    });
                    previews.appendChild(preview);
                }
                entry.appendChild(previews);
            }
        }
        const message = { entry, content, source: text };
        if (collapsible) {
            entry.addEventListener('toggle', () => {
                if (entry.open && message.source)
                    scheduleMarkdown(message);
            });
        }
        messages.set(id, message);
        appendToChat(entry);
        if (text)
            scheduleMarkdown(message);
    }

    function appendChunk(id, chunk) {
        const message = messages.get(id);
        if (!message?.entry.classList.contains('streaming'))
            return;

        message.source += chunk;
        scheduleMarkdown(message);
    }

    function finishMessage(id) {
        const message = messages.get(id);
        if (!message)
            return;

        message.entry.classList.remove('streaming');
    }

    function updateTool(id, name, status, path, chunk, finished, output, error) {
        if (!toolGroup) {
            const entry = document.createElement('details');
            const label = document.createElement('summary');
            entry.className = 'message other tool-group streaming';
            label.className = 'message-label';
            label.textContent = 'Ferramentas';
            entry.appendChild(label);
            const tools = new Map();
            entry.addEventListener('toggle', () => {
                if (!entry.open) return;
                for (const tool of tools.values())
                    if (tool.source && !tool.renderedVersion) scheduleMarkdown(tool);
            });
            toolGroup = { entry, label, tools };
            appendToChat(entry);
        }

        let tool = toolGroup.tools.get(id);
        if (!tool) {
            const result = document.createElement('section');
            const title = document.createElement('h3');
            const file = document.createElement('div');
            const preview = document.createElement('pre');
            const content = document.createElement('div');
            content.className = 'message-text';
            preview.style.whiteSpace = 'pre-wrap';
            result.append(title, file, preview, content);
            toolGroup.entry.appendChild(result);
            tool = { entry: toolGroup.entry, title, file, preview, content };
            toolGroup.tools.set(id, tool);
            toolGroup.label.textContent = 'Ferramentas (' + toolGroup.tools.size + ')';
        }
        tool.name = name;
        tool.title.textContent = name + ' [' + status + ']';
        tool.finished = finished;
        if (path)
            tool.file.textContent = path;
        if (chunk)
            tool.preview.append(document.createTextNode(chunk));
        if (!finished) {
            scrollToEnd();
            return;
        }
        const success = status === 'OK';
        tool.source = [
            output && 'Saída\n' + output,
            error && (success ? 'Aviso\n' : 'Erro\n') + error,
            success && !output && 'Sem saída retornada.'
        ].filter(Boolean).join('\n\n');
        if (tool.source)
            scheduleMarkdown(tool);
        scrollToEnd();
    }

    function finishToolGroup() {
        if (toolGroup) {
            for (const tool of toolGroup.tools.values())
                if (!tool.finished)
                    tool.title.textContent = tool.name + ' [Interrompida]';
            toolGroup.entry.classList.remove('streaming');
            toolGroup = null;
        }
    }

    function startThinking() {
        stopThinking();
        const start = performance.now();
        const update = () => {
            const seconds = Math.floor((performance.now() - start) / 1000);
            const minutes = String(Math.floor(seconds / 60)).padStart(2, '0');
            const remainder = String(seconds % 60).padStart(2, '0');
            thinkingStatus.textContent = 'Pensando… ' + minutes + ':' + remainder;
        };
        update();
        thinkingTimer = setInterval(update, 1000);
    }

    function stopThinking() {
        clearInterval(thinkingTimer);
        thinkingTimer = null;
        thinkingStatus.textContent = '';
    }

    function clearSpeechCaption() {
        clearTimeout(captionTimer);
        captionTimer = null;
        speechCaption.textContent = '';
    }

    function setAudioStatus(enabled) {
        audioEnabled = enabled;
        audioStatus.textContent = 'Modo de fala ' + (enabled ? 'ativado' : 'desativado');
        if (!enabled)
            clearSpeechCaption();
    }

    function showSpeechPhrase(phrase) {
        if (!audioEnabled)
            return;

        clearSpeechCaption();
        speechCaption.textContent = phrase;
        captionTimer = setTimeout(clearSpeechCaption, 5000);
    }

    const handlers = new Map(Object.entries({
        addMessage, appendChunk, finishMessage, updateTool, finishToolGroup,
        setStatus: text => { chatStatus.textContent = text; },
        setAudioStatus, startThinking, stopThinking, showSpeechPhrase
    }));

    window.chatView = {
        receive([method, ...args]) {
            handlers.get(method)?.(...args);
        }
    };
)Javascript"
R"Javascript(
    function updateAttachedFilesDisplay() {
        attachedFilesContainer.replaceChildren();
        attachedFilesContainer.hidden = attachedFiles.length === 0;

        attachedFiles.forEach((file, index) => {
            const item = document.createElement('div');
            item.className = 'attached-file';

            if (file.type.startsWith('image/')) {
                const img = document.createElement('img');
                img.src = URL.createObjectURL(file);
                img.style.maxWidth = '60px';
                img.style.maxHeight = '60px';
                img.style.borderRadius = '4px';
                img.style.cursor = 'pointer';
                img.title = file.name;
                img.addEventListener('click', () => {
                    const newWindow = window.open();
                    if (newWindow) {
                        newWindow.document.write(`<img src="${URL.createObjectURL(file)}" style="max-width: 100%; border-radius: 8px;">`);
                    }
                });
                item.appendChild(img);
            } else {
                const name = document.createElement('span');
                const remove = document.createElement('button');
                name.textContent = file.name;
                remove.className = 'remove-file';
                remove.type = 'button';
                remove.textContent = '×';
                remove.setAttribute('aria-label', 'Remover ' + file.name);
                remove.addEventListener('click', () => {
                    attachedFiles.splice(index, 1);
                    inputError.textContent = '';
                    updateAttachedFilesDisplay();
                });
                item.append(name, remove);
            }
            attachedFilesContainer.appendChild(item);
        });
    }

    async function encodeImage(file) {
        const canvas = document.createElement('canvas');
        try {
            const image = await createImageBitmap(file);
            try {
                canvas.width = image.width;
                canvas.height = image.height;
                const context = canvas.getContext('2d', { alpha: false });
                context.fillStyle = '#fff';
                context.fillRect(0, 0, canvas.width, canvas.height);
                context.drawImage(image, 0, 0);
            } finally {
                image.close();
            }

            const encoded = canvas.toDataURL('image/jpeg', 0.9);
            const prefix = 'data:image/jpeg;base64,';
            if (!encoded.startsWith(prefix) || encoded.length === prefix.length)
                throw new Error('JPEG inválido');

            return {
                name: file.name.replace(/\.[^.]+$/, '') + '.jpeg',
                mime: 'image/jpeg',
                data: encoded.slice(prefix.length)
            };
        } catch {
            throw new Error('Não foi possível converter a imagem ' + file.name + ' para JPEG.');
        } finally {
            canvas.width = 0;
            canvas.height = 0;
        }
    }

    async function sendMessage() {
        if (sendBtn.disabled)
            return;

        const draft = messageInput.value;
        const text = draft.trim();
        const files = [...attachedFiles];
        if (!text && !files.length)
            return;

        isGenerating = true;
        sendBtn.disabled = true;
        sendBtn.textContent = '…';
        inputError.textContent = '';
        const images = [];
        try {
            const attachments = [];
            for (const file of files) {
                if (file.type.startsWith('image/')) {
                    const image = await encodeImage(file);
                    attachments.push(image);
                    images.push(image);
                } else {
                    attachments.push({
                        name: file.name,
                        mime: 'text/plain',
                        data: await file.text()
                    });
                }
            }

            pendingMessageImages.push(images);
            const config = isAutoMode
                ? { prompt: text, attachments: attachments }
                : {
                    role: 'User',
                    prompt: text,
                    attachments: attachments,
                    model: currentModel,
                    cognition: currentCognition
                };
            await window.submitPrompt(config);

            attachedFiles = attachedFiles.filter(file => !files.includes(file));
            updateAttachedFilesDisplay();

            if (messageInput.value === draft) {
                messageInput.value = '';
                autoResize();
            }
        } catch (error) {
            const pendingIndex = pendingMessageImages.indexOf(images);
            if (pendingIndex !== -1)
                pendingMessageImages.splice(pendingIndex, 1);
            inputError.textContent = typeof error === 'string'
                ? error : error?.message || 'Não foi possível enviar a mensagem.';
        } finally {
            isGenerating = false;
            sendBtn.disabled = false;
            sendBtn.textContent = '➤';
        }
    }

    sendBtn.addEventListener('click', sendMessage);

    messageInput.addEventListener('keydown', event => {
        if (event.key === 'Enter' && !event.shiftKey && !event.isComposing) {
            event.preventDefault();
            sendMessage();
        }
    });

    document.getElementById('attachBtn').addEventListener('click', () => fileInput.click());

    function addFilesToAttachment(files) {
        const supported = files.filter(file => file.size > 0 &&
            (file.type.startsWith('image/') || /\.txt$/i.test(file.name)));

        if (supported.length === 0 && files.length > 0) {
            inputError.textContent = 'Selecione uma imagem ou um arquivo TXT válido.';
        } else {
            inputError.textContent = '';
        }

        attachedFiles.push(...supported);
        updateAttachedFilesDisplay();
    }

    messageInput.addEventListener('paste', event => {
        const items = Array.from(event.clipboardData.items);
        const files = [];

        for (const item of items) {
            if (item.kind === 'file') {
                const file = item.getAsFile();
                if (file) files.push(file);
            }
        }

        if (files.length > 0) {
            event.preventDefault();
            addFilesToAttachment(files);
        }
    });

    let dragCounter = 0;

    inputWrapper.addEventListener('dragenter', event => {
        event.preventDefault();
        event.stopPropagation();
        dragCounter++;
        inputWrapper.classList.add('drag-over');
    });

    inputWrapper.addEventListener('dragover', event => {
        event.preventDefault();
        event.stopPropagation();
    });

    inputWrapper.addEventListener('dragleave', event => {
        event.preventDefault();
        event.stopPropagation();
        dragCounter--;
        if (dragCounter === 0) {
            inputWrapper.classList.remove('drag-over');
        }
    });

    inputWrapper.addEventListener('drop', event => {
        event.preventDefault();
        event.stopPropagation();
        dragCounter = 0;
        inputWrapper.classList.remove('drag-over');

        const files = Array.from(event.dataTransfer.files);
        if (files.length > 0) {
            addFilesToAttachment(files);
        }
    });

    fileInput.addEventListener('change', event => {
        const files = Array.from(event.target.files);
        const supported = files.filter(file => file.size > 0 &&
            (file.type.startsWith('image/') || /\.txt$/i.test(file.name)));
        inputError.textContent = supported.length === files.length
            ? '' : 'Selecione uma imagem ou um arquivo TXT válido.';
        attachedFiles.push(...supported);
        updateAttachedFilesDisplay();
        fileInput.value = '';
    });

    // ---- Seletor de modelo e cognição ----
    const modelLabels = { Agent: 'Agent', Coder: 'Coder', Think: 'Think', Auto: 'Auto' };

    function updateTriggerLabel() {
        if (isAutoMode) {
            modelTriggerLabel.textContent = 'Auto';
        } else {
            modelTriggerLabel.textContent = modelLabels[currentModel] + ' - ' + currentCognition;
        }
    }

    function renderModelOptions() {
        for (const btn of modelList.querySelectorAll('.model-option')) {
            const isAuto = btn.dataset.model === 'Auto';
            const active = isAuto ? isAutoMode
                : (!isAutoMode && btn.dataset.model === currentModel);
            btn.classList.toggle('selected', active);
        }
    }

    function renderCognition() {
        const levels = modelLevels[currentModel];
        if (isAutoMode || !levels) {
            cognitionSection.hidden = true;
            rangeLabels.replaceChildren();
            autoNote.hidden = false;
            return;
        }

        cognitionSection.hidden = false;
        autoNote.hidden = true;
        cognitionRange.max = String(levels.length - 1);

        rangeLabels.replaceChildren(...levels.map(level => {
            const span = document.createElement('span');
            span.textContent = level;
            return span;
        }));

        const currentIndex = levels.indexOf(currentCognition);
        cognitionRange.value = String(currentIndex >= 0 ? currentIndex : 0);
    }

    cognitionRange.addEventListener('input', () => {
        const levels = modelLevels[currentModel];
        if (!levels) return;
        currentCognition = levels[parseInt(cognitionRange.value, 10)];
        savePreference('incube_cognition', currentCognition);
        updateTriggerLabel();
        renderCognition();
    });

    function openModelPopup() {
        renderModelOptions();
        renderCognition();
        modelPopup.hidden = false;
    }

    function closeModelPopup() {
        modelPopup.hidden = true;
    }

    modelTrigger.addEventListener('click', event => {
        event.stopPropagation();
        if (modelPopup.hidden) openModelPopup();
        else closeModelPopup();
    });

    for (const btn of modelList.querySelectorAll('.model-option')) {
        btn.addEventListener('click', () => {
            const model = btn.dataset.model;
            if (model === 'Auto') {
                isAutoMode = true;
                currentModel = 'Auto';
            } else {
                isAutoMode = false;
                currentModel = model;
                if (!modelLevels[model].includes(currentCognition))
                    currentCognition = modelLevels[model][0];
            }
            savePreference('incube_model', currentModel);
            savePreference('incube_auto', String(isAutoMode));
            updateTriggerLabel();
            renderModelOptions();
            renderCognition();
        });
    }

    document.addEventListener('click', event => {
        if (!modelPopup.hidden && !modelPopup.contains(event.target) && event.target !== modelTrigger)
            closeModelPopup();
    });

    updateTriggerLabel();
)Javascript";
// clang-format on
