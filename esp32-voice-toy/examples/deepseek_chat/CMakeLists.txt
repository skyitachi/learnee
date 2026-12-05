# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# 复用 M1 工程里已配好的 WiFi / API Key（sdkconfig 含明文密钥，不入库）
set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;../../firmware/sdkconfig")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(deepseek_chat)
