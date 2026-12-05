# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
# Copyright (c) 2017-2026, Battelle Memorial Institute; Lawrence Livermore
# National Security, LLC; Alliance for Energy Innovation LLC.
# See the top-level NOTICE for additional details.
# All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
# ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

include(${CMAKE_CURRENT_LIST_DIR}/cxx_file_list.cmake)

# Use the same header list to declare the build dependencies and to copy the files.
function(helics_stage_cxx_headers destination)
    if(CMAKE_SCRIPT_MODE_FILE)
        file(COPY ${ARGN} DESTINATION "${destination}")
    else()
        foreach(header IN LISTS ARGN)
            cmake_path(GET header FILENAME header_name)
            list(APPEND helics_cxx_staged_headers "${destination}/${header_name}")
        endforeach()
        list(APPEND helics_cxx_source_headers ${ARGN})
        set(helics_cxx_staged_headers "${helics_cxx_staged_headers}" PARENT_SCOPE)
        set(helics_cxx_source_headers "${helics_cxx_source_headers}" PARENT_SCOPE)
    endif()
endfunction()

set(cxx_include_dir "${HELICS_CXX_HEADER_FILE_LOC}/helics")
helics_stage_cxx_headers("${cxx_include_dir}/application_api" ${helics_shared_public_headers})
helics_stage_cxx_headers("${cxx_include_dir}" ${conv_headers} ${basic_headers})
helics_stage_cxx_headers("${cxx_include_dir}/core" ${core_include_files})
helics_stage_cxx_headers("${cxx_include_dir}/utilities" ${utilities_include_files})
helics_stage_cxx_headers(
    "${cxx_include_dir}/external/CLI11"
    "${HELICS_SOURCE_DIR}/ThirdParty/helics/external/CLI11/CLI11.hpp"
)

set(generated_include_dir "${HELICS_BINARY_DIR}/helics_generated_includes/helics")
helics_stage_cxx_headers("${cxx_include_dir}" "${generated_include_dir}/helics-config.h")
if(NOT HELICS_DISABLE_C_SHARED_LIB)
    helics_stage_cxx_headers(
        "${cxx_include_dir}" "${generated_include_dir}/helics.h"
        "${generated_include_dir}/helics_api.h"
    )
endif()

if(HELICS_BUILD_APP_LIBRARY)
    helics_stage_cxx_headers("${cxx_include_dir}/apps" ${helics_apps_public_headers})
    helics_stage_cxx_headers("${cxx_include_dir}" ${basic_app_headers})
endif()
