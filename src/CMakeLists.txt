add_library(kwin_sharedtextures)
target_sources(kwin_sharedtextures PRIVATE
    main.cpp
    sharedtextures.cpp
    shared_textures_interface.cpp
)
ecm_add_qtwayland_server_protocol(kwin_sharedtextures
    PROTOCOL ${MBITION_WAYLAND_PROTOCOLS_DIR}/mbition-shared-textures-unstable-v1.xml
    BASENAME mbition-shared-textures-unstable-v1
)

ecm_qt_declare_logging_category(kwin_sharedtextures
    HEADER kwinsharedtextures_logging.h
    IDENTIFIER KWIN_SHAREDTEXTURES
    CATEGORY_NAME kwin_sharedtextures
    DEFAULT_SEVERITY Debug
)

target_link_libraries(kwin_sharedtextures KWin::kwin)
install(
    TARGETS
        kwin_sharedtextures

    DESTINATION
        ${KDE_INSTALL_PLUGINDIR}/kwin/effects/plugins/
)
