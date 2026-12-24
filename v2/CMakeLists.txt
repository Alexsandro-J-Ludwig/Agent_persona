cmake_minimum_required(VERSION 3.25)

project(
    IncubeAgent
    VERSION 0.1.0
    LANGUAGES C CXX
)

# ============================================================
# C++
# ============================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Gera compile_commands.json para VS Code / clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ============================================================
# DEPENDÊNCIAS
# ============================================================

include(FetchContent)

# -------------------------
# WebView para a interface Windows
# -------------------------

if(WIN32)
    FetchContent_Declare(
        webview
        GIT_REPOSITORY https://github.com/webview/webview.git
        GIT_TAG 0.12.0
    )
    FetchContent_MakeAvailable(webview)
endif()

# -------------------------
# FTXUI
# -------------------------

FetchContent_Declare(
    ftxui
    GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
    GIT_TAG v7.0.3
)

set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)


FetchContent_MakeAvailable(ftxui)

# -------------------------
# fmt
# cpp-rich depende dele
# -------------------------

FetchContent_Declare(
    fmt
    GIT_REPOSITORY https://github.com/fmtlib/fmt.git
    GIT_TAG 12.2.0
)

set(FMT_TEST OFF CACHE BOOL "" FORCE)
set(FMT_DOC OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(fmt)

# -------------------------
# MD4C
# Parser Markdown / CommonMark
# -------------------------

FetchContent_Declare(
    md4c
    GIT_REPOSITORY https://github.com/mity/md4c.git
    GIT_TAG release-0.4.8
    GIT_SHALLOW TRUE
)

# Desabilita componentes extras do MD4C
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(MD4C_BUILD_TESTS OFF CACHE BOOL "" FORCE)

set(CMAKE_POLICY_VERSION_MINIMUM "3.5")

FetchContent_MakeAvailable(md4c)

# -------------------------
# OpenSSL
# Disponível no MSYS2/UCRT64
# -------------------------

find_package(OpenSSL REQUIRED)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PORTAUDIO REQUIRED IMPORTED_TARGET portaudio-2.0)
pkg_check_modules(POPPLER_CPP REQUIRED IMPORTED_TARGET poppler-cpp)
pkg_check_modules(SNDFILE REQUIRED IMPORTED_TARGET sndfile)
if(NOT TARGET SndFile::sndfile)
    add_library(SndFile::sndfile ALIAS PkgConfig::SNDFILE)
endif()
find_package(SQLite3 REQUIRED)
find_package(Boost REQUIRED COMPONENTS filesystem system)


# Normaliza o prefixo MSYS2 (bin/../include) para não duplicar
# o diretório implícito do compilador e quebrar include_next.
foreach(AUDIO_DEPENDENCY IN ITEMS SndFile::sndfile PkgConfig::PORTAUDIO)
    get_target_property(_IS_ALIAS ${AUDIO_DEPENDENCY} ALIASED_TARGET)
    if(_IS_ALIAS)
        set(_TARGET_TO_EDIT "${_IS_ALIAS}")
    else()
        set(_TARGET_TO_EDIT "${AUDIO_DEPENDENCY}")
    endif()
    get_target_property(AUDIO_INCLUDE_DIRS ${_TARGET_TO_EDIT} INTERFACE_INCLUDE_DIRECTORIES)
    set(AUDIO_NORMALIZED_INCLUDE_DIRS "")
    foreach(AUDIO_INCLUDE_DIR IN LISTS AUDIO_INCLUDE_DIRS)
        cmake_path(NORMAL_PATH AUDIO_INCLUDE_DIR OUTPUT_VARIABLE AUDIO_NORMALIZED_INCLUDE_DIR)
        list(APPEND AUDIO_NORMALIZED_INCLUDE_DIRS "${AUDIO_NORMALIZED_INCLUDE_DIR}")
    endforeach()
    set_property(TARGET ${_TARGET_TO_EDIT} PROPERTY
        INTERFACE_INCLUDE_DIRECTORIES "${AUDIO_NORMALIZED_INCLUDE_DIRS}")
endforeach()

# ============================================================
# EXECUTÁVEL
# ============================================================

file(GLOB_RECURSE TOOL_SOURCES CONFIGURE_DEPENDS
    src/agent/internal_tools/impl/*.cpp)
list(FILTER TOOL_SOURCES EXCLUDE REGEX "sandbox_(linux|windows)\\.cpp$")

add_library(models SHARED
    src/configs/models/models.cpp
)

add_library(instructions SHARED
    src/configs/agent/modelInstructions.cpp
)

set_target_properties(models instructions PROPERTIES PREFIX "lib")

target_include_directories(models PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/libs
)

add_executable(agent
    src/main.cpp

    # Configurações
    src/configs/models/modelLoader.cpp
    src/configs/dotenv/dotenv.cpp
    src/configs/http/httplibconfig.cpp
    src/configs/searxng/searxng.cpp
    src/configs/agent/instructionsLoader.cpp

    # src/ollama/ollama.cpp # Descontinuado: substituído pelo cliente llama.
    src/AI_motor/llama.cpp

    # Agente
    src/agent/orchestrator/agentOrchestrator.cpp
    src/agent/orchestrator/speach/speach.cpp
    src/agent/routing/router.cpp
    src/agent/history/historyManager.cpp

    # Chat
    src/chat/chat.cpp

    # Terminal
    src/terminal/terminal.cpp
    src/terminal/terminalMessages.cpp
    src/terminal/terminalTools.cpp
    src/terminal/terminalInput.cpp
    src/terminal/terminalStatus.cpp
    src/terminal/terminalResearch.cpp
    src/terminal/terminalVoice.cpp

    # Markdown
    src/markdown/markdownRenderer.cpp
    src/markdown/markdownFtxui.cpp

    src/agent/internal_tools/internalTools.cpp
    ${TOOL_SOURCES}
    src/agent/internal_tools/audio/ttsService.cpp

    src/agent/memory/memory.cpp

    src/agent/tasks/taskManager.cpp
)

add_dependencies(agent models instructions)

if(WIN32)
    target_link_libraries(agent PRIVATE webview::core)

    if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # Boost.Beast can exceed the section-index range of standard COFF.
        set_property(SOURCE src/agent/internal_tools/impl/web/uiInspector.cpp
                     APPEND PROPERTY COMPILE_OPTIONS "-Wa,-mbig-obj")
    endif()

    target_sources(agent PRIVATE
        src/winUI/winUI.cpp
        src/agent/internal_tools/impl/sandbox/sandbox_windows.cpp
    )
else()
    target_sources(agent PRIVATE
        src/agent/internal_tools/impl/sandbox/sandbox_linux.cpp
    )
endif()

# ============================================================
# HEADERS LOCAIS
# ============================================================

target_include_directories(
    agent
    PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/libs

        # Headers do MD4C
        ${md4c_SOURCE_DIR}/src

        ${CMAKE_SOURCE_DIR}/src/agent/internal_tools
)

# ============================================================
# CPP-HTTPLIB
# ============================================================

target_compile_definitions(
    agent
    PRIVATE
        CPPHTTPLIB_OPENSSL_SUPPORT
)

# ============================================================
# BIBLIOTECAS (Geral)
# ============================================================

target_link_libraries(
    agent
    PRIVATE

        # Interface do terminal
        ftxui::ftxui

        # Formatação
        fmt::fmt

        # Parser Markdown
        md4c

        # HTTPS
        OpenSSL::SSL
        OpenSSL::Crypto

        PkgConfig::PORTAUDIO
        PkgConfig::POPPLER_CPP
        SndFile::sndfile
        SQLite::SQLite3
        Boost::boost
        Boost::filesystem
        Boost::system
        ${CMAKE_DL_LIBS}
)

# ============================================================
# WINDOWS (Configurações e Bibliotecas exclusivas)
# ============================================================


if(WIN32)
    target_compile_definitions(
        agent
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
            _WIN32_WINNT=0x0A00
    )

    target_link_libraries(
        agent
        PRIVATE
            ws2_32
            crypt32
            advapi32
            userenv
            ole32
    )
endif()

if(UNIX AND NOT APPLE)
    find_program(BWRAP_EXECUTABLE bwrap)

    if(NOT BWRAP_EXECUTABLE)
        message(WARNING
            "Bubblewrap (bwrap) não encontrado. "
            "O sandbox Linux não poderá executar código."
        )
    else()
        message(STATUS "Bubblewrap encontrado: ${BWRAP_EXECUTABLE}")

        target_compile_definitions(
            agent
            PRIVATE
                SANDBOX_BWRAP_PATH="${BWRAP_EXECUTABLE}"
        )
    endif()
endif()
