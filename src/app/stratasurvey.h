#pragma once

#include <QDate>
#include <QDialog>

class QNetworkAccessManager;

namespace StrataSurvey
{
  struct Invitation
  {
    QString state;
    bool show;
  };

  QString settingKey();
  Invitation invitation( const QString &state, QDate today );
  QDialog *createDialog( QWidget *parent, bool italian, QNetworkAccessManager *testTransport = nullptr );
}
