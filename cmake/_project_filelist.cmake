set(PROJECT_SOURCE_DIRS
    shims
    frontend
    components
    utilities
    services
    services/audio
    services/video
    systems
    systems/chip8
    systems/chip8/cores
    systems/bytepusher
    systems/bytepusher/cores
    systems/gameboy
    systems/gameboy/cores
)

foreach(EXT cpp cppm hpp inl)
    set(_PROJECT_FILES_${EXT})

    foreach(DIR IN LISTS PROJECT_SOURCE_DIRS)
        file(GLOB DIR_FILES CONFIGURE_DEPENDS
            "${PROJECT_INCLUDE_DIR}/${DIR}/*.${EXT}"
        )

        list(APPEND _PROJECT_FILES_${EXT} ${DIR_FILES})
    endforeach()
endforeach()

set(PROJECT_SOURCE_FILES ${_PROJECT_FILES_cpp})
set(PROJECT_MODULE_FILES ${_PROJECT_FILES_cppm})
set(PROJECT_HEADER_FILES ${_PROJECT_FILES_hpp})
set(PROJECT_INLINE_FILES ${_PROJECT_FILES_inl})
