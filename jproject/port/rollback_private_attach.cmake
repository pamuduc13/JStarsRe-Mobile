# SPDX-License-Identifier: GPL-2.0-or-later
include("${CMAKE_CURRENT_LIST_DIR}/attach.cmake")
set_property(SOURCE "${CMAKE_CURRENT_LIST_DIR}/main.cpp" APPEND PROPERTY
    COMPILE_DEFINITIONS JSTARS_PRIVATE_ROLLBACK=1)
function(jstars_attach_private_transport)
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/core/net/guest_net.cpp" PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(shadps4 PRIVATE "${JSTARS_ADAPTER_DIR}/guest_net.cpp")
endfunction()
cmake_language(DEFER CALL jstars_attach_private_transport)
