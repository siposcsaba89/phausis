# Runs with every build: writes OUTPUT from TEMPLATE, but only when the version is another one
set(BUILD_VERSION ${PIXELLIGHT_VERSION})
if (PIXELLIGHT_VERSION STREQUAL "0.0.0-dev" AND EXISTS ${SOURCE}/.git)
    execute_process(COMMAND ${GIT} -C ${SOURCE} rev-parse --short=7 HEAD
        OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE failed)
    if (NOT failed)
        execute_process(COMMAND ${GIT} --no-optional-locks -C ${SOURCE} status --porcelain --untracked-files=no --ignore-submodules=untracked
            OUTPUT_VARIABLE changes ERROR_QUIET)
        if (changes)
            set(BUILD_VERSION "${PIXELLIGHT_VERSION} (${commit}, changed)")
        elseif (NOT "$ENV{PIXELLIGHT_COMMIT_VERSION}" STREQUAL "")
            set(BUILD_VERSION "$ENV{PIXELLIGHT_COMMIT_VERSION}")
        else()
            set(BUILD_VERSION "${PIXELLIGHT_VERSION} (${commit})")
        endif()
    endif()
endif()
configure_file(${TEMPLATE} ${OUTPUT} @ONLY)
