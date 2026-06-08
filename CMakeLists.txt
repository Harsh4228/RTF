cmake_minimum_required(VERSION 3.20)
project(rtf VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Source files ──────────────────────────────────────────────────────────────
set(RTF_SOURCES
    src/core/thread_pool.cpp
    src/net/socket.cpp
    src/net/connection.cpp
    src/net/server.cpp
    src/protocol/message.cpp
    src/protocol/serializer.cpp
    src/routing/router.cpp
    src/room/room_manager.cpp
    # HTTP layer
    src/http/json.cpp
    src/http/request.cpp
    src/http/response.cpp
    src/http/http_router.cpp
    src/http/http_server.cpp
)

# ── Static library ────────────────────────────────────────────────────────────
add_library(rtf STATIC ${RTF_SOURCES})

target_compile_features(rtf PUBLIC cxx_std_20)

target_include_directories(rtf PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# ── Windows / WinSock2 ────────────────────────────────────────────────────────
if(WIN32)
    target_compile_definitions(rtf PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(rtf PUBLIC Ws2_32)
endif()

# ── MSVC-specific flags ───────────────────────────────────────────────────────
if(MSVC)
    target_compile_options(rtf PRIVATE /W4 /permissive-)
else()
    target_compile_options(rtf PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ── Examples ──────────────────────────────────────────────────────────────────
function(add_example NAME DIR)
    add_executable(${NAME} examples/${DIR}/main.cpp)
    target_link_libraries(${NAME} PRIVATE rtf)
    target_compile_features(${NAME} PRIVATE cxx_std_20)
    if(WIN32)
        target_compile_definitions(${NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    endif()
    if(MSVC)
        target_compile_options(${NAME} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${NAME} PRIVATE -Wall -Wextra)
    endif()
endfunction()

add_example(echo_server echo_server)
add_example(chat_room   chat_room)
add_example(rest_api    rest_api)
