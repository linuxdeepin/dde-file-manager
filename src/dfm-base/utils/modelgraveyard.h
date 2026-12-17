// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MODELGRAVEYARD_H
#define MODELGRAVEYARD_H

#include <dfm-base/dfm_base_global.h>

#include <QObject>

class QAbstractItemModel;

namespace dfmbase {

namespace ModelGraveyard {

QObject *anchor();
void parkModel(QAbstractItemModel *model);
void parkAllViewModels();

}

}

#endif   // MODELGRAVEYARD_H
