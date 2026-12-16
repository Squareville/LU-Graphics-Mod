# CPack runs this on the staged tree before writing the ZIP.
set(expected INSTALL.txt d3d9.dll)
foreach(file IN ITEMS LUGraphics.dll Graphics.ini Lights.ini ShadowCasters.ini
        ${CPACK_LIGHT_PRESETS} Data/Emitters.tsv third_party/ltc/LICENSE third_party/ltc/SOURCE.txt
        third_party/lucurate-sdk/LICENSE)
    list(APPEND expected "mods/LUGraphics/${file}")
endforeach()
set(root "${CPACK_TEMPORARY_DIRECTORY}")
if(EXISTS "${root}/mods/LUGraphics/Data/Objects.tsv")
    list(APPEND expected mods/LUGraphics/Data/Objects.tsv)
endif()
file(GLOB_RECURSE files LIST_DIRECTORIES false RELATIVE "${root}" "${root}/*")
list(SORT files)
list(SORT expected)
if(NOT files STREQUAL expected)
    message(FATAL_ERROR "Unexpected mod package contents: ${files}")
endif()
