cmake_minimum_required(VERSION 3.16.0)
# Sem isso o ESP-IDF lê a versão pelo Git, o que falha em um repositório sem commits.
set(PROJECT_VER "0.1.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mi_wifi_bridge)
