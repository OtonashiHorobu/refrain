# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

execute_process(COMMAND "${NM}" -D --extern-only --defined-only --format=posix "${IMAGE}"
                OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
if(SURFACE STREQUAL "host" AND GLOBAL_NEW)
    foreach(operator IN ITEMS _Znwm _ZdlPv _ZdlPvm)
        if(NOT symbols MATCHES "(^|\n)${operator} T ")
            message(FATAL_ERROR "Missing process allocator ${operator} in ${IMAGE}")
        endif()
    endforeach()
endif()
set(entry_found FALSE)
string(REPLACE "\n" ";" rows "${symbols}")
foreach(row IN LISTS rows)
    if(row STREQUAL "")
        continue()
    endif()
    if(SURFACE STREQUAL "module" AND row MATCHES "^refrain_first_party_module_v2 T ")
        set(entry_found TRUE)
    elseif(SURFACE STREQUAL "host" AND
           (row MATCHES "^_Zn[wa]m(St11align_val_t)?(RKSt9nothrow_t)? T " OR
            row MATCHES "^_Zd[la]Pvm?(St11align_val_t)?(RKSt9nothrow_t)? T " OR
            row MATCHES "^[^ @]+@(GLIBC|GLIBCXX|CXXABI)_[0-9.]+ [BDRV] " OR
            (SANITIZER AND row MATCHES "^__(asan|ubsan|tsan)_[^ ]+ [BDRV] ")))
        # Process allocator overrides, runtime copy relocations and sanitizer
        # runtime state exported by host instrumentation only.
        continue()
    else()
        message(FATAL_ERROR "Unexpected dynamic export in ${IMAGE}: ${row}")
    endif()
endforeach()
if(SURFACE STREQUAL "module" AND NOT entry_found)
    message(FATAL_ERROR "Missing module entry in ${IMAGE}")
endif()
