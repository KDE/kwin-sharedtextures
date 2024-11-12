/*
    SPDX-FileCopyrightText: 2023 Aleix Pol Gonzalez <aleix.pol_gonzalez@mercedes-benz.com>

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
            return std::make_unique<SharedTextureManagerV2>();
        } else {
            return std::make_unique<SharedTextureManager>();
        }
    default:
        return nullptr;
    }
}

#include "main.moc"
