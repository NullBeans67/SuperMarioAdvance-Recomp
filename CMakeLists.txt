cmake_minimum_required(VERSION 3.20)

project(SuperMarioAdvance1Recomp VERSION 1.7.0 LANGUAGES C CXX)

# O motor e o launcher ficam dentro do repositorio (engine, recomp-ui) ou em pastas vizinhas.
set(_engine "${CMAKE_CURRENT_SOURCE_DIR}/engine")
set(_launcher "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui")
if(NOT EXISTS "${_engine}/cmake/GbaGame.cmake")
    get_filename_component(_engine "${CMAKE_CURRENT_SOURCE_DIR}/../gbarecomp" ABSOLUTE)
    get_filename_component(_launcher "${CMAKE_CURRENT_SOURCE_DIR}/../SuperMarioAdvance1Recomp/recomp-ui" ABSOLUTE)
endif()
set(GBARECOMP_ROOT "${_engine}" CACHE PATH "Shared engine")
set(RECOMP_UI_ROOT "${_launcher}" CACHE PATH "Shared launcher checkout")

include("${GBARECOMP_ROOT}/cmake/GbaGame.cmake")

gbarecomp_add_game(SuperMarioAdvance1Recomp
    NETPLAY
    CONFIG game.toml
    WINDOW_TITLE "Super Mario Advance"
    PUBLISHER "Super Mario Advance native PC port (fan project)"
    COPYRIGHT "Free, non-commercial fan project. Not affiliated with Nintendo."
    ICON src/programa.ico
    SOURCES src/main.cpp src/traducao.cpp src/discord.cpp
)

# Arte, cores e textos do launcher
add_custom_command(TARGET SuperMarioAdvance1Recomp POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/launcher"
        "$<TARGET_FILE_DIR:SuperMarioAdvance1Recomp>/assets" VERBATIM)
set(_programa SuperMarioAdvance1Recomp)
if(GBARECOMP_GAME_MODULE)
    set(_programa SuperMarioAdvance1Recomp_program)
endif()

# Pacote final: sem a janela preta do terminal
if(GBARECOMP_PLAYER_BUILD)
    target_link_options(${_programa} PRIVATE -mwindows)
endif()
