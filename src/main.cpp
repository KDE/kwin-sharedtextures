/*
    SPDX-FileCopyrightText: 2023 Aleix Pol Gonzalez <aleix.pol_gonzalez@mercedes-benz.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "sharedtextures.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(SharedTextures,
                              "metadata.json",
                              return SharedTextures::supported();)

} // namespace KWin

#include "main.moc"
