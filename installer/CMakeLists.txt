# Nugget Installer, with Retro68 (build.sh runs this).
cmake_minimum_required(VERSION 3.10)
project(NuggetInstaller C)

set(REZ_INCLUDE_PATH ${REZ_INCLUDE_PATH} ${CMAKE_BINARY_DIR})
add_application(NuggetInstaller
    installer.c
    installer.r
    CREATOR NUGI
    )
# One code segment, loaded at launch: the installer may run from a floppy
# that it ejects.
set_target_properties(NuggetInstaller PROPERTIES COMPILE_OPTIONS "-ffunction-sections;-Os;-Wall")
set_target_properties(NuggetInstaller PROPERTIES LINK_FLAGS "-Wl,-gc-sections -Wl,--mac-single")
