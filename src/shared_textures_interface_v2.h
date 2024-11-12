/*
    SPDX-FileCopyrightText: 2024 Aleix Pol Gonzalez <aleix.pol_gonzalez@mbition.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <plugin.h>

class SharedTextureManagerV2Private;

class SharedTextureManagerV2 : public KWin::Plugin
{
    Q_OBJECT

public:
    explicit SharedTextureManagerV2();
    ~SharedTextureManagerV2() override;

private:
    QScopedPointer<SharedTextureManagerV2Private> d;
};

