# SPDX-FileCopyrightText: 2025 Aleix Pol Gonzalez <aleix.pol_gonzalez@mercedes-benz.com>
# SPDX-License-Identifier: BSD-3-Clause

kcoreaddons_add_plugin(kwin_sharedtextures INSTALL_NAMESPACE "kwin/plugins")
target_sources(kwin_sharedtextures PRIVATE
    main.cpp
    shared_textures_interface.cpp
    shared_textures_interface_v2.cpp
)
ecm_add_qtwayland_server_protocol(kwin_sharedtextures
    PROTOCOL ${MBITION_WAYLAND_PROTOCOLS_DIR}/mbition-shared-textures-unstable-v1.xml
    BASENAME mbition-shared-textures-unstable-v1
)
ecm_add_qtwayland_server_protocol(kwin_sharedtextures
    PROTOCOL ${MBITION_WAYLAND_PROTOCOLS_DIR}/mbition-shared-textures-unstable-v2.xml
    BASENAME mbition-shared-textures-unstable-v2
)

ecm_qt_declare_logging_category(kwin_sharedtextures
    HEADER kwinsharedtextures_logging.h
    IDENTIFIER KWIN_SHAREDTEXTURES
    CATEGORY_NAME kwin_sharedtextures
    DEFAULT_SEVERITY Debug
)

target_link_libraries(kwin_sharedtextures KWin::kwin)
