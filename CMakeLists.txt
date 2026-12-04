cmake_minimum_required(VERSION 3.10)

# version.txt is the single source of truth, bumped by release-please.
file(STRINGS version.txt PSPFETCH_VERSION LIMIT_COUNT 1)
project(pspfetch VERSION ${PSPFETCH_VERSION} LANGUAGES C)

add_executable(pspfetch main.c)
target_compile_options(pspfetch PRIVATE -Wall -O2)
target_compile_definitions(pspfetch PRIVATE
    PSPFETCH_VERSION="${PROJECT_VERSION}"
    VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    VERSION_MINOR=${PROJECT_VERSION_MINOR})
# psputility last: libc also pulls sceUtility stubs, which must stay contiguous.
target_link_libraries(pspfetch
    pspdebug pspdisplay pspge pspctrl psppower psprtc pspwlan pspkubridge pspsystemctrl_user psputility)

create_pbp_file(
    TARGET pspfetch
    TITLE "pspfetch"
    VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}"
    ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/ICON0.PNG"       # 144x80 game list icon
    PREVIEW_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/PIC0.PNG"     # 310x180 description overlay
    BACKGROUND_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/PIC1.PNG"  # 480x272 background
)
