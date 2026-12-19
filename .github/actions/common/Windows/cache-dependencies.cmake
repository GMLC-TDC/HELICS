# CMAKE_PROJECT_INCLUDE runs after each project() call.
if(NOT DEFINED ENV{HELICS_CI_COMPILER_LAUNCHER})
    return()
endif()

file(RELATIVE_PATH dependency_dir "${CMAKE_SOURCE_DIR}/ThirdParty" "${PROJECT_SOURCE_DIR}")
if(dependency_dir STREQUAL "libzmq" OR dependency_dir MATCHES "^googletest(/|$)"
   OR (dependency_dir STREQUAL "networking" AND NOT HELICS_DISABLE_ASIO)
)
    set(CMAKE_C_COMPILER_LAUNCHER "$ENV{HELICS_CI_COMPILER_LAUNCHER}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "$ENV{HELICS_CI_COMPILER_LAUNCHER}")
    if(MSVC)
        # Embedded debug information lets sccache cache Debug objects independently.
        set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
    endif()
endif()
