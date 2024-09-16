/*
    SPDX-FileCopyrightText: 2023 Aleix Pol Gonzalez <aleix.pol_gonzalez@mercedes-benz.com>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "sharedtextures.h"
#include "shared_textures_interface.h"

#include <kwinsharedtextures_logging.h>
#include <QPointer>

namespace KWin
{

SharedTextures::SharedTextures()
{
    static QPointer<SharedTextureManager> mgr;
    if (!mgr) {
        mgr = new SharedTextureManager(effects->waylandDisplay(), effects->waylandDisplay());
    }
}

} // namespace KWin

#include "moc_sharedtextures.cpp"
