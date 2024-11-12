/*
    SPDX-FileCopyrightText: 2024 Aleix Pol Gonzalez <aleix.pol_gonzalez@mbition.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <plugin.h>

class SharedTextureManagerPrivate;

class SharedTextureManager : public KWin::Plugin
{
    Q_OBJECT

public:
    explicit SharedTextureManager();
    ~SharedTextureManager() override;

private:
    QScopedPointer<SharedTextureManagerPrivate> d;
};

