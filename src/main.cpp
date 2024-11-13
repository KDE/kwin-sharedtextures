/*
    SPDX-FileCopyrightText: 2024 Aleix Pol Gonzalez <aleix.pol_gonzalez@mbition.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <plugin.h>
#include <main.h>
#include "shared_textures_interface.h"
#include "shared_textures_interface_v2.h"

using namespace KWin;

class KWIN_EXPORT KWinSharedTexturesFactory : public PluginFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PluginFactory_iid FILE "metadata.json")
    Q_INTERFACES(KWin::PluginFactory)

public:
    explicit KWinSharedTexturesFactory() = default;

    std::unique_ptr<KWin::Plugin> create() const override;
};

std::unique_ptr<KWin::Plugin> KWinSharedTexturesFactory::create() const
{
    switch (kwinApp()->operationMode()) {
    case Application::OperationModeX11:
        return nullptr;
    case Application::OperationModeXwayland:
    case Application::OperationModeWaylandOnly:
        if (qEnvironmentVariableIntValue("KWIN_SHAREDTEXTURES_V2")) {
            qDebug() << "Initialising zmbition_shared_textures_manager_v2";
            return std::make_unique<SharedTextureManagerV2>();
        } else {
            qDebug() << "Initialising zmbition_shared_textures_manager_v1";
            return std::make_unique<SharedTextureManager>();
        }
    default:
        return nullptr;
    }
}

#include "main.moc"
