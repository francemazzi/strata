#include "stratasurvey.h"
#include <QComboBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>
#include <memory>

using namespace Qt::StringLiterals;

// All requests are intercepted. The test can only connect to a loopback port.
class SurveyTransport : public QNetworkAccessManager
{
  public:
    int requests = 0;
    QNetworkRequest captured;
    QByteArray payload;
    quint16 port = 0;

  protected:
    QNetworkReply *createRequest( Operation operation, const QNetworkRequest &request, QIODevice *body ) override
    {
      requests++;
      captured = request;
      payload = body ? body->peek( 1024 ) : QByteArray();
      QNetworkRequest local = request;
      local.setUrl( QUrl( u"http://127.0.0.1:%1/v1/survey"_s.arg( port ) ) );
      return QNetworkAccessManager::createRequest( operation, local, body );
    }
};

class TestStrataSurvey : public QObject
{
    Q_OBJECT

  private slots:
    void oneInvitation()
    {
      const QDate today( 2026, 12, 27 );
      auto first = StrataSurvey::invitation( QString(), today );
      QVERIFY( !first.show );
      QCOMPARE( first.state, u"2027-01-03"_s );
      QVERIFY( !StrataSurvey::invitation( first.state, today.addDays( 6 ) ).show );
      auto due = StrataSurvey::invitation( first.state, today.addDays( 7 ) );
      QVERIFY( due.show );
      QCOMPARE( due.state, u"off"_s );
      QVERIFY( !StrataSurvey::invitation( due.state, today.addDays( 90 ) ).show );
    }

    void decline()
    {
      SurveyTransport transport;
      std::unique_ptr<QDialog> dialog( StrataSurvey::createDialog( nullptr, true, &transport ) );
      dialog->show();
      auto *close = dialog->findChild<QPushButton *>( u"close"_s );
      QVERIFY( close );
      close->click();
      QCOMPARE( transport.requests, 0 );
      QVERIFY( !dialog->isVisible() );
    }

    void reviewAndSend()
    {
      SurveyTransport transport;
      QTcpServer server;
      QVERIFY( server.listen( QHostAddress::LocalHost ) );
      const quint16 staging = qEnvironmentVariableIntValue( "STRATA_TEST_LOCAL_SURVEY_PORT" );
      transport.port = server.serverPort();
      connect( &server, &QTcpServer::newConnection, &server, [&server, &transport] {
        auto *socket = server.nextPendingConnection();
        connect( socket, &QTcpSocket::readyRead, socket, [socket, &transport] {
          socket->readAll();
          socket->write( transport.requests == 1 ? "HTTP/1.1 503 Busy\r\n" : "HTTP/1.1 200 OK\r\n" );
          socket->write( "Content-Type: application/json\r\nConnection: close\r\n\r\n{\"ok\":true}" );
          socket->disconnectFromHost();
        } );
      } );
      std::unique_ptr<QDialog> dialog( StrataSurvey::createDialog( nullptr, false, &transport ) );
      dialog->show();
      const auto button = [&dialog]( QString id ) { return dialog->findChild<QPushButton *>( id ); };
      const auto field = [&dialog]( QString id ) { return dialog->findChild<QComboBox *>( id ); };
      QVERIFY( button( u"review"_s ) && button( u"send"_s ) && button( u"edit"_s ) );
      QVERIFY( !button( u"review"_s )->isEnabled() );
      auto *period = field( u"period"_s );
      auto *stage = field( u"stage"_s );
      auto *usage = field( u"usage"_s );
      QVERIFY( period && stage && usage && field( u"barrier"_s ) );
      period->setCurrentIndex( period->findData( u"7to29"_s ) );
      stage->setCurrentIndex( stage->findData( u"installed"_s ) );
      QVERIFY( !usage->isEnabled() );
      QCOMPARE( usage->currentData().toString(), u"none"_s );
      button( u"review"_s )->click();
      auto *summary = dialog->findChild<QLabel *>( u"stageSummary"_s );
      QVERIFY( summary && summary->isVisible() && stage->isHidden() );
      QCOMPARE( summary->text(), stage->currentText() );
      button( u"edit"_s )->click();
      QVERIFY( summary->isHidden() && stage->isVisible() );
      stage->setCurrentIndex( stage->findData( u"completed"_s ) );
      QVERIFY( usage->isEnabled() );
      QVERIFY( !button( u"review"_s )->isEnabled() );
      usage->setCurrentIndex( usage->findData( u"2to4"_s ) );
      button( u"review"_s )->click();
      QVERIFY( !period->isEnabled() );
      QCOMPARE( summary->text(), stage->currentText() );
      QCOMPARE( transport.requests, 0 );
      auto *send = button( u"send"_s );
      QVERIFY( send->isVisible() );
      send->click();
      send->click();
      dialog->reject();
      QVERIFY( dialog->isVisible() );
      QTRY_VERIFY( send->isEnabled() );
      QCOMPARE( transport.requests, 1 );
      const auto request = transport.captured;
      QCOMPARE( request.url(), QUrl( u"https://api.getstrata.org/v1/survey"_s ) );
      QVERIFY( !request.hasRawHeader( "Authorization" ) );
      QVERIFY( !request.hasRawHeader( "Cookie" ) );
      QCOMPARE( request.attribute( QNetworkRequest::RedirectPolicyAttribute ).toInt(), int( QNetworkRequest::ManualRedirectPolicy ) );
      QCOMPARE( request.attribute( QNetworkRequest::CookieLoadControlAttribute ).toInt(), int( QNetworkRequest::Manual ) );
      QCOMPARE( QJsonDocument::fromJson( transport.payload ), QJsonDocument::fromJson(
        R"({"channel":"desktop","period":"7to29","stage":"completed","usage":"2to4","barrier":"skip"})" ) );
      if ( staging )
        transport.port = staging;
      send->click();
      QTRY_VERIFY( send->isHidden() );
      QCOMPARE( transport.requests, 2 );
    }
};

QTEST_MAIN( TestStrataSurvey )
#include "teststratasurvey.moc"
