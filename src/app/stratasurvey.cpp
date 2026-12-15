#include "stratasurvey.h"

#include <QComboBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

QString StrataSurvey::settingKey()
{
  return u"strata/feedback/invite"_s;
}

StrataSurvey::Invitation StrataSurvey::invitation( const QString &state, QDate today )
{
  // Store only a local due date, replaced by "off" as soon as the invitation appears.
  if ( state.isEmpty() )
    return { today.addDays( 7 ).toString( Qt::ISODate ), false };
  const QDate due = QDate::fromString( state, Qt::ISODate );
  if ( due.isValid() && today >= due )
    return { u"off"_s, true };
  return { state, false };
}

namespace
{
  class SurveyDialog final : public QDialog
  {
    public:
      using QDialog::QDialog;
      bool sending = false;

      void reject() override
      {
        if ( !sending )
          QDialog::reject();
      }
  };

  QNetworkRequest surveyRequest()
  {
    QNetworkRequest request( QUrl( u"https://api.getstrata.org/v1/survey"_s ) );
    request.setHeader( QNetworkRequest::ContentTypeHeader, u"application/json"_s );
    request.setAttribute( QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual );
    request.setAttribute( QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual );
    request.setAttribute( QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual );
    request.setAttribute( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy );
    request.setTransferTimeout( 15000 );
    return request;
  }
}

QDialog *StrataSurvey::createDialog( QWidget *parent, bool italian, QNetworkAccessManager *testTransport )
{
  auto *dialog = new SurveyDialog( parent );
  dialog->setWindowTitle( italian ? u"Feedback su Strata"_s : u"Strata feedback"_s );
  dialog->setMinimumWidth( 450 );
  auto *layout = new QVBoxLayout( dialog );
  layout->setSpacing( 10 );
  auto addText = [layout]( const QString &text ) {
    auto *label = new QLabel( text );
    label->setTextFormat( Qt::PlainText );
    label->setWordWrap( true );
    layout->addWidget( label );
    return label;
  };

  const QString language = italian ? u"it"_s : u"en"_s;
  QFile resource( u":/strata/survey.json"_s );
  const QJsonArray questions = resource.open( QIODevice::ReadOnly ) ? QJsonDocument::fromJson( resource.readAll() ).array() : QJsonArray();
  const QStringList keys = { u"period"_s, u"stage"_s, u"usage"_s, u"barrier"_s };
  QMap<QString, QComboBox *> choices;
  QMap<QString, QLabel *> summaries;
  for ( const QJsonValue &entry : questions )
  {
    const QJsonObject question = entry.toObject();
    const QString key = question.value( u"key"_s ).toString();
    if ( !keys.contains( key ) || choices.contains( key ) )
      continue;
    auto *label = addText( question.value( language ).toString() );
    auto *combo = new QComboBox();
    combo->setObjectName( key );
    label->setBuddy( combo );
    if ( key != "barrier"_L1 )
      combo->addItem( italian ? u"Scegli una risposta"_s : u"Choose an answer"_s );
    const QJsonArray options = question.value( u"options"_s ).toArray();
    for ( const QJsonValue &option : options )
      combo->addItem( option[language].toString(), option[u"id"_s].toString() );
    layout->addWidget( combo );
    choices.insert( key, combo );
    auto *summary = addText( QString() );
    summary->setObjectName( key + u"Summary"_s );
    QFont font = summary->font();
    font.setBold( true );
    summary->setFont( font );
    summary->hide();
    summaries.insert( key, summary );
  }

  if ( choices.size() != keys.size() )
  {
    addText( italian ? u"Questionario non disponibile."_s : u"Survey unavailable."_s );
    return dialog;
  }

  auto *notice = addText( italian
    ? u"Partecipazione facoltativa. Con «Invia risposte» condividi solo queste scelte e il canale «desktop». Le contiamo per settimana, senza account, telemetria o dati del progetto."_s
    : u"Participation is optional. “Send answers” shares only these choices and the “desktop” channel. We count them by week, without an account, telemetry or project data."_s );
  auto *status = addText( QString() );
  status->setAccessibleName( italian ? u"Stato invio"_s : u"Submission status"_s );
  auto *buttons = new QHBoxLayout();
  layout->addLayout( buttons );
  auto button = [buttons]( const QString &id, const QString &text ) {
    auto *action = new QPushButton( text );
    action->setObjectName( id );
    action->setAutoDefault( false );
    buttons->addWidget( action );
    return action;
  };
  auto *close = button( u"close"_s, italian ? u"Chiudi"_s : u"Close"_s );
  buttons->addStretch();
  auto *review = button( u"review"_s, italian ? u"Rileggi le risposte"_s : u"Review answers"_s );
  auto *edit = button( u"edit"_s, italian ? u"Modifica"_s : u"Edit"_s );
  auto *send = button( u"send"_s, italian ? u"Invia risposte"_s : u"Send answers"_s );
  edit->hide();
  send->hide();
  QObject::connect( close, &QPushButton::clicked, dialog, &QDialog::reject );

  const auto update = [choices, review] {
    const QString stage = choices[u"stage"_s]->currentData().toString();
    auto *usage = choices[u"usage"_s];
    const bool active = stage != "downloaded"_L1 && stage != "installed"_L1;
    if ( usage->isEnabled() != active )
    {
      usage->setEnabled( active );
      usage->setCurrentIndex( active ? 0 : usage->findData( u"none"_s ) );
    }
    for ( const auto *combo : choices )
    {
      if ( combo->currentData().toString().isEmpty() )
      {
        review->setEnabled( false );
        return;
      }
    }
    review->setEnabled( true );
  };
  for ( auto *combo : choices )
    QObject::connect( combo, &QComboBox::currentIndexChanged, dialog, update );
  update();

  QObject::connect( review, &QPushButton::clicked, dialog, [=] {
    for ( const QString &key : keys )
    {
      auto *combo = choices[key];
      combo->setEnabled( false );
      combo->hide();
      summaries[key]->setText( combo->currentText() );
      summaries[key]->show();
    }
    review->hide();
    edit->show();
    send->show();
    edit->setFocus();
    status->setText( italian ? u"Controlla le scelte prima di inviarle."_s : u"Check your choices before sending."_s );
  } );
  QObject::connect( edit, &QPushButton::clicked, dialog, [=] {
    for ( const QString &key : keys )
    {
      summaries[key]->hide();
      choices[key]->setEnabled( true );
      choices[key]->show();
    }
    status->clear();
    edit->hide();
    send->hide();
    review->show();
    update();
  } );

  QObject::connect( send, &QPushButton::clicked, dialog, [=] {
    if ( dialog->sending || send->isHidden() )
      return;
    dialog->sending = true;
    edit->setEnabled( false );
    close->setEnabled( false );
    send->setEnabled( false );
    status->setText( italian ? u"Invio in corso…"_s : u"Sending…"_s );
    QJsonObject payload { { u"channel"_s, u"desktop"_s } };
    for ( const QString &key : keys )
      payload.insert( key, choices[key]->currentData().toString() );

    // Never use the application's authenticated network manager.
    auto *transport = testTransport ? testTransport : new QNetworkAccessManager( dialog );
    auto *reply = transport->post( surveyRequest(), QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
    QObject::connect( reply, &QNetworkReply::finished, dialog, [=] {
      const bool ok = reply->error() == QNetworkReply::NoError && reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt() == 200
                      && QJsonDocument::fromJson( reply->readAll() ).object().value( u"ok"_s ).toBool();
      reply->deleteLater();
      if ( !testTransport )
        transport->deleteLater();
      dialog->sending = false;
      close->setEnabled( true );
      if ( ok )
      {
        send->hide();
        edit->hide();
        notice->hide();
        close->setFocus();
        status->setText( italian ? u"Grazie! Le risposte sono state conteggiate."_s : u"Thank you! Your answers have been counted."_s );
      }
      else
      {
        send->setEnabled( true );
        edit->setEnabled( true );
        status->setText( italian ? u"Invio non confermato. Puoi riprovare manualmente."_s : u"Delivery unconfirmed. You can try again manually."_s );
      }
    } );
  } );
  return dialog;
}
