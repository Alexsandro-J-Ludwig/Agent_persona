#pragma once

// clang-format off
inline constexpr const char *css = R"CSS(
* { margin: 0; padding: 0; box-sizing: border-box; }
[hidden] { display: none !important; }
body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; display: flex; height: 100vh; background-color: #1a1a1a; overflow: hidden; }

.sidebar { flex: 0 0 250px; width: min(250px, 100%); background-color: #0d1117; color: #e6edf3; color-scheme: dark; transition: transform 0.3s ease; position: relative; display: flex; flex-direction: column; }
.sidebar.collapsed { transform: translateX(-100%); position: absolute; height: 100%; }
.sidebar-header { padding: 10px 8px; }
.brand-btn { background: transparent; border: none; color: #e6edf3; cursor: pointer; font-size: 18px; font-weight: bold; padding: 10px 15px; text-align: left; transition: opacity 0.2s; }
.brand-btn:hover { opacity: 0.7; }
.sidebar-content { padding: 0 12px 12px; flex: 1; min-height: 0; display: flex; flex-direction: column; gap: 16px; }
.new-chat-btn { width: 100%; background: transparent; border: none; color: #e6edf3; text-align: left; font-size: 15px; padding: 10px 12px; border-radius: 6px; cursor: pointer; transition: background-color 0.2s; }
.new-chat-btn:hover { background-color: #21262d; }
.chat-section { flex: 1; min-height: 0; display: flex; flex-direction: column; }
.chat-section-title { font-size: 13px; font-weight: 600; color: #8b949e; text-transform: uppercase; letter-spacing: 0.5px; margin-bottom: 8px; padding: 0 4px; }
.chat-list { display: grid; gap: 4px; overflow-y: auto; }
.chat-item { background: transparent; border: none; color: #e6edf3; border-radius: 6px; padding: 4px 8px; cursor: pointer; transition: background-color 0.2s; width: 100%; text-align: left; overflow-wrap: anywhere; }
.chat-item:hover { background-color: #21262d; }

.open-sidebar-btn { position: absolute; left: 0; top: 20px; background-color: transparent; color: #e6edf3; border: none; padding: 10px 15px; cursor: pointer; font-size: 18px; font-weight: bold; z-index: 10; display: none; transition: opacity 0.2s; }
.open-sidebar-btn:hover { opacity: 0.7; }
.sidebar.collapsed ~ .main-content .open-sidebar-btn { display: block; }

.main-content { flex: 1; min-width: 0; display: flex; flex-direction: column; position: relative; padding-top: 58px; transition: margin-left 0.3s ease; }
.main-content:has(.messages-container.initial) { justify-content: center; }
.sidebar.collapsed ~ .main-content { margin-left: 0; }

.messages-container { flex: 1; overflow-y: auto; padding: 20px; display: flex; flex-direction: column; gap: 4px; width: 100%; max-width: 900px; margin: 0 auto; box-sizing: border-box; }
.messages-container { scrollbar-width: none; }
.messages-container::-webkit-scrollbar { display: none; }
.messages-container.initial { flex: 0 1 auto; padding: 12px 20px; }
.welcome-message { display: flex; flex-direction: row; flex-wrap: wrap; justify-content: center; align-items: center; text-align: center; color: #8b949e; font-size: 3.5rem; font-weight: 700; line-height: 1.2; min-height: 1.2em; }
.welcome-message h1 { font-size: 32px; margin-bottom: 10px; color: #e6edf3; }
.cursor { display: inline-block; width: 4px; height: 1em; background-color: #e6edf3; animation: blink 1s infinite; margin-left: 4px; }
@keyframes blink {
    0%, 50% { opacity: 1; }
    51%, 100% { opacity: 0; }
}

.message { margin-bottom: 15px; padding: 12px 16px; border-radius: 8px; overflow-wrap: anywhere; }
.message.user { background-color: #1f6feb; color: white; align-self: flex-end; max-width: 75%; width: fit-content; }
.message.other { background-color: transparent; color: #e6edf3; align-self: flex-start; max-width: 100%; width: fit-content; }
.message-images { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 8px; }
.message-images img { max-width: 200px; max-height: 200px; border-radius: 8px; border: 1px solid #30363d; cursor: pointer; transition: transform 0.2s; }
.message-images img:hover { transform: scale(1.05); }
.message-label { font-size: 14px; font-weight: 600; }
summary.message-label { cursor: pointer; }
.message-text { margin-top: 6px; white-space: pre-line; }
.message-text p, .message-text blockquote, .message-text pre, .message-text table { margin: 0.5em 0; }
.message-text ul, .message-text ol { padding-inline-start: 1.5em; }
.message-text code, .message-text pre { background: #161b22; color: #e6edf3; border-radius: 4px; }
.message-text pre { padding: 8px; overflow-x: auto; white-space: pre; }
.message-text blockquote { border-inline-start: 3px solid #8b949e; padding-inline-start: 8px; }
.message-text table { display: block; overflow-x: auto; border-collapse: collapse; }
.message-text th, .message-text td { border: 1px solid #68727e; padding: 4px 8px; }
.message.streaming > .message-label::after { content: ' …'; }
.input-wrapper { display: flex; flex-direction: column; gap: 8px; width: 100%; }
.tool-group h3 { font-size: 14px; }

.input-container { padding: 20px; background-color: #1a1a1a; transition: all 0.3s ease; width: 100%; max-width: 900px; margin: 0 auto; box-sizing: border-box; }
.input-container.centered { background-color: transparent; width: 100%; max-width: 600px; }
.chat-status { display: flex; flex-wrap: wrap; gap: 4px 12px; font-size: 12px; color: #b1bac4; }
.chat-status span:empty, .speech-caption:empty, .input-error:empty { display: none; }
.speech-caption { color: #a5d6ff; white-space: pre-wrap; overflow-wrap: anywhere; max-height: 4.5em; overflow-y: auto; }
.input-error { color: #ffb0a9; font-size: 13px; }
.input-wrapper.centered .input-group { width: 100%; }
.input-group { display: flex; align-items: flex-end; flex: 1; background-color: #161b22; border: 2px solid #30363d; border-radius: 25px; padding: 4px 4px 4px 16px; transition: border-color 0.2s; min-width: 0; }
.input-group:focus-within { border-color: #1f6feb; }
.input-wrapper.drag-over .input-group { border-color: #1f6feb; background-color: #1c2128; box-shadow: 0 0 0 3px rgba(31, 111, 235, 0.2); }

.message-input { flex: 1; min-width: 0; padding: 8px 0; border: none; outline: none; background-color: transparent; color: #e6edf3; font-size: 16px; font-family: inherit; resize: none; overflow-y: hidden; max-height: 120px; }
.attach-btn { background: transparent; border: none; color: #8b949e; cursor: pointer; font-size: 20px; padding: 6px 10px; transition: color 0.2s; flex-shrink: 0; }
.attach-btn:hover { color: #e6edf3; }
.send-btn-inner { background-color: #1f6feb; border: none; color: white; cursor: pointer; font-size: 14px; padding: 8px 12px; border-radius: 50%; transition: background-color 0.2s; flex-shrink: 0; margin-left: 4px; }
.send-btn-inner:hover { background-color: #388bfd; }
.send-btn-inner:disabled { opacity: 0.6; cursor: wait; }
/* Seletor de modelo e cognição (pop-up acima do input) */
.model-picker { position: relative; flex-shrink: 0; margin-left: 4px; align-self: center; }
.model-trigger {
    display: flex; align-items: center; gap: 6px;
    background-color: #21262d; border: 1px solid #30363d; border-radius: 16px;
    color: #e6edf3; font-size: 13px; padding: 7px 12px; cursor: pointer;
    white-space: nowrap; transition: border-color 0.2s, background-color 0.2s;
}
.model-trigger:hover { border-color: #8b949e; }
.model-caret { font-size: 10px; color: #8b949e; }
.model-popup {
    position: absolute; bottom: calc(100% + 8px); right: 0;
    background-color: #161b22; border: 1px solid #30363d; border-radius: 12px;
    box-shadow: 0 8px 24px rgba(0, 0, 0, 0.6); padding: 14px; width: 240px; z-index: 200;
}
.model-popup::after {
    content: ''; position: absolute; bottom: -6px; right: 20px;
    width: 10px; height: 10px; background-color: #161b22;
    border-right: 1px solid #30363d; border-bottom: 1px solid #30363d; transform: rotate(45deg);
}
.model-popup-section { margin-bottom: 12px; }
.model-popup-section:last-child { margin-bottom: 0; }
.model-popup-title { display: block; font-size: 12px; color: #8b949e; margin-bottom: 8px; }
.model-list { display: grid; gap: 6px; }
.model-option {
    width: 100%; background-color: #21262d; border: 1px solid #30363d; border-radius: 8px;
    color: #e6edf3; font-size: 14px; padding: 9px 12px; cursor: pointer; text-align: center;
    transition: border-color 0.2s, background-color 0.2s;
}
.model-option:hover { border-color: #8b949e; }
.model-option.selected { border-color: #1f6feb; background-color: #1c2f4a; color: #e6edf3; }
.cognition-range {
    -webkit-appearance: none; appearance: none;
    width: 100%; height: 6px; border-radius: 3px;
    background: #30363d; outline: none; cursor: pointer;
}
.cognition-range::-webkit-slider-thumb {
    -webkit-appearance: none; appearance: none;
    width: 16px; height: 16px; border-radius: 50%;
    background: #1f6feb; border: 2px solid #e6edf3; cursor: pointer;
}
.cognition-range::-moz-range-thumb {
    width: 16px; height: 16px; border-radius: 50%;
    background: #1f6feb; border: 2px solid #e6edf3; cursor: pointer;
}
.range-labels {
    display: flex; justify-content: space-between; margin-top: 6px;
    font-size: 11px; color: #8b949e;
}
.range-labels span { text-align: center; flex: 1; }
.auto-note { font-size: 11px; color: #8b949e; margin-top: 8px; line-height: 1.3; }

#fileInput { display: none; }

.attached-files { display: flex; flex-wrap: wrap; gap: 8px; padding: 10px 16px; background-color: #161b22; border-radius: 12px; border: 1px solid #30363d; }
.attached-file { display: flex; align-items: center; gap: 6px; background-color: #21262d; color: #e6edf3; padding: 6px 10px; border-radius: 16px; font-size: 13px; }
.attached-file img { display: block; object-fit: cover; border: 1px solid #30363d; border-radius: 4px; }
.attached-file .remove-file { background: none; border: none; color: #8b949e; cursor: pointer; font-size: 14px; padding: 0 4px; transition: color 0.2s; }
.attached-file .remove-file:hover { color: #f85149; }
.attached-file.image { position: relative; padding: 4px; }
.attached-file.image .remove-file { position: absolute; top: -6px; right: -6px; background-color: #21262d; border: 1px solid #30363d; border-radius: 50%; width: 18px; height: 18px; line-height: 1; font-size: 12px; padding: 0; display: flex; align-items: center; justify-content: center; }

@media (max-width: 768px) {
    .sidebar { position: absolute; z-index: 100; height: 100%; background-color: #0d1117; }
    .messages-container { padding-inline: 16px; }
    .input-container { padding-inline: 16px; }
    .modal-content { width: 95%; }
}

/* Estilos do Modal de Configuração */
.modal { position: fixed; top: 0; left: 0; width: 100%; height: 100%; z-index: 1000; display: flex; align-items: center; justify-content: center; }
.modal[hidden] { display: none; }
.modal-overlay { position: absolute; top: 0; left: 0; width: 100%; height: 100%; background-color: rgba(0, 0, 0, 0.7); backdrop-filter: blur(4px); }
.modal-content { position: relative; background-color: #161b22; border-radius: 12px; box-shadow: 0 8px 32px rgba(0, 0, 0, 0.5); width: 90%; max-width: 450px; max-height: 90vh; overflow-y: auto; animation: modalSlideIn 0.3s ease; }
@keyframes modalSlideIn { from { opacity: 0; transform: translateY(-20px); } to { opacity: 1; transform: translateY(0); } }
.modal-header { padding: 20px; border-bottom: 1px solid #30363d; display: flex; justify-content: space-between; align-items: center; }
.modal-header h3 { font-size: 18px; font-weight: 600; color: #e6edf3; }
.modal-close { background: transparent; border: none; color: #8b949e; font-size: 24px; cursor: pointer; padding: 4px 8px; border-radius: 4px; transition: color 0.2s; }
.modal-close:hover { color: #e6edf3; background-color: #21262d; }
.modal-body { padding: 20px; }
.form-group { margin-bottom: 20px; }
.form-label { display: block; font-size: 14px; font-weight: 600; color: #e6edf3; margin-bottom: 8px; }
.form-select { width: 100%; padding: 10px 12px; border: 1px solid #30363d; border-radius: 6px; background-color: #0d1117; color: #e6edf3; font-size: 14px; outline: none; transition: border-color 0.2s; }
.form-select:focus { border-color: #1f6feb; }
.range-container { position: relative; }
.range-input { width: 100%; -webkit-appearance: none; height: 46px; padding: 4px; background-color: #0d1117; border-radius: 23px; cursor: pointer; }
.range-input::-webkit-slider-thumb { -webkit-appearance: none; appearance: none; width: 20px; height: 20px; border-radius: 50%; background-color: #1f6feb; cursor: pointer; box-shadow: 0 2px 6px rgba(31, 111, 235, 0.4); transition: transform 0.1s, background-color 0.2s; }
.range-input::-webkit-slider-thumb:hover { background-color: #388bfd; transform: scale(1.1); }
.range-input::-moz-range-thumb { width: 20px; height: 20px; border-radius: 50%; background-color: #1f6feb; cursor: pointer; border: none; box-shadow: 0 2px 6px rgba(31, 111, 235, 0.4); }
.range-values { position: absolute; bottom: calc(100% + 8px); left: 0; right: 0; display: flex; justify-content: space-between; font-size: 11px; color: #8b949e; pointer-events: none; padding: 0 4px; }
.range-value { transition: color 0.2s; }
.range-value.active { color: #1f6feb; font-weight: 600; }
.range-input:disabled ~ .range-values .range-value { color: #6e7681; }
.modal-footer { padding: 16px 20px; border-top: 1px solid #30363d; display: flex; gap: 10px; justify-content: flex-end; }
.btn { padding: 10px 20px; border-radius: 6px; font-size: 14px; font-weight: 600; cursor: pointer; transition: background-color 0.2s, opacity 0.2s; border: none; }
.btn-primary { background-color: #1f6feb; color: white; }
.btn-primary:hover { background-color: #388bfd; }
.btn-secondary { background-color: #21262d; color: #e6edf3; }
.btn-secondary:hover { background-color: #30363d; }

.config-btn { background: transparent; border: none; color: #8b949e; cursor: pointer; font-size: 18px; padding: 6px 10px; transition: color 0.2s; flex-shrink: 0; margin-left: 4px; }
.config-btn:hover { color: #e6edf3; }
)CSS";
// clang-format on
