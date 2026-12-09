/***************************************************************************
  testqgsaimodelrouter.cpp
  ------------------------
  begin                : April 2026
***************************************************************************/

#include <memory>

#include "ai/qgsaiagentsessionmanager.h"
#include "ai/qgsaiclaudecodeauth.h"
#include "ai/qgsaicodexoauthclient.h"
#include "ai/qgsailocalservercatalog.h"
#include "ai/qgsaimodelrouter.h"
#include "ai/qgsaisecretstore.h"
#include "ai/tools/qgsaiechotool.h"
#include "ai/tools/qgsaitoolregistry.h"
#include "qgsaisecretstoretestutils.h"
#include "qgsaitestloopbackserver.h"
#include "qgsapplication.h"
#include "qgsauthmanager.h"
#include "qgsmessagelog.h"
#include "qgsnetworkaccessmanager.h"
#include "qgssettings.h"
#include "qgstest.h"

#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <qt6keychain/keychain.h>

using namespace Qt::StringLiterals;

namespace
{
  class AvailabilityTool : public QgsAiTool
  {
    public:
      AvailabilityTool( const QString &name, bool available )
        : mName( name )
        , mAvailable( available )
      {}

      QString name() const override { return mName; }
      QString description() const override { return u"test tool"_s; }
      QJsonObject schema() const override
      {
        QJsonObject schema;
        schema.insert( u"type"_s, u"object"_s );
        schema.insert( u"properties"_s, QJsonObject() );
        return schema;
      }
      QgsAiToolResult execute( const QJsonObject & ) override { return QgsAiToolResult::ok( QJsonObject() ); }
      bool isAvailable() const override { return mAvailable; }
      QString availabilityReason() const override { return u"not available"_s; }

    private:
      QString mName;
      bool mAvailable = true;
  };

  void loadEnvFileIfPresent()
  {
    QDir dir( QDir::currentPath() );
    while ( true )
    {
      const QString candidate = dir.filePath( u".env.test"_s );
      if ( QFile::exists( candidate ) )
      {
        QFile file( candidate );
        if ( file.open( QIODevice::ReadOnly | QIODevice::Text ) )
        {
          while ( !file.atEnd() )
          {
            const QString line = QString::fromUtf8( file.readLine() ).trimmed();
            if ( line.isEmpty() || line.startsWith( '#' ) || !line.contains( '=' ) )
              continue;
            const int sep = line.indexOf( '=' );
            const QString key = line.left( sep ).trimmed();
            const QString value = line.mid( sep + 1 ).trimmed();
            if ( !key.isEmpty() && !value.isEmpty() && qEnvironmentVariableIsEmpty( key.toUtf8().constData() ) )
              qputenv( key.toUtf8(), value.toUtf8() );
          }
        }
        return;
      }

      if ( !dir.cdUp() )
        return;
    }
  }

  bool waitForReply( QNetworkReply *reply, int timeoutMs = 30000 )
  {
    if ( !reply )
      return false;

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot( true );
    QObject::connect( &timer, &QTimer::timeout, &loop, &QEventLoop::quit );
    QObject::connect( reply, &QNetworkReply::finished, &loop, &QEventLoop::quit );
    timer.start( timeoutMs );
    loop.exec();
    if ( timer.isActive() )
      return true;
    reply->abort();
    return false;
  }

  /**
   * Wipes the persisted OpenRouter provider settings, stores a fake API key and
   * points the router at the loopback server. Restore by removing the
   * `ai/provider/openrouter` group (the returned scope guard's caller does it).
   */
  void configureOpenRouterForLoopback( QgsAiModelRouter &router, quint16 port, int maxRetries = 0 )
  {
    QgsSettings settings;
    settings.setValue( u"ai/provider/openrouter/apiKey"_s, u"sk-or-loopback-test"_s );
    settings.setValue( u"ai/network/maxRetries"_s, maxRetries );

    QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
    providerSettings.endpoint = u"http://127.0.0.1:%1/api/v1/chat/completions"_s.arg( port );
    providerSettings.model = u"test/model"_s;
    providerSettings.enabled = true;
    providerSettings.autoRouting = true;
    router.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, providerSettings );
  }

  void removeOpenRouterTestSettings()
  {
    QgsSettings settings;
    settings.remove( u"ai/provider/openrouter"_s );
    settings.remove( u"ai/network/maxRetries"_s );
  }

  bool configurePlanForLoopback( QgsAiModelRouter &router, quint16 port, QString *errorMessage = nullptr, int maxRetries = 0 )
  {
    if ( !router.setPlanSessionToken( u"strata-plan-loopback-token"_s, errorMessage ) )
      return false;

    QgsSettings settings;
    settings.setValue( u"ai/network/maxRetries"_s, maxRetries );

    QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::Plan );
    providerSettings.endpoint = u"http://127.0.0.1:%1/ai/messages"_s.arg( port );
    providerSettings.model = u"managed-plan"_s;
    providerSettings.enabled = true;
    router.setProviderSettings( QgsAiModelRouter::Provider::Plan, providerSettings );
    return true;
  }

  void removePlanTestSettings()
  {
    QgsSettings settings;
    settings.remove( u"ai/provider/plan"_s );
    settings.remove( u"ai/network/maxRetries"_s );
    QgsAiSecretStore::removeSecret( u"ai/provider/plan/token"_s );
  }

  QgsAiChatMessage userMessage( const QString &text )
  {
    QgsAiChatMessage message;
    message.role = QgsAiChatRole::User;
    message.content = text;
    return message;
  }

  /**
   * Points the Ollama provider at \a port with a selected model. Restore with
   * removeOllamaTestSettings().
   */
  void configureOllamaForLoopback( QgsAiModelRouter &router, quint16 port, const QString &model = u"qwen3:14b"_s )
  {
    QgsSettings settings;
    settings.setValue( u"ai/network/maxRetries"_s, 0 );

    QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::Ollama );
    providerSettings.endpoint = u"http://127.0.0.1:%1"_s.arg( port );
    providerSettings.model = model;
    providerSettings.enabled = true;
    router.setProviderSettings( QgsAiModelRouter::Provider::Ollama, providerSettings );
  }

  void removeOllamaTestSettings()
  {
    QgsSettings settings;
    settings.remove( u"ai/provider/ollama"_s );
    settings.remove( u"ai/network/maxRetries"_s );
  }

  // Minimal Ollama: one tool-capable model with a 40960-token window.
  void serveOllamaCatalog( QgsAiTestLoopbackServer &server )
  {
    server.requestHandler = []( const QByteArray &rawRequest, const QByteArray &, QgsAiTestLoopbackServer::ScriptedResponse &response ) {
      if ( rawRequest.startsWith( "GET /api/version" ) )
        response = QgsAiTestLoopbackServer::jsonResponse( 200, "OK", QByteArrayLiteral( "{\"version\":\"0.40.14\"}" ) );
      else if ( rawRequest.startsWith( "GET /api/tags" ) )
        response = QgsAiTestLoopbackServer::jsonResponse( 200, "OK", QByteArrayLiteral( "{\"models\":[{\"name\":\"qwen3:14b\",\"digest\":\"sha-qwen\"}]}" ) );
      else if ( rawRequest.startsWith( "POST /api/show" ) )
        response = QgsAiTestLoopbackServer::jsonResponse( 200, "OK", QByteArrayLiteral( "{\"capabilities\":[\"completion\",\"tools\"],\"model_info\":{\"qwen3.context_length\":40960}}" ) );
      else
        return false;
      return true;
    };
  }

  bool liveAiSmokeTestsEnabled()
  {
    return qEnvironmentVariable( "STRATA_RUN_LIVE_AI_TESTS" ).trimmed() == "1"_L1;
  }

  QgsAiTestLoopbackServer::ScriptedResponse codexOAuthResponse()
  {
    return QgsAiTestLoopbackServer::
      jsonResponse( 200, "OK", R"({"access_token":"synthetic-access","id_token":"e30.eyJodHRwczovL2FwaS5vcGVuYWkuY29tL2F1dGgiOnsiY2hhdGdwdF9hY2NvdW50X2lkIjoiZml4dHVyZS1hY2NvdW50In19.sig"})" );
  }

  [[nodiscard]] auto redirectCodexToLoopback( const QgsAiTestLoopbackServer &server )
  {
    const QString processor = QgsNetworkAccessManager::setRequestPreprocessor( [port = server.serverPort()]( QNetworkRequest *request ) {
      QUrl url = request->url();
      if ( url.host() != "auth.openai.com"_L1 && url.host() != "chatgpt.com"_L1 )
        return;
      url.setScheme( u"http"_s );
      url.setHost( u"127.0.0.1"_s );
      url.setPort( port );
      request->setUrl( url );
    } );
    return qScopeGuard( [processor]() { QgsNetworkAccessManager::removeRequestPreprocessor( processor ); } );
  }

  // Neutralizes env API-key fallbacks, wipes per-provider settings and the active
  // selection so a resolve/availability test starts from a known-empty state; the
  // returned guard restores everything (incl. the active provider) when destroyed.
  [[nodiscard]] auto isolateProviderState()
  {
    const QList<QByteArray> envNames = { "OPENAI_API_KEY", "CLAUDE_API_KEY", "ANTHROPIC_API_KEY", "OPENROUTER_API_KEY" };
    QList<QPair<QByteArray, QByteArray>> savedEnv;
    for ( const QByteArray &name : envNames )
    {
      if ( qEnvironmentVariableIsSet( name.constData() ) )
        savedEnv.append( { name, qgetenv( name.constData() ) } );
      qunsetenv( name.constData() );
    }
    QgsSettings settings;
    const QStringList groups = { u"ai/provider/openai"_s, u"ai/provider/claude"_s, u"ai/provider/openrouter"_s, u"ai/provider/codex"_s, u"ai/provider/plan"_s };
    for ( const QString &group : groups )
      settings.remove( group );
    settings.remove( u"ai/activeProvider"_s );
    return qScopeGuard( [groups, savedEnv]() {
      QgsSettings restoreSettings;
      for ( const QString &group : groups )
        restoreSettings.remove( group );
      restoreSettings.remove( u"ai/activeProvider"_s );
      restoreSettings.remove( u"ai/security/secretsMigrated_v1"_s );
      for ( const QPair<QByteArray, QByteArray> &entry : savedEnv )
        qputenv( entry.first.constData(), entry.second );
    } );
  }
} //namespace

class TestQgsAiModelRouter : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase();
    void init() { installTestSecretBackend(); }
    void claudeSubscriptionRejectsDirectHttp();
    void legacyClaudeLoginRequiresOfficialReconnect();
    void buildPayloadForOpenAi();
    void buildPayloadForOpenRouterCostOptimized();
    void buildPayloadForOpenRouterToolUseOptimized();
    void codexAutomaticUsesAccountCatalog();
    void codexKeepsPastedId();
    void codexStreamUsesResponsesEvents_data();
    void codexStreamUsesResponsesEvents();
    void apiCatalogsUseProviderCredentials();
    void extractChatGptAccountIdFromIdToken();
    void sanitizeSecrets();
    void storeApiKeyPersistsInSettings();
    void storeOpenRouterApiKeyPersistsInSettings();
    void openRouterApiKeyFromEnvironment();
    void fallbackOrderContainsOnlyUsableProviders();
    void isProviderAvailableIgnoresEnabledFlag();
    void setActiveProviderPersistsAndResolves();
    void unavailableProviderDoesNotSilentlySwitch();
    void selectingProviderDoesNotDisableOthers();
    void legacyClaudeDefaultModelMigrates();
    void clearPlanSessionTokenDisablesPlanWithoutAuthcfg();
    void toolUseDisabledOmitsToolsFromOpenAiPayload();
    void toolUseEnabledIncludesToolsForOpenAi();
    void toolUseDisabledOmitsToolsFromClaudePayload();
    void toolUseEnabledIncludesToolsForClaude();
    void allowedToolFilterCanAdvertiseNoTools();
    void planPayloadIncludesAgentMode();
    void planPayloadUsesAnthropicBlocksAndTools();
    void planPayloadUsesPromptCacheSessionAndProfileLimit();
    void unavailableToolsAreOmittedFromPayload();
    void visualContextImageIsAddedToOpenAiPayload();
    void visualContextImageIsAddedToClaudePayload();
    void visualContextImageRequiresConsent();
    void visualContextImageIsAddedToCodexPayload();
    void attachedImageIncludedInUserPayload();
    void attachedImagesAreNormalizedAndCapped();
    void preDispatchFailureIsQueued();
    void resolvedPlanEndpointDefaultsToProduction();
    void dispatchLogDoesNotExposeEndpointQuery();

    // OpenRouter chat/completions migration
    void openRouterPayloadUsesChatCompletionsMessages();
    void openRouterRequireParametersWheneverToolsPresent();
    void openRouterPayloadIncludesModelsFallbackArray();
    void openRouterToolResultRoundTripInChatFormat();
    void openRouterVisualContextUsesImageUrlObject();
    void openRouterVisualContextDeferredAfterParallelToolResults();
    void openRouterCustomResponsesEndpointKeepsLegacyFormat();
    void openRouterDefaultEndpointMigrated();
    void openRouterAutoModelMigratedOncePinnedDefault();
    void openRouterCustomEndpointKeepsAutoModelOnMigration();
    void planStreamAnthropicStyleDeltas();
    void planStreamAnthropicToolUse();
    void planNonStreamingAnthropicToolUse();
    void planEmptyStreamIsFailure();
    void planEmptyStreamRetriesThenSucceeds();

    // SSE transport & error hardening (loopback server)
    void openRouterStreamTextDeltas();
    void buildPayloadForOllamaUsesNativeChatFormat();
    void ollamaContextWindowIsCappedToTheModel();
    void ollamaAvailabilityFollowsTheServer();
    void ollamaStreamDeliversTextWithoutCredentials();
    void ollamaStreamToolCallsCarryObjectArguments();
    void ollamaOutOfContextWithoutTextFails();
    void ollamaStoppedServerGivesActionableError();
    void ollamaMissingModelIsExplained();
    void ollamaHistoryBudgetFitsTheContextWindow();
    void ollamaSlowModelLoadOutlastsTheNetworkTimeout();
    void ollamaLiveToolRoundTrip();
    void openRouterStreamToolCallDeltasAccumulateByIndex();
    void openRouterStreamFinishReasonErrorFails();
    void openRouterStreamFinishReasonLengthWithToolCallFails();
    void openRouterStreamWithoutFinishChunkHandlesToolArguments();
    void openRouterNonStreamingToolCalls();
    void keepAliveCommentLinesAreIgnored();
    void malformedSseDataLineIsLoggedAndSkipped();
    void midStreamErrorEventFailsRequest();
    void retryHonorsRetryAfterHeader();
    void http408IsRetriable();
    void http402MapsToCreditsMessage();
    void http403ModerationIncludesReasons();
    void http503MapsToNoProviderMessage();

    // Usage/cost accounting
    void openRouterUsageParsedFromFinalStreamChunk();
    void openRouterUsageParsedFromNonStreamingBody();

    void liveStoredOpenRouterRequest();
    void liveOpenAiRequest();
    void liveClaudeRequest();
    void liveOpenRouterRequest();
};

void TestQgsAiModelRouter::initTestCase()
{
  loadEnvFileIfPresent();
}

void TestQgsAiModelRouter::claudeSubscriptionRejectsDirectHttp()
{
  const auto guard = isolateProviderState();
  QgsAiModelRouter router;
  QString error;
  QVERIFY( !router.setCredentialMode( QgsAiModelRouter::Provider::Claude, QgsAiModelRouter::CredentialMode::OAuth, &error ) );
  auto provider = router.providerSettings( QgsAiModelRouter::Provider::Claude );
  provider.credentialMode = QgsAiModelRouter::CredentialMode::ClaudeCode;
  router.setProviderSettings( QgsAiModelRouter::Provider::Claude, provider );
  QNetworkRequest request( QUrl( u"https://api.anthropic.com/v1/messages"_s ) );
  QVERIFY( !router.applyAuthentication( QgsAiModelRouter::Provider::Claude, request, &error ) );
  QVERIFY( !request.hasRawHeader( "Authorization" ) );
  QVERIFY( !request.hasRawHeader( "anthropic-beta" ) );
  qputenv( "CLAUDE_CODE_OAUTH_TOKEN", "sk-ant-oat01-retired-test" );
  const auto env = qScopeGuard( []() { qunsetenv( "CLAUDE_CODE_OAUTH_TOKEN" ); } );
  QVERIFY( !router.storeApiKey( QgsAiModelRouter::Provider::Claude, u"sk-ant-oat01-retired-test"_s, &error ) );
  QVERIFY( !router.buildRequestPayload( QgsAiModelRouter::Provider::Claude, {}, false ).contains( "You are Claude Code" ) );
}

void TestQgsAiModelRouter::legacyClaudeLoginRequiresOfficialReconnect()
{
  const auto guard = isolateProviderState();
  QVERIFY( QgsAiSecretStore::writeSecret( u"ai/provider/claude/login/refreshToken"_s, u"refresh-kept"_s ) );
  QgsSettings settings;
  settings.setValue( u"ai/provider/claude/credentialMode"_s, u"oauth"_s );
  settings.setValue( u"ai/provider/claude/enabled"_s, true );
  settings.setValue( u"ai/provider/claude/subscriptionToken"_s, u"retired-token"_s );
  settings.setValue( u"ai/activeProvider"_s, u"Claude"_s );
  QgsAiModelRouter router;
  QVERIFY( router.requiresProviderSelection() );
  QVERIFY( !router.hasStoredOAuthRefreshToken( QgsAiModelRouter::Provider::Claude ) );
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::Claude ).credentialMode, QgsAiModelRouter::CredentialMode::ClaudeCode );
  QVERIFY( !settings.contains( u"ai/provider/claude/subscriptionToken"_s ) );
  QgsAiModelRouter reloaded;
  QVERIFY( reloaded.requiresProviderSelection() );
  QVERIFY( !reloaded.hasStoredOAuthRefreshToken( QgsAiModelRouter::Provider::Claude ) );
  QCOMPARE( reloaded.providerSettings( QgsAiModelRouter::Provider::Claude ).credentialMode, QgsAiModelRouter::CredentialMode::ClaudeCode );
}

void TestQgsAiModelRouter::buildPayloadForOpenAi()
{
  QgsAiModelRouter router;
  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QByteArray payload = router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, true );
  const QJsonDocument doc = QJsonDocument::fromJson( payload );
  QVERIFY( doc.isObject() );
  const QJsonObject object = doc.object();
  QCOMPARE( object.value( u"stream"_s ).toBool(), true );
  QCOMPARE( object.value( u"model"_s ).toString(), u"gpt-4.1-mini"_s );
  QVERIFY( object.contains( u"input"_s ) );
}

void TestQgsAiModelRouter::buildPayloadForOpenRouterCostOptimized()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( [&settings]() { settings.remove( u"ai/provider/openrouter"_s ); } );

  QgsAiModelRouter router;
  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { message }, true ) ).object();
  QCOMPARE( object.value( u"stream"_s ).toBool(), true );
  // Default model is pinned to a strong tool-calling model, not openrouter/auto.
  QCOMPARE( object.value( u"model"_s ).toString(), u"anthropic/claude-sonnet-4.6"_s );
  // Chat Completions wire format: messages, not the beta Responses input array.
  QVERIFY( object.contains( u"messages"_s ) );
  QVERIFY( !object.contains( u"input"_s ) );
  QVERIFY( object.value( u"max_tokens"_s ).toInt() > 0 );

  const QJsonObject provider = object.value( u"provider"_s ).toObject();
  QCOMPARE( provider.value( u"sort"_s ).toString(), u"price"_s );
  QCOMPARE( provider.value( u"data_collection"_s ).toString(), u"deny"_s );
  QCOMPARE( provider.value( u"allow_fallbacks"_s ).toBool(), true );
  // No tools advertised: require_parameters is not needed.
  QVERIFY( !provider.contains( u"require_parameters"_s ) );
}

void TestQgsAiModelRouter::buildPayloadForOpenRouterToolUseOptimized()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( [&settings]() { settings.remove( u"ai/provider/openrouter"_s ); } );

  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );
  router.setOpenRouterRoutingProfile( QgsAiModelRouter::OpenRouterRoutingProfile::ToolUseOptimized );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { message }, false ) ).object();
  QVERIFY( object.contains( u"tools"_s ) );
  QCOMPARE( object.value( u"tool_choice"_s ).toString(), u"auto"_s );

  // Chat Completions tools are nested under a function object.
  const QJsonArray tools = object.value( u"tools"_s ).toArray();
  QVERIFY( !tools.isEmpty() );
  const QJsonObject firstTool = tools.at( 0 ).toObject();
  QCOMPARE( firstTool.value( u"type"_s ).toString(), u"function"_s );
  QCOMPARE( firstTool.value( u"function"_s ).toObject().value( u"name"_s ).toString(), u"echo"_s );
  QVERIFY( firstTool.value( u"function"_s ).toObject().contains( u"parameters"_s ) );

  const QJsonObject provider = object.value( u"provider"_s ).toObject();
  QCOMPARE( provider.value( u"require_parameters"_s ).toBool(), true );
  QCOMPARE( provider.value( u"data_collection"_s ).toString(), u"deny"_s );
  QCOMPARE( provider.value( u"allow_fallbacks"_s ).toBool(), true );
  QVERIFY( !provider.contains( u"sort"_s ) );
}

void TestQgsAiModelRouter::codexAutomaticUsesAccountCatalog()
{
  const auto guard = isolateProviderState();
  QgsSettings().setValue( u"ai/provider/codex/model"_s, u"gpt-5.4"_s );
  QgsAiSecretStore::useForSession( QgsAiCodexOAuthClient::refreshTokenSettingKey(), u"synthetic-refresh"_s );
  const auto clear = qScopeGuard( []() { QgsAiCodexOAuthClient::clearRefreshToken(); } );

  QgsAiTestLoopbackServer server;
  QVERIFY( server.listen( QHostAddress::LocalHost ) );
  server.responses = {
    codexOAuthResponse(),
    QgsAiTestLoopbackServer::jsonResponse( 200, "OK", R"({"models":[{"slug":"hidden","visibility":"hide"},{"slug":"account-model","display_name":"Account model","visibility":"list","supported_in_api":false}]})" ),
    QgsAiTestLoopbackServer::jsonResponse( 200, "OK", R"({"output":[{"type":"message","content":[{"type":"output_text","text":"ok"}]}]})" ),
    QgsAiTestLoopbackServer::jsonResponse( 400, "Bad Request", R"({"error":{"message":"Model is not available","code":"model_not_found"}})" ),
    QgsAiTestLoopbackServer::jsonResponse( 200, "OK", R"({"models":[{"slug":"new-account-model","visibility":"list"}]})" )
  };
  const auto removeProcessor = redirectCodexToLoopback( server );

  QgsAiModelRouter router;
  using Provider = QgsAiModelRouter::Provider;
  router.setActiveProvider( Provider::Codex );
  QVERIFY( router.providerSettings( Provider::Codex ).model.isEmpty() );
  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;
  QSignalSpy finished( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( Provider::Codex, { message }, false );
  QTRY_COMPARE( finished.count(), 1 );
  QVERIFY( finished.at( 0 ).at( 1 ).toBool() );
  QCOMPARE( server.requestCount, 3 );
  QVERIFY( server.rawRequests.at( 1 ).startsWith( "GET /backend-api/codex/models?client_version=" ) );
  QVERIFY( server.rawRequests.at( 1 ).toLower().contains( "chatgpt-account-id: fixture-account" ) );
  QVERIFY( server.rawRequests.at( 2 ).startsWith( "POST /backend-api/codex/responses " ) );
  QCOMPARE( QJsonDocument::fromJson( server.lastRequestBody() ).object().value( u"model"_s ).toString(), u"account-model"_s );
  QVERIFY( router.providerSettings( Provider::Codex ).model.isEmpty() );

  auto codex = router.providerSettings( Provider::Codex );
  codex.model = u"missing-model"_s;
  router.setProviderSettings( Provider::Codex, codex );
  router.startChatRequest( Provider::Codex, { message }, false );
  QTRY_COMPARE( finished.count(), 2 );
  QVERIFY( !finished.at( 1 ).at( 1 ).toBool() );
  QVERIFY( finished.at( 1 ).at( 4 ).toString().contains( u"code=model_not_found"_s ) );
  const auto *catalog = router.providerCatalog( QgsAiProviderModelCatalog::Source::Codex );
  QTRY_VERIFY( !catalog->models().isEmpty() && catalog->models().first().id == "new-account-model"_L1 );
  QCOMPARE( server.requestCount, 5 );
  QCOMPARE( QJsonDocument::fromJson( server.requestBodies.at( 3 ) ).object().value( u"model"_s ).toString(), u"missing-model"_s );
}

void TestQgsAiModelRouter::codexStreamUsesResponsesEvents_data()
{
  QTest::addColumn<QByteArray>( "contentType" );
  QTest::addColumn<QByteArrayList>( "chunks" );
  QTest::addColumn<QString>( "expectedText" );
  QTest::addColumn<QString>( "expectedError" );
  QTest::addColumn<bool>( "expectToolCall" );

  const QByteArrayList reply = {
    ": keep alive\r\n\r\nev",
    "ent: response.created\r\ndata: {\"type\":\"response.created\"}\r\n\r\n",
    "event: response.output_text.delta\ndata: {\"type\":\"response.output_text.delta\",\"delta\":\"Caff\xc3",
    "\xa8\"}\n\ndata: {\"type\":\"response.reasoning_text.delta\",\"delta\":\"private reasoning\"}\n\n",
    "data: {\"type\":\"response.output_text.delta\",\"delta\":\" pronto\"}\n\n",
    "data: {\"type\":\"response.completed\",\"response\":{\"model\":\"served-model\",\"usage\":{\"input_tokens\":6,\"output_tokens\":2}}}"
  };
  const QString expected = u"Caffè pronto"_s;
  QTest::newRow( "plain-content-type" ) << QByteArray( "text/plain; charset=utf-8" ) << reply << expected << QString() << false;
  QTest::newRow( "event-stream-content-type" ) << QByteArray( "text/event-stream" ) << reply << expected << QString() << false;
  QTest::newRow( "no-content-type" ) << QByteArray() << reply << expected << QString() << false;
  QTest::newRow( "empty-stream" ) << QByteArray( "text/plain" ) << QByteArrayList { "data: [DONE]\n\n" } << QString() << u"without text or tool calls"_s << false;
  QTest::newRow( "malformed-stream" ) << QByteArray( "text/plain" ) << QByteArrayList { "data: {broken json}\n\n" } << QString() << u"malformed streaming response"_s << false;
  QTest::newRow( "stream-error" )
    << QByteArray( "text/plain" )
    << QByteArrayList { "data: {\"type\":\"response.failed\",\"response\":{\"error\":{\"message\":\"synthetic upstream failure\"}}}\n\n" }
    << QString()
    << u"synthetic upstream failure"_s
    << false;
  QTest::newRow( "tool-call" )
    << QByteArray( "text/plain" )
    << QByteArrayList{
         "data: {\"type\":\"response.output_item.added\",\"output_index\":0,\"item\":{\"type\":\"function_call\",\"call_id\":\"call_fixture\",\"name\":\"echo\"}}\n\n",
         "data: {\"type\":\"response.function_call_arguments.delta\",\"output_index\":0,\"delta\":\"{\\\"text\\\":\\\"ciao\\\"}\"}\n\n",
         reply.last(),
       }
    << QString() << QString() << true;
}

void TestQgsAiModelRouter::codexStreamUsesResponsesEvents()
{
  QFETCH( QByteArray, contentType );
  QFETCH( QByteArrayList, chunks );
  QFETCH( QString, expectedText );
  QFETCH( QString, expectedError );
  QFETCH( bool, expectToolCall );

  const auto isolate = isolateProviderState();
  QgsAiSecretStore::useForSession( QgsAiCodexOAuthClient::refreshTokenSettingKey(), u"synthetic-refresh"_s );
  const auto clear = qScopeGuard( []() { QgsAiCodexOAuthClient::clearRefreshToken(); } );
  QgsSettings settings;
  const QString retriesKey = u"ai/network/maxRetries"_s;
  const QVariant previousRetries = settings.value( retriesKey );
  settings.setValue( retriesKey, 0 );
  const auto restoreRetries = qScopeGuard( [&]() {
    if ( previousRetries.isValid() )
      settings.setValue( retriesKey, previousRetries );
    else
      settings.remove( retriesKey );
  } );

  QgsAiTestLoopbackServer server;
  QVERIFY( server.listen( QHostAddress::LocalHost ) );
  const auto removeProcessor = redirectCodexToLoopback( server );
  QgsAiTestLoopbackServer::ScriptedResponse response;
  if ( !contentType.isEmpty() )
    response.headers.append( { QByteArrayLiteral( "Content-Type" ), contentType } );
  response.sseChunks = chunks;
  response.interChunkDelayMs = 50;
  server.responses = { codexOAuthResponse(), response };

  QgsAiModelRouter router;
  using Provider = QgsAiModelRouter::Provider;
  router.setActiveProvider( Provider::Codex );
  auto codex = router.providerSettings( Provider::Codex );
  codex.model = u"account-model"_s;
  router.setProviderSettings( Provider::Codex, codex );
  QSignalSpy progress( &router, &QgsAiModelRouter::requestProgress );
  QSignalSpy finished( &router, &QgsAiModelRouter::requestFinished );
  QSignalSpy toolCalls( &router, &QgsAiModelRouter::toolCallsRequested );
  QSignalSpy usage( &router, &QgsAiModelRouter::usageReported );
  router.startChatRequest( Provider::Codex, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finished.count() + toolCalls.count(), 1, 10000 );
  QCOMPARE( server.requestCount, 2 );
  QString streamedText;
  for ( const QList<QVariant> &event : progress )
    streamedText += event.at( 1 ).toString();
  QCOMPARE( streamedText, expectedText );

  if ( expectToolCall )
  {
    QCOMPARE( finished.count(), 0 );
    const auto args = toolCalls.at( 0 );
    QVERIFY( args.at( 2 ).toString().isEmpty() );
    const auto calls = args.at( 3 ).value<QList<QgsAiToolCall>>();
    QCOMPARE( calls.size(), 1 );
    QCOMPARE( calls.first().id, u"call_fixture"_s );
    QCOMPARE( calls.first().name, u"echo"_s );
    QCOMPARE( calls.first().args.value( u"text"_s ).toString(), u"ciao"_s );
  }
  else
  {
    QCOMPARE( toolCalls.count(), 0 );
    const auto args = finished.at( 0 );
    QCOMPARE( args.at( 1 ).toBool(), expectedError.isEmpty() );
    QCOMPARE( args.at( 3 ).toString(), expectedText );
    QVERIFY2( args.at( 4 ).toString().contains( expectedError ), qPrintable( args.at( 4 ).toString() ) );
  }
  if ( expectedError.isEmpty() )
  {
    QCOMPARE( usage.count(), 1 );
    QCOMPARE( usage.at( 0 ).at( 2 ).toString(), u"served-model"_s );
    QCOMPARE( usage.at( 0 ).at( 3 ).value<QgsAiUsage>().promptTokens, static_cast<qint64>( 6 ) );
  }
}

void TestQgsAiModelRouter::codexKeepsPastedId()
{
  const auto guard = isolateProviderState();
  using Provider = QgsAiModelRouter::Provider;
  QgsAiModelRouter router;
  QgsAiModelRouter::ProviderSettings codexSettings = router.providerSettings( Provider::Codex );
  codexSettings.model = u"  a-new-model-id  "_s;
  router.setProviderSettings( Provider::Codex, codexSettings );

  // A custom ID stays selected through a restart and is sent unchanged.
  QgsAiModelRouter reloaded;
  QCOMPARE( reloaded.providerSettings( Provider::Codex ).model, u"a-new-model-id"_s );
  const QJsonObject object = QJsonDocument::fromJson( reloaded.buildRequestPayload( Provider::Codex, {}, true ) ).object();
  QCOMPARE( object.value( u"model"_s ).toString(), u"a-new-model-id"_s );
  QVERIFY( object.value( u"stream"_s ).toBool() );
  QVERIFY( object.contains( u"input"_s ) );
}

void TestQgsAiModelRouter::apiCatalogsUseProviderCredentials()
{
  const auto guard = isolateProviderState();
  QgsAiTestLoopbackServer server;
  QVERIFY( server.listen( QHostAddress::LocalHost ) );
  server.requestHandler = []( const QByteArray &request, const QByteArray &, QgsAiTestLoopbackServer::ScriptedResponse &response ) {
    if ( request.startsWith( "GET /api/openai/v1/models " ) && request.contains( "Bearer openai-catalog-test" ) )
      response = QgsAiTestLoopbackServer::jsonResponse( 200, "OK", R"({"data":[{"id":"gpt-image-fixture"},{"id":"gpt-new-fixture"}]})" );
    else if ( request.startsWith( "GET /api/anthropic/v1/models?" ) && request.contains( "anthropic-catalog-test" ) )
      response = QgsAiTestLoopbackServer::jsonResponse( 200, "OK", R"({"data":[{"id":"claude-old","lifecycle":"retired"},{"id":"claude-new","display_name":"New Claude","lifecycle":"active"}]})" );
    else
      response = QgsAiTestLoopbackServer::jsonResponse( 401, "Unauthorized", "{}" );
    return true;
  };
  const QString processor = QgsNetworkAccessManager::setRequestPreprocessor( [&server]( QNetworkRequest *request ) {
    QUrl url = request->url();
    if ( url.host() != "api.openai.com"_L1 && url.host() != "api.anthropic.com"_L1 )
      return;
    url.setPath( ( url.host() == "api.openai.com"_L1 ? u"/api/openai"_s : u"/api/anthropic"_s ) + url.path() );
    url.setScheme( u"http"_s );
    url.setHost( u"127.0.0.1"_s );
    url.setPort( server.serverPort() );
    request->setUrl( url );
  } );
  const auto removeProcessor = qScopeGuard( [processor]() { QgsNetworkAccessManager::removeRequestPreprocessor( processor ); } );

  QgsAiModelRouter router;
  using Provider = QgsAiModelRouter::Provider;
  using Source = QgsAiProviderModelCatalog::Source;
  QVERIFY( router.storeApiKey( Provider::OpenAi, u"openai-catalog-test"_s ) );
  QVERIFY( router.storeApiKey( Provider::Claude, u"anthropic-catalog-test"_s ) );
  router.refreshProviderCatalogs();
  QTRY_COMPARE( server.requestCount, 2 );
  const auto *openAi = router.providerCatalog( Source::OpenAi );
  const auto *claude = router.providerCatalog( Source::Anthropic );
  QTRY_COMPARE( openAi->models().size(), 1 );
  QTRY_COMPARE( claude->models().size(), 1 );
  QCOMPARE( openAi->models().first().id, u"gpt-new-fixture"_s );
  QCOMPARE( claude->models().first().id, u"claude-new"_s );
  QCOMPARE( claude->models().first().label, u"New Claude"_s );
}

void TestQgsAiModelRouter::extractChatGptAccountIdFromIdToken()
{
  const auto encode = []( const QJsonObject &object ) { return QJsonDocument( object ).toJson( QJsonDocument::Compact ).toBase64( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals ); };

  QJsonObject authClaims;
  authClaims.insert( u"chatgpt_account_id"_s, u"account-test-123"_s );
  QJsonObject payload;
  payload.insert( u"https://api.openai.com/auth"_s, authClaims );

  const QString idToken = QString::fromLatin1( encode( QJsonObject( { { u"alg"_s, u"none"_s } } ) ) ) + '.'_L1 + QString::fromLatin1( encode( payload ) ) + u".signature"_s;

  QCOMPARE( QgsAiCodexOAuthClient::extractChatGptAccountId( idToken ), u"account-test-123"_s );
}

void TestQgsAiModelRouter::sanitizeSecrets()
{
  QgsAiModelRouter router;
  const QString raw = u"Authorization: Bearer sk-verysecrettoken and x-api-key: abc123 and sk-or-openroutersecret"_s;
  const QString sanitized = router.sanitizeErrorText( raw );
  QVERIFY( !sanitized.contains( u"verysecrettoken"_s ) );
  QVERIFY( !sanitized.contains( u"abc123"_s ) );
  QVERIFY( !sanitized.contains( u"openroutersecret"_s ) );
  QVERIFY( sanitized.contains( u"REDACTED"_s ) );
}

void TestQgsAiModelRouter::storeApiKeyPersistsInSettings()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openai"_s );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( router.storeApiKey( QgsAiModelRouter::Provider::OpenAi, u"sk-test-local-storage"_s, &error ), qPrintable( error ) );

  QgsAiModelRouter reloadedRouter;
  QNetworkRequest request( QUrl( u"https://api.openai.com/v1/responses"_s ) );
  QVERIFY2( reloadedRouter.applyAuthentication( QgsAiModelRouter::Provider::OpenAi, request, &error ), qPrintable( error ) );
  QCOMPARE( request.rawHeader( "Authorization" ), QByteArray( "Bearer sk-test-local-storage" ) );
  QVERIFY( reloadedRouter.providerSettings( QgsAiModelRouter::Provider::OpenAi ).enabled );

  settings.remove( u"ai/provider/openai"_s );
}

void TestQgsAiModelRouter::storeOpenRouterApiKeyPersistsInSettings()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( router.storeApiKey( QgsAiModelRouter::Provider::OpenRouter, u"sk-or-test-local-storage"_s, &error ), qPrintable( error ) );

  QgsAiModelRouter reloadedRouter;
  QNetworkRequest request( QUrl( u"https://openrouter.ai/api/v1/responses"_s ) );
  QVERIFY2( reloadedRouter.applyAuthentication( QgsAiModelRouter::Provider::OpenRouter, request, &error ), qPrintable( error ) );
  QCOMPARE( request.rawHeader( "Authorization" ), QByteArray( "Bearer sk-or-test-local-storage" ) );
  QVERIFY( reloadedRouter.providerSettings( QgsAiModelRouter::Provider::OpenRouter ).enabled );

  settings.remove( u"ai/provider/openrouter"_s );
}

void TestQgsAiModelRouter::openRouterApiKeyFromEnvironment()
{
  QgsSettings settings;
  const QString apiKeyKey = u"ai/provider/openrouter/apiKey"_s;
  const bool hadApiKeySetting = settings.contains( apiKeyKey );
  const QVariant savedApiKey = settings.value( apiKeyKey );
  const bool hadEnv = qEnvironmentVariableIsSet( "OPENROUTER_API_KEY" );
  const QByteArray savedEnv = qgetenv( "OPENROUTER_API_KEY" );
  const auto restore = qScopeGuard( [&settings, apiKeyKey, hadApiKeySetting, savedApiKey, hadEnv, savedEnv]() {
    if ( hadApiKeySetting )
      settings.setValue( apiKeyKey, savedApiKey );
    else
      settings.remove( apiKeyKey );

    qunsetenv( "OPENROUTER_API_KEY" );
    if ( hadEnv )
      qputenv( "OPENROUTER_API_KEY", savedEnv );
  } );

  settings.remove( apiKeyKey );
  qputenv( "OPENROUTER_API_KEY", "sk-or-test-env" );

  QgsAiModelRouter router;
  QString error;
  QNetworkRequest request( QUrl( u"https://openrouter.ai/api/v1/responses"_s ) );
  QVERIFY2( router.applyAuthentication( QgsAiModelRouter::Provider::OpenRouter, request, &error ), qPrintable( error ) );
  QCOMPARE( request.rawHeader( "Authorization" ), QByteArray( "Bearer sk-or-test-env" ) );
}

void TestQgsAiModelRouter::fallbackOrderContainsOnlyUsableProviders()
{
  // initTestCase loads .env.test: neutralize the env fallbacks so this test
  // controls exactly which providers count as configured.
  const QList<QByteArray> envNames = { "OPENAI_API_KEY", "CLAUDE_API_KEY", "ANTHROPIC_API_KEY", "OPENROUTER_API_KEY" };
  QList<QPair<QByteArray, QByteArray>> savedEnv;
  for ( const QByteArray &name : envNames )
  {
    if ( qEnvironmentVariableIsSet( name.constData() ) )
      savedEnv.append( { name, qgetenv( name.constData() ) } );
    qunsetenv( name.constData() );
  }
  QgsSettings settings;
  const QStringList groups = { u"ai/provider/openai"_s, u"ai/provider/claude"_s, u"ai/provider/openrouter"_s, u"ai/provider/codex"_s, u"ai/provider/plan"_s };
  for ( const QString &group : groups )
    settings.remove( group );
  settings.remove( u"ai/activeProvider"_s );
  const auto restore = qScopeGuard( [&settings, groups, savedEnv]() {
    for ( const QString &group : groups )
      settings.remove( group );
    settings.remove( u"ai/activeProvider"_s );
    settings.remove( u"ai/security/secretsMigrated_v1"_s );
    for ( const QPair<QByteArray, QByteArray> &entry : savedEnv )
      qputenv( entry.first.constData(), entry.second );
  } );

  // Nothing configured: the chain is EMPTY (no blind attempts).
  {
    QgsAiModelRouter router;
    QgsAiAgentSessionManager manager( &router, nullptr, nullptr );
    QVERIFY( manager.providerFallbackOrder().isEmpty() );
    QVERIFY( !router.isProviderUsable( QgsAiModelRouter::Provider::OpenAi ) );
  }

  // Configuring credentials does not select a service or authorize failover.
  {
    QgsAiModelRouter router;
    QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenRouter, u"sk-or-fallback-test"_s ) );
    QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::Claude, u"sk-ant-fallback-test"_s ) );

    QVERIFY( router.isProviderUsable( QgsAiModelRouter::Provider::OpenRouter ) );
    QVERIFY( router.isProviderUsable( QgsAiModelRouter::Provider::Claude ) );
    QVERIFY( !router.isProviderUsable( QgsAiModelRouter::Provider::OpenAi ) );
    QVERIFY( !router.isProviderUsable( QgsAiModelRouter::Provider::Codex ) );
    QVERIFY( !router.isProviderUsable( QgsAiModelRouter::Provider::Plan ) );

    QgsAiAgentSessionManager manager( &router, nullptr, nullptr );
    QVERIFY( manager.providerFallbackOrder().isEmpty() );
    router.setActiveProvider( QgsAiModelRouter::Provider::OpenRouter );
    const QList<QgsAiModelRouter::Provider> order = manager.providerFallbackOrder();
    QCOMPARE( order.size(), 1 );
    QCOMPARE( order.at( 0 ), QgsAiModelRouter::Provider::OpenRouter );
  }
}

void TestQgsAiModelRouter::isProviderAvailableIgnoresEnabledFlag()
{
  const auto guard = isolateProviderState();

  QgsAiModelRouter router;
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenAi, u"sk-available-test"_s ) );

  // A synced provider can be explicitly disabled (i.e. not the active choice) yet
  // must still count as "available" so the picker keeps offering its models.
  QgsAiModelRouter::ProviderSettings s = router.providerSettings( QgsAiModelRouter::Provider::OpenAi );
  s.enabled = false;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenAi, s );

  QVERIFY( router.isProviderAvailable( QgsAiModelRouter::Provider::OpenAi ) );
  QVERIFY( !router.isProviderUsable( QgsAiModelRouter::Provider::OpenAi ) );
  // OpenRouter has no credential at all: not available, not usable.
  QVERIFY( !router.isProviderAvailable( QgsAiModelRouter::Provider::OpenRouter ) );
}

void TestQgsAiModelRouter::setActiveProviderPersistsAndResolves()
{
  const auto guard = isolateProviderState();

  QgsAiModelRouter router;
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenRouter, u"sk-or-active-test"_s ) );
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::Claude, u"sk-ant-active-test"_s ) );

  // Claude is lower priority than OpenRouter in the fallback chain, but an explicit
  // active selection must win.
  router.setActiveProvider( QgsAiModelRouter::Provider::Claude );
  QCOMPARE( router.resolveProvider(), QgsAiModelRouter::Provider::Claude );

  // The choice survives a reload (a fresh router instance reads ai/activeProvider).
  QgsAiModelRouter reloaded;
  QCOMPARE( reloaded.resolveProvider(), QgsAiModelRouter::Provider::Claude );
}

void TestQgsAiModelRouter::unavailableProviderDoesNotSilentlySwitch()
{
  const auto guard = isolateProviderState();

  QgsAiModelRouter router;
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenRouter, u"sk-or-fallback-active-test"_s ) );

  // Codex has no token. Another saved API key must not trigger paid requests.
  router.setActiveProvider( QgsAiModelRouter::Provider::Codex );
  QVERIFY( !router.isProviderUsable( QgsAiModelRouter::Provider::Codex ) );
  QCOMPARE( router.resolveProvider(), QgsAiModelRouter::Provider::Codex );
}

void TestQgsAiModelRouter::selectingProviderDoesNotDisableOthers()
{
  const auto guard = isolateProviderState();

  QgsAiModelRouter router;
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenRouter, u"sk-or-switch-test"_s ) );
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::Claude, u"sk-ant-switch-test"_s ) );

  // Mimic the dock's onModelSelected: set the chosen model + mark it active, WITHOUT
  // touching the other providers.
  QgsAiModelRouter::ProviderSettings s = router.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
  s.model = u"openrouter/auto"_s;
  s.enabled = true;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, s );
  router.setActiveProvider( QgsAiModelRouter::Provider::OpenRouter );

  QCOMPARE( router.resolveProvider(), QgsAiModelRouter::Provider::OpenRouter );
  // Claude was not disabled, so it remains synced and ready for an instant switch back.
  QVERIFY( router.isProviderUsable( QgsAiModelRouter::Provider::Claude ) );
  QVERIFY( router.isProviderAvailable( QgsAiModelRouter::Provider::Claude ) );
}

void TestQgsAiModelRouter::legacyClaudeDefaultModelMigrates()
{
  const auto guard = isolateProviderState();

  QgsSettings settings;
  settings.setValue( u"ai/provider/claude/model"_s, u"claude-sonnet-4-20250514"_s );

  QgsAiModelRouter router;
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::Claude ).model, QgsAiModelRouter::defaultClaudeModel() );

  // Explicit choices are preserved.
  QgsAiModelRouter::ProviderSettings s = router.providerSettings( QgsAiModelRouter::Provider::Claude );
  s.model = u"claude-opus-4-8"_s;
  router.setProviderSettings( QgsAiModelRouter::Provider::Claude, s );
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::Claude ).model, u"claude-opus-4-8"_s );
}

void TestQgsAiModelRouter::clearPlanSessionTokenDisablesPlanWithoutAuthcfg()
{
  const auto guard = isolateProviderState();

  QgsAuthManager *authManager = QgsApplication::authManager();
  QVERIFY( authManager );

  QgsAiModelRouter router;
  QgsAiModelRouter::ProviderSettings planSettings = router.providerSettings( QgsAiModelRouter::Provider::Plan );
  planSettings.endpoint = u"http://127.0.0.1:1234/ai/messages"_s;
  router.setProviderSettings( QgsAiModelRouter::Provider::Plan, planSettings );

  const QByteArray savedEnvToken = qgetenv( "STRATA_PLAN_TOKEN" );
  qunsetenv( "STRATA_PLAN_TOKEN" );
  const auto restoreEnvToken = qScopeGuard( [savedEnvToken]() {
    if ( !savedEnvToken.isEmpty() )
      qputenv( "STRATA_PLAN_TOKEN", savedEnvToken );
  } );

  QString error;
  // Never-prompt storage: succeeds regardless of the vault state (the secret
  // store falls back to cleartext settings when the vault is locked).
  QVERIFY2( router.setPlanSessionToken( u"strata-plan-token"_s, &error ), qPrintable( error ) );
  QVERIFY( router.isProviderAvailable( QgsAiModelRouter::Provider::Plan ) );
  QVERIFY( router.providerSettings( QgsAiModelRouter::Provider::Plan ).enabled );
  QCOMPARE( router.planSessionToken(), u"strata-plan-token"_s );

  QVERIFY2( router.clearPlanSessionToken( &error ), qPrintable( error ) );
  QVERIFY( router.planSessionToken().isEmpty() );
  if ( !authManager->isDisabled() )
    QVERIFY( !authManager->existsAuthSetting( u"ai/provider/plan/token"_s ) );
  QVERIFY( !router.isProviderAvailable( QgsAiModelRouter::Provider::Plan ) );
  QVERIFY( !router.providerSettings( QgsAiModelRouter::Provider::Plan ).enabled );
}

void TestQgsAiModelRouter::toolUseDisabledOmitsToolsFromOpenAiPayload()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( false );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, false ) ).object();
  QVERIFY( !object.contains( u"tools"_s ) );
  QVERIFY( !object.contains( u"tool_choice"_s ) );
}

void TestQgsAiModelRouter::toolUseEnabledIncludesToolsForOpenAi()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, false ) ).object();
  QVERIFY( object.contains( u"tools"_s ) );
  QCOMPARE( object.value( u"tool_choice"_s ).toString(), u"auto"_s );
  const QJsonArray tools = object.value( u"tools"_s ).toArray();
  QVERIFY( !tools.isEmpty() );
  QCOMPARE( tools.at( 0 ).toObject().value( u"name"_s ).toString(), u"echo"_s );
}

void TestQgsAiModelRouter::toolUseDisabledOmitsToolsFromClaudePayload()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( false );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Claude, { message }, false ) ).object();
  QVERIFY( !object.contains( u"tools"_s ) );
}

void TestQgsAiModelRouter::toolUseEnabledIncludesToolsForClaude()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Claude, { message }, false ) ).object();
  QVERIFY( object.contains( u"tools"_s ) );
  const QJsonArray tools = object.value( u"tools"_s ).toArray();
  QVERIFY( !tools.isEmpty() );
  QCOMPARE( tools.at( 0 ).toObject().value( u"name"_s ).toString(), u"echo"_s );
}

void TestQgsAiModelRouter::allowedToolFilterCanAdvertiseNoTools()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );
  router.setAllowedTools( QStringList() );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject openAiObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, false ) ).object();
  QVERIFY( !openAiObject.contains( u"tools"_s ) );
  QVERIFY( !openAiObject.contains( u"tool_choice"_s ) );

  const QJsonObject codexObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Codex, { message }, false ) ).object();
  QVERIFY( !codexObject.contains( u"tools"_s ) );
  QVERIFY( !codexObject.contains( u"tool_choice"_s ) );
}

void TestQgsAiModelRouter::planPayloadIncludesAgentMode()
{
  QgsAiModelRouter router;
  router.setAgentMode( u"ask_before_edits"_s );
  router.setPlanAgentRunId( u"run_123"_s );
  router.setPlanClientSessionId( u"desktop_456"_s );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject planObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Plan, { message }, true ) ).object();
  QCOMPARE( planObject.value( u"agent_mode"_s ).toString(), u"ask_before_edits"_s );
  QCOMPARE( planObject.value( u"agentRunId"_s ).toString(), u"run_123"_s );
  QCOMPARE( planObject.value( u"agentClientSessionId"_s ).toString(), u"desktop_456"_s );

  const QJsonObject openAiObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, true ) ).object();
  QVERIFY( !openAiObject.contains( u"agent_mode"_s ) );
  QVERIFY( !openAiObject.contains( u"agentRunId"_s ) );
}

void TestQgsAiModelRouter::planPayloadUsesAnthropicBlocksAndTools()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );
  router.setAgentMode( u"ask_before_edits"_s );

  QgsAiChatMessage system;
  system.role = QgsAiChatRole::System;
  system.content = u"system prompt"_s;

  QgsAiChatMessage user;
  user.role = QgsAiChatRole::User;
  user.content = u"find roads"_s;

  QVariantMap toolArgs;
  toolArgs.insert( u"query"_s, u"roads"_s );
  QVariantMap toolCall;
  toolCall.insert( u"id"_s, u"toolu_1"_s );
  toolCall.insert( u"name"_s, u"catalog_search"_s );
  toolCall.insert( u"args"_s, toolArgs );

  QgsAiChatMessage assistant;
  assistant.role = QgsAiChatRole::Assistant;
  assistant.content = u"I will search."_s;
  assistant.metadata.insert( u"tool_calls"_s, QVariantList { toolCall } );

  QgsAiChatMessage toolResult;
  toolResult.role = QgsAiChatRole::Tool;
  toolResult.content = u"{\"items\":[]}"_s;
  toolResult.metadata.insert( u"tool_call_id"_s, u"toolu_1"_s );

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Plan, { system, user, assistant, toolResult }, true ) ).object();
  QCOMPARE( object.value( u"agent_mode"_s ).toString(), u"ask_before_edits"_s );
  QCOMPARE( object.value( u"system"_s ).toString(), u"system prompt"_s );
  QVERIFY( object.contains( u"tools"_s ) );
  QVERIFY( !object.contains( u"tool_choice"_s ) );
  QCOMPARE( object.value( u"tools"_s ).toArray().at( 0 ).toObject().value( u"name"_s ).toString(), u"echo"_s );

  const QJsonArray messages = object.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 3 );
  QCOMPARE( messages.at( 0 ).toObject().value( u"role"_s ).toString(), u"user"_s );
  QCOMPARE( messages.at( 0 ).toObject().value( u"content"_s ).toArray().at( 0 ).toObject().value( u"type"_s ).toString(), u"text"_s );

  const QJsonArray assistantContent = messages.at( 1 ).toObject().value( u"content"_s ).toArray();
  QCOMPARE( assistantContent.at( 0 ).toObject().value( u"type"_s ).toString(), u"text"_s );
  const QJsonObject toolUse = assistantContent.at( 1 ).toObject();
  QCOMPARE( toolUse.value( u"type"_s ).toString(), u"tool_use"_s );
  QCOMPARE( toolUse.value( u"id"_s ).toString(), u"toolu_1"_s );
  QCOMPARE( toolUse.value( u"name"_s ).toString(), u"catalog_search"_s );
  QCOMPARE( toolUse.value( u"input"_s ).toObject().value( u"query"_s ).toString(), u"roads"_s );

  QCOMPARE( messages.at( 2 ).toObject().value( u"role"_s ).toString(), u"user"_s );
  const QJsonObject resultBlock = messages.at( 2 ).toObject().value( u"content"_s ).toArray().at( 0 ).toObject();
  QCOMPARE( resultBlock.value( u"type"_s ).toString(), u"tool_result"_s );
  QCOMPARE( resultBlock.value( u"tool_use_id"_s ).toString(), u"toolu_1"_s );
  QCOMPARE( resultBlock.value( u"content"_s ).toString(), u"{\"items\":[]}"_s );
}

void TestQgsAiModelRouter::planPayloadUsesPromptCacheSessionAndProfileLimit()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/plan/promptCacheEpoch"_s );
  const auto cleanup = qScopeGuard( [&settings]() { settings.remove( u"ai/provider/plan/promptCacheEpoch"_s ); } );

  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );
  QgsAiModelRouter router;
  QgsAiModelRouter::ProviderSettings plan = router.providerSettings( QgsAiModelRouter::Provider::Plan );
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );
  router.setPlanConversationId( u"chat-a"_s );

  const auto payloadForModel = [&router, &plan]( const QString &model ) {
    plan.model = model;
    router.setProviderSettings( QgsAiModelRouter::Provider::Plan, plan );
    return QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Plan, { userMessage( u"hello"_s ) }, true ) ).object();
  };

  QCOMPARE( payloadForModel( u"google/gemini-3.5-flash"_s ).value( u"max_tokens"_s ).toInt(), 16384 );
  QCOMPARE( payloadForModel( u"anthropic/claude-sonnet-4.6"_s ).value( u"max_tokens"_s ).toInt(), 16384 );
  const QJsonObject first = payloadForModel( u"anthropic/claude-opus-4.7"_s );
  QCOMPARE( first.value( u"max_tokens"_s ).toInt(), 32768 );
  QVERIFY( first.value( u"session_id"_s ).toString().endsWith( ":chat-a"_L1 ) );

  router.resetPlanPromptCacheSession();
  const QJsonObject second = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Plan, { userMessage( u"hello"_s ) }, true ) ).object();
  QVERIFY( second.value( u"session_id"_s ).toString() != first.value( u"session_id"_s ).toString() );
}

void TestQgsAiModelRouter::unavailableToolsAreOmittedFromPayload()
{
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<AvailabilityTool>( u"run_python"_s, false ) );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, false ) ).object();
  QVERIFY( !object.contains( u"tools"_s ) );
  QVERIFY( !object.contains( u"tool_choice"_s ) );
}

void TestQgsAiModelRouter::visualContextImageIsAddedToOpenAiPayload()
{
  QgsSettings settings;
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"canvas.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::red );
  QVERIFY( image.save( imagePath, "PNG" ) );

  QgsAiChatMessage toolMessage;
  toolMessage.role = QgsAiChatRole::Tool;
  toolMessage.content = u"{\"image\":{\"path\":\"canvas.png\"}}"_s;
  toolMessage.metadata.insert( u"tool_call_id"_s, u"call_1"_s );
  toolMessage.metadata.insert( u"visual_context_image_path"_s, imagePath );
  toolMessage.metadata.insert( u"visual_context_mime_type"_s, u"image/png"_s );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { toolMessage }, false ) ).object();
  const QJsonArray input = object.value( u"input"_s ).toArray();
  QCOMPARE( input.size(), 2 );
  QCOMPARE( input.at( 0 ).toObject().value( u"type"_s ).toString(), u"function_call_output"_s );

  const QJsonArray content = input.at( 1 ).toObject().value( u"content"_s ).toArray();
  bool hasImage = false;
  for ( const QJsonValue &value : content )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "input_image"_L1 )
    {
      hasImage = true;
      QVERIFY( block.value( u"image_url"_s ).toString().startsWith( "data:image/png;base64,"_L1 ) );
    }
  }
  QVERIFY( hasImage );

  settings.remove( u"strata/visual_context/image_send_consent"_s );
  settings.remove( u"geoai/visual_context/image_send_consent"_s );
}

void TestQgsAiModelRouter::visualContextImageIsAddedToClaudePayload()
{
  QgsSettings settings;
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"canvas.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::blue );
  QVERIFY( image.save( imagePath, "PNG" ) );

  QgsAiChatMessage toolMessage;
  toolMessage.role = QgsAiChatRole::Tool;
  toolMessage.content = u"{\"image\":{\"path\":\"canvas.png\"}}"_s;
  toolMessage.metadata.insert( u"tool_call_id"_s, u"toolu_1"_s );
  toolMessage.metadata.insert( u"visual_context_image_path"_s, imagePath );
  toolMessage.metadata.insert( u"visual_context_mime_type"_s, u"image/png"_s );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Claude, { toolMessage }, false ) ).object();
  const QJsonArray messages = object.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 1 );
  const QJsonArray content = messages.at( 0 ).toObject().value( u"content"_s ).toArray();
  QCOMPARE( content.size(), 1 );
  const QJsonObject toolResult = content.at( 0 ).toObject();
  QCOMPARE( toolResult.value( u"type"_s ).toString(), u"tool_result"_s );
  const QJsonArray resultContent = toolResult.value( u"content"_s ).toArray();

  bool hasImage = false;
  for ( const QJsonValue &value : resultContent )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "image"_L1 )
    {
      hasImage = true;
      const QJsonObject source = block.value( u"source"_s ).toObject();
      QCOMPARE( source.value( u"media_type"_s ).toString(), u"image/png"_s );
      QVERIFY( !source.value( u"data"_s ).toString().isEmpty() );
    }
  }
  QVERIFY( hasImage );

  settings.remove( u"strata/visual_context/image_send_consent"_s );
  settings.remove( u"geoai/visual_context/image_send_consent"_s );
}

void TestQgsAiModelRouter::visualContextImageRequiresConsent()
{
  QgsSettings settings;
  settings.remove( u"strata/visual_context/image_send_consent"_s );
  settings.remove( u"geoai/visual_context/image_send_consent"_s );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"canvas.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::green );
  QVERIFY( image.save( imagePath, "PNG" ) );

  QgsAiChatMessage toolMessage;
  toolMessage.role = QgsAiChatRole::Tool;
  toolMessage.content = u"{\"image\":{\"path\":\"canvas.png\"}}"_s;
  toolMessage.metadata.insert( u"tool_call_id"_s, u"call_1"_s );
  toolMessage.metadata.insert( u"visual_context_image_path"_s, imagePath );
  toolMessage.metadata.insert( u"visual_context_mime_type"_s, u"image/png"_s );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { toolMessage }, false ) ).object();
  const QString payloadText = QString::fromUtf8( QJsonDocument( object ).toJson( QJsonDocument::Compact ) );
  QVERIFY( !payloadText.contains( u"input_image"_s ) );
  QVERIFY( !payloadText.contains( u"data:image/png;base64"_s ) );
}

void TestQgsAiModelRouter::visualContextImageIsAddedToCodexPayload()
{
  QgsSettings settings;
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"canvas.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::green );
  QVERIFY( image.save( imagePath, "PNG" ) );

  QgsAiChatMessage toolMessage;
  toolMessage.role = QgsAiChatRole::Tool;
  toolMessage.content = u"{\"image\":{\"path\":\"canvas.png\"}}"_s;
  toolMessage.metadata.insert( u"tool_call_id"_s, u"call_1"_s );
  toolMessage.metadata.insert( u"visual_context_image_path"_s, imagePath );
  toolMessage.metadata.insert( u"visual_context_mime_type"_s, u"image/png"_s );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Codex, { toolMessage }, false ) ).object();
  const QJsonArray input = object.value( u"input"_s ).toArray();
  QCOMPARE( input.size(), 2 );
  QCOMPARE( input.at( 0 ).toObject().value( u"type"_s ).toString(), u"function_call_output"_s );

  const QJsonArray content = input.at( 1 ).toObject().value( u"content"_s ).toArray();
  bool hasImage = false;
  for ( const QJsonValue &value : content )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "input_image"_L1 )
    {
      hasImage = true;
      QVERIFY( block.value( u"image_url"_s ).toString().startsWith( "data:image/png;base64,"_L1 ) );
    }
  }
  QVERIFY( hasImage );

  settings.remove( u"strata/visual_context/image_send_consent"_s );
  settings.remove( u"geoai/visual_context/image_send_consent"_s );
}

void TestQgsAiModelRouter::attachedImageIncludedInUserPayload()
{
  QgsSettings settings;
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"attachment.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::magenta );
  QVERIFY( image.save( imagePath, "PNG" ) );

  QgsAiChatMessage userMessage;
  userMessage.role = QgsAiChatRole::User;
  userMessage.content = u"What is in this screenshot?"_s;
  userMessage.metadata.insert( u"attached_image_paths"_s, QStringList { imagePath } );
  userMessage.metadata.insert( u"attached_image_mime_types"_s, QVariantList { u"image/png"_s } );

  QgsAiModelRouter router;
  const QJsonObject openAiObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { userMessage }, false ) ).object();
  const QJsonArray openAiInput = openAiObject.value( u"input"_s ).toArray();
  QCOMPARE( openAiInput.size(), 1 );
  const QJsonArray openAiContent = openAiInput.at( 0 ).toObject().value( u"content"_s ).toArray();
  bool hasOpenAiImage = false;
  for ( const QJsonValue &value : openAiContent )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "input_image"_L1 )
    {
      hasOpenAiImage = true;
      QVERIFY( block.value( u"image_url"_s ).toString().startsWith( "data:image/png;base64,"_L1 ) );
    }
  }
  QVERIFY( hasOpenAiImage );

  const QJsonObject claudeObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Claude, { userMessage }, false ) ).object();
  const QJsonArray claudeMessages = claudeObject.value( u"messages"_s ).toArray();
  QCOMPARE( claudeMessages.size(), 1 );
  const QJsonArray claudeContent = claudeMessages.at( 0 ).toObject().value( u"content"_s ).toArray();
  bool hasClaudeImage = false;
  for ( const QJsonValue &value : claudeContent )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "image"_L1 )
      hasClaudeImage = true;
  }
  QVERIFY( hasClaudeImage );

  const QJsonObject openRouterObject = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage }, false ) ).object();
  const QJsonArray openRouterMessages = openRouterObject.value( u"messages"_s ).toArray();
  QCOMPARE( openRouterMessages.size(), 1 );
  const QJsonValue openRouterContentValue = openRouterMessages.at( 0 ).toObject().value( u"content"_s );
  QVERIFY( openRouterContentValue.isArray() );
  bool hasChatCompletionImage = false;
  for ( const QJsonValue &value : openRouterContentValue.toArray() )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "image_url"_L1 )
      hasChatCompletionImage = true;
  }
  QVERIFY( hasChatCompletionImage );

  settings.remove( u"strata/visual_context/image_send_consent"_s );
  settings.remove( u"geoai/visual_context/image_send_consent"_s );
}

void TestQgsAiModelRouter::attachedImagesAreNormalizedAndCapped()
{
  QgsSettings settings;
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );
  const auto cleanup = qScopeGuard( [&settings]() {
    settings.remove( u"strata/visual_context/image_send_consent"_s );
    settings.remove( u"geoai/visual_context/image_send_consent"_s );
  } );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  QStringList imagePaths;
  for ( int i = 0; i < 5; ++i )
  {
    const QString path = tempDir.filePath( u"large-%1.png"_s.arg( i ) );
    QImage image( 3000, 1200, QImage::Format_RGB32 );
    image.fill( QColor::fromHsv( i * 40, 220, 180 ) );
    QVERIFY( image.save( path, "PNG" ) );
    imagePaths << path;
  }

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"Inspect these images"_s;
  message.metadata.insert( u"attached_image_paths"_s, imagePaths );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenAi, { message }, false ) ).object();
  const QJsonArray content = object.value( u"input"_s ).toArray().first().toObject().value( u"content"_s ).toArray();
  int imageCount = 0;
  qint64 totalBytes = 0;
  for ( const QJsonValue &value : content )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() != "input_image"_L1 )
      continue;
    ++imageCount;
    const QString dataUrl = block.value( u"image_url"_s ).toString();
    QVERIFY( dataUrl.startsWith( "data:image/jpeg;base64,"_L1 ) );
    const QByteArray bytes = QByteArray::fromBase64( dataUrl.mid( dataUrl.indexOf( ','_L1 ) + 1 ).toLatin1() );
    QVERIFY( !bytes.isEmpty() );
    QVERIFY( bytes.size() <= 1536 * 1024 );
    totalBytes += bytes.size();
    const QImage normalized = QImage::fromData( bytes, "JPEG" );
    QVERIFY( !normalized.isNull() );
    QVERIFY( std::max( normalized.width(), normalized.height() ) <= 2048 );
  }
  QCOMPARE( imageCount, 4 );
  QVERIFY( totalBytes <= 5 * 1024 * 1024 );
}

void TestQgsAiModelRouter::preDispatchFailureIsQueued()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/plan"_s );

  QgsAiModelRouter router;
  QgsAiModelRouter::ProviderSettings planSettings = router.providerSettings( QgsAiModelRouter::Provider::Plan );
  planSettings.endpoint = u"https://example.invalid/ai/messages"_s;
  planSettings.enabled = true;
  router.setProviderSettings( QgsAiModelRouter::Provider::Plan, planSettings );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;
  const QString requestId = router.startChatRequest( QgsAiModelRouter::Provider::Plan, { message }, false );

  QVERIFY( !requestId.isEmpty() );
  QCOMPARE( finishedSpy.count(), 0 );
  QVERIFY( router.hasActiveRequest( requestId ) );

  QTRY_COMPARE( finishedSpy.count(), 1 );
  QVERIFY( !router.hasActiveRequest( requestId ) );

  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 0 ).toString(), requestId );
  QCOMPARE( args.at( 1 ).toBool(), false );
  QCOMPARE( args.at( 2 ).toString(), u"Plan Account"_s );
  QVERIFY( args.at( 4 ).toString().contains( u"endpoint is not configured"_s, Qt::CaseInsensitive ) );

  settings.remove( u"ai/provider/plan"_s );
}

void TestQgsAiModelRouter::resolvedPlanEndpointDefaultsToProduction()
{
  const QString prod = QgsAiModelRouter::defaultPlanEndpoint();
  QCOMPARE( prod, u"https://api.getstrata.org/ai/messages"_s );
  const QByteArray savedEnv = qgetenv( "STRATA_PLAN_ENDPOINT" );
  qunsetenv( "STRATA_PLAN_ENDPOINT" );
  const auto restoreEnv = qScopeGuard( [savedEnv]() {
    if ( !savedEnv.isEmpty() )
      qputenv( "STRATA_PLAN_ENDPOINT", savedEnv );
  } );

  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( QString() ), prod );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( u"http://localhost:3001/ai/messages"_s ), u"http://localhost:3001/ai/messages"_s );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( u"http://127.0.0.1:3001/ai/messages"_s ), u"http://127.0.0.1:3001/ai/messages"_s );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( u"https://example.invalid/ai/messages"_s ), prod );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( u"https://strata-be-372580174147.europe-west1.run.app/ai/messages"_s ), prod );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( u"https://strata-be-bobznhj7xa-ew.a.run.app/ai/messages"_s ), prod );
  const QString custom = u"https://custom.example.org/ai/messages"_s;
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( custom ), custom );
  const QString differentPath = u"https://strata-be-372580174147.europe-west1.run.app/custom"_s;
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( differentPath ), differentPath );

  qputenv( "STRATA_PLAN_ENDPOINT", "http://localhost:3001/ai/messages" );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( prod ), u"http://localhost:3001/ai/messages"_s );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( u"https://strata-be-372580174147.europe-west1.run.app/ai/messages"_s ), u"http://localhost:3001/ai/messages"_s );

  qunsetenv( "STRATA_PLAN_ENDPOINT" );
  QCOMPARE( QgsAiModelRouter::resolvedPlanEndpoint( prod ), prod );
}

void TestQgsAiModelRouter::dispatchLogDoesNotExposeEndpointQuery()
{
  QgsSettings settings;
  const QString apiKeyKey = u"ai/provider/openai/apiKey"_s;
  const QString endpointKey = u"ai/provider/openai/endpoint"_s;
  const QString modelKey = u"ai/provider/openai/model"_s;
  const QString enabledKey = u"ai/provider/openai/enabled"_s;
  const QVariant savedApiKey = settings.value( apiKeyKey );
  const QVariant savedEndpoint = settings.value( endpointKey );
  const QVariant savedModel = settings.value( modelKey );
  const QVariant savedEnabled = settings.value( enabledKey );

  auto restoreSetting = [&settings]( const QString &key, const QVariant &value ) {
    if ( value.isValid() )
      settings.setValue( key, value );
    else
      settings.remove( key );
  };
  const auto restoreSettings = qScopeGuard( [&]() {
    restoreSetting( apiKeyKey, savedApiKey );
    restoreSetting( endpointKey, savedEndpoint );
    restoreSetting( modelKey, savedModel );
    restoreSetting( enabledKey, savedEnabled );
  } );

  QgsAiModelRouter router;
  router.storeApiKey( QgsAiModelRouter::Provider::OpenAi, u"test-key"_s );
  QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::OpenAi );
  providerSettings.endpoint = u"http://127.0.0.1:9/v1/responses?token=secret-query&path=/Users/francesco/private"_s;
  providerSettings.model = u"gpt-4.1-mini"_s;
  providerSettings.enabled = true;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenAi, providerSettings );

  QSignalSpy logSpy( QgsApplication::messageLog(), &QgsMessageLog::messageReceivedWithFormat );

  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"hello"_s;
  const QString requestId = router.startChatRequest( QgsAiModelRouter::Provider::OpenAi, { message }, false );
  QTRY_VERIFY( std::any_of( logSpy.cbegin(), logSpy.cend(), []( const QList<QVariant> &args ) { return args.at( 0 ).toString().contains( u"Dispatching request"_s ); } ) );
  router.cancelRequest( requestId );

  bool foundDispatchLog = false;
  for ( const QList<QVariant> &args : logSpy )
  {
    const QString logMessage = args.at( 0 ).toString();
    if ( !logMessage.contains( u"Dispatching request"_s ) )
      continue;
    foundDispatchLog = true;
    QVERIFY( logMessage.contains( u"endpointHost=127.0.0.1"_s ) );
    QVERIFY( !logMessage.contains( u"secret-query"_s ) );
    QVERIFY( !logMessage.contains( u"/Users/francesco/private"_s ) );
  }
  QVERIFY( foundDispatchLog );
}

void TestQgsAiModelRouter::openRouterPayloadUsesChatCompletionsMessages()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiModelRouter router;

  QgsAiChatMessage systemMessage;
  systemMessage.role = QgsAiChatRole::System;
  systemMessage.content = u"you are a GIS assistant"_s;

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { systemMessage, userMessage( u"hello"_s ) }, true ) ).object();
  QVERIFY( !object.contains( u"input"_s ) );

  const QJsonArray messages = object.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 2 );
  QCOMPARE( messages.at( 0 ).toObject().value( u"role"_s ).toString(), u"system"_s );
  QCOMPARE( messages.at( 0 ).toObject().value( u"content"_s ).toString(), u"you are a GIS assistant"_s );
  QCOMPARE( messages.at( 1 ).toObject().value( u"role"_s ).toString(), u"user"_s );
  QCOMPARE( messages.at( 1 ).toObject().value( u"content"_s ).toString(), u"hello"_s );
}

void TestQgsAiModelRouter::openRouterRequireParametersWheneverToolsPresent()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );
  // Cost-optimized profile: tools still force require_parameters so OpenRouter
  // never routes to a provider that drops the tools parameter.
  router.setOpenRouterRoutingProfile( QgsAiModelRouter::OpenRouterRoutingProfile::CostOptimized );

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false ) ).object();
  const QJsonObject provider = object.value( u"provider"_s ).toObject();
  QCOMPARE( provider.value( u"require_parameters"_s ).toBool(), true );
  QCOMPARE( provider.value( u"sort"_s ).toString(), u"price"_s );
}

void TestQgsAiModelRouter::openRouterPayloadIncludesModelsFallbackArray()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiModelRouter router;

  // Pinned model + autoRouting: models fallback array ending in openrouter/auto.
  const QJsonObject pinned = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false ) ).object();
  const QJsonArray fallbackModels = pinned.value( u"models"_s ).toArray();
  QCOMPARE( fallbackModels.size(), 2 );
  QCOMPARE( fallbackModels.at( 0 ).toString(), u"anthropic/claude-sonnet-4.6"_s );
  QCOMPARE( fallbackModels.at( 1 ).toString(), u"openrouter/auto"_s );

  // Explicit openrouter/auto: no fallback array needed.
  QgsAiModelRouter::ProviderSettings autoSettings = router.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
  autoSettings.model = u"openrouter/auto"_s;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, autoSettings );
  const QJsonObject autoRouted = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false ) ).object();
  QVERIFY( !autoRouted.contains( u"models"_s ) );

  // Auto-routing disabled: no provider preferences and no fallback array.
  QgsAiModelRouter::ProviderSettings manualSettings = router.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
  manualSettings.model = u"anthropic/claude-sonnet-4.6"_s;
  manualSettings.autoRouting = false;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, manualSettings );
  const QJsonObject manual = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false ) ).object();
  QVERIFY( !manual.contains( u"models"_s ) );
  QVERIFY( !manual.contains( u"provider"_s ) );
}

void TestQgsAiModelRouter::openRouterToolResultRoundTripInChatFormat()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiModelRouter router;

  QgsAiChatMessage assistantMessage;
  assistantMessage.role = QgsAiChatRole::Assistant;
  assistantMessage.content = QString();
  QVariantMap call;
  call.insert( u"id"_s, u"call_1"_s );
  call.insert( u"name"_s, u"echo"_s );
  QVariantMap args;
  args.insert( u"text"_s, u"hi"_s );
  call.insert( u"args"_s, args );
  assistantMessage.metadata.insert( u"tool_calls"_s, QVariantList() << call );

  QgsAiChatMessage toolMessage;
  toolMessage.role = QgsAiChatRole::Tool;
  toolMessage.content = u"{\"echoed\":\"hi\"}"_s;
  toolMessage.metadata.insert( u"tool_call_id"_s, u"call_1"_s );

  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"echo hi"_s ), assistantMessage, toolMessage }, false ) ).object();
  const QJsonArray messages = object.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 3 );

  const QJsonObject assistant = messages.at( 1 ).toObject();
  QCOMPARE( assistant.value( u"role"_s ).toString(), u"assistant"_s );
  // Tool-call-only turns carry null content.
  QVERIFY( assistant.value( u"content"_s ).isNull() );
  const QJsonArray toolCalls = assistant.value( u"tool_calls"_s ).toArray();
  QCOMPARE( toolCalls.size(), 1 );
  const QJsonObject toolCall = toolCalls.at( 0 ).toObject();
  QCOMPARE( toolCall.value( u"id"_s ).toString(), u"call_1"_s );
  QCOMPARE( toolCall.value( u"type"_s ).toString(), u"function"_s );
  const QJsonObject function = toolCall.value( u"function"_s ).toObject();
  QCOMPARE( function.value( u"name"_s ).toString(), u"echo"_s );
  const QJsonObject parsedArgs = QJsonDocument::fromJson( function.value( u"arguments"_s ).toString().toUtf8() ).object();
  QCOMPARE( parsedArgs.value( u"text"_s ).toString(), u"hi"_s );

  const QJsonObject toolResult = messages.at( 2 ).toObject();
  QCOMPARE( toolResult.value( u"role"_s ).toString(), u"tool"_s );
  QCOMPARE( toolResult.value( u"tool_call_id"_s ).toString(), u"call_1"_s );
  QCOMPARE( toolResult.value( u"content"_s ).toString(), u"{\"echoed\":\"hi\"}"_s );
}

void TestQgsAiModelRouter::openRouterVisualContextUsesImageUrlObject()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );
  const auto cleanup = qScopeGuard( [&settings]() {
    removeOpenRouterTestSettings();
    settings.remove( u"strata/visual_context/image_send_consent"_s );
    settings.remove( u"geoai/visual_context/image_send_consent"_s );
  } );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"canvas.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::red );
  QVERIFY( image.save( imagePath, "PNG" ) );

  QgsAiChatMessage toolMessage;
  toolMessage.role = QgsAiChatRole::Tool;
  toolMessage.content = u"{\"image\":{\"path\":\"canvas.png\"}}"_s;
  toolMessage.metadata.insert( u"tool_call_id"_s, u"call_1"_s );
  toolMessage.metadata.insert( u"visual_context_image_path"_s, imagePath );
  toolMessage.metadata.insert( u"visual_context_mime_type"_s, u"image/png"_s );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { toolMessage }, false ) ).object();
  const QJsonArray messages = object.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 2 );
  QCOMPARE( messages.at( 0 ).toObject().value( u"role"_s ).toString(), u"tool"_s );

  // Chat Completions image blocks use the nested image_url object form.
  const QJsonArray content = messages.at( 1 ).toObject().value( u"content"_s ).toArray();
  bool hasImage = false;
  for ( const QJsonValue &value : content )
  {
    const QJsonObject block = value.toObject();
    if ( block.value( u"type"_s ).toString() == "image_url"_L1 )
    {
      hasImage = true;
      QVERIFY( block.value( u"image_url"_s ).toObject().value( u"url"_s ).toString().startsWith( "data:image/png;base64,"_L1 ) );
    }
  }
  QVERIFY( hasImage );
}

void TestQgsAiModelRouter::openRouterVisualContextDeferredAfterParallelToolResults()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  settings.setValue( u"strata/visual_context/image_send_consent"_s, true );
  const auto cleanup = qScopeGuard( [&settings]() {
    removeOpenRouterTestSettings();
    settings.remove( u"strata/visual_context/image_send_consent"_s );
    settings.remove( u"geoai/visual_context/image_send_consent"_s );
  } );

  QTemporaryDir tempDir;
  QVERIFY( tempDir.isValid() );
  const QString imagePath = tempDir.filePath( u"canvas.png"_s );
  QImage image( 2, 2, QImage::Format_ARGB32 );
  image.fill( Qt::red );
  QVERIFY( image.save( imagePath, "PNG" ) );

  // Parallel tool-call turn: the visual-context image belongs to the FIRST call,
  // but every tool message must stay adjacent to the assistant tool_calls turn.
  QgsAiChatMessage assistantMessage;
  assistantMessage.role = QgsAiChatRole::Assistant;
  QVariantMap callA;
  callA.insert( u"id"_s, u"call_a"_s );
  callA.insert( u"name"_s, u"capture_map_canvas"_s );
  callA.insert( u"args"_s, QVariantMap() );
  QVariantMap callB;
  callB.insert( u"id"_s, u"call_b"_s );
  callB.insert( u"name"_s, u"echo"_s );
  callB.insert( u"args"_s, QVariantMap() );
  assistantMessage.metadata.insert( u"tool_calls"_s, QVariantList() << callA << callB );

  QgsAiChatMessage toolMessageA;
  toolMessageA.role = QgsAiChatRole::Tool;
  toolMessageA.content = u"{\"image\":{\"path\":\"canvas.png\"}}"_s;
  toolMessageA.metadata.insert( u"tool_call_id"_s, u"call_a"_s );
  toolMessageA.metadata.insert( u"visual_context_image_path"_s, imagePath );
  toolMessageA.metadata.insert( u"visual_context_mime_type"_s, u"image/png"_s );

  QgsAiChatMessage toolMessageB;
  toolMessageB.role = QgsAiChatRole::Tool;
  toolMessageB.content = u"{\"echoed\":true}"_s;
  toolMessageB.metadata.insert( u"tool_call_id"_s, u"call_b"_s );

  QgsAiModelRouter router;
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { assistantMessage, toolMessageA, toolMessageB }, false ) ).object();
  const QJsonArray messages = object.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 4 );
  QCOMPARE( messages.at( 0 ).toObject().value( u"role"_s ).toString(), u"assistant"_s );
  QCOMPARE( messages.at( 1 ).toObject().value( u"role"_s ).toString(), u"tool"_s );
  // The second tool message must directly follow the first — the image user
  // message is deferred to after the tool block.
  QCOMPARE( messages.at( 2 ).toObject().value( u"role"_s ).toString(), u"tool"_s );
  QCOMPARE( messages.at( 2 ).toObject().value( u"tool_call_id"_s ).toString(), u"call_b"_s );
  QCOMPARE( messages.at( 3 ).toObject().value( u"role"_s ).toString(), u"user"_s );
  const QString lastMessageText = QString::fromUtf8( QJsonDocument( messages.at( 3 ).toObject() ).toJson( QJsonDocument::Compact ) );
  QVERIFY( lastMessageText.contains( u"image_url"_s ) );
}

void TestQgsAiModelRouter::openRouterCustomResponsesEndpointKeepsLegacyFormat()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiModelRouter router;
  QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
  providerSettings.endpoint = u"https://my-gateway.example.com/api/v1/responses"_s;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, providerSettings );

  // Escape hatch: custom /responses endpoints keep the legacy Responses wire format.
  const QJsonObject object = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true ) ).object();
  QVERIFY( object.contains( u"input"_s ) );
  QVERIFY( !object.contains( u"messages"_s ) );
}

void TestQgsAiModelRouter::openRouterDefaultEndpointMigrated()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  // Simulate a pre-migration profile pointing at the beta Responses endpoint.
  settings.setValue( u"ai/provider/openrouter/endpoint"_s, u"https://openrouter.ai/api/v1/responses"_s );

  QgsAiModelRouter router;
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::OpenRouter ).endpoint, u"https://openrouter.ai/api/v1/chat/completions"_s );
  QVERIFY( settings.value( u"ai/provider/openrouter/defaultModelMigrated_v1"_s ).toBool() );
  QCOMPARE( settings.value( u"ai/provider/openrouter/endpoint"_s ).toString(), u"https://openrouter.ai/api/v1/chat/completions"_s );
}

void TestQgsAiModelRouter::openRouterAutoModelMigratedOncePinnedDefault()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  // Pre-migration profile on the unpinned auto router model.
  settings.setValue( u"ai/provider/openrouter/model"_s, u"openrouter/auto"_s );

  QgsAiModelRouter router;
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::OpenRouter ).model, u"anthropic/claude-sonnet-4.6"_s );
  QVERIFY( settings.value( u"ai/provider/openrouter/defaultModelMigrated_v1"_s ).toBool() );

  // An explicit re-selection of openrouter/auto after the migration is respected.
  QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
  providerSettings.model = u"openrouter/auto"_s;
  router.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, providerSettings );

  QgsAiModelRouter reloadedRouter;
  QCOMPARE( reloadedRouter.providerSettings( QgsAiModelRouter::Provider::OpenRouter ).model, u"openrouter/auto"_s );
}

void TestQgsAiModelRouter::openRouterCustomEndpointKeepsAutoModelOnMigration()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  // On a custom gateway, an explicit openrouter/auto choice may be deliberate:
  // the one-time model migration must not touch it.
  settings.setValue( u"ai/provider/openrouter/endpoint"_s, u"https://my-gateway.example.com/api/v1/chat/completions"_s );
  settings.setValue( u"ai/provider/openrouter/model"_s, u"openrouter/auto"_s );

  QgsAiModelRouter router;
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::OpenRouter ).model, u"openrouter/auto"_s );
  QVERIFY( settings.value( u"ai/provider/openrouter/defaultModelMigrated_v1"_s ).toBool() );
}

void TestQgsAiModelRouter::planStreamAnthropicStyleDeltas()
{
  removePlanTestSettings();
  const auto cleanup = qScopeGuard( []() { removePlanTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"cia\"}}\n\n" ),
    QByteArrayLiteral( "data: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"o\"}}\n\n" ),
    QByteArrayLiteral( "data: {\"type\":\"message_delta\",\"usage\":{\"input_tokens\":2,\"output_tokens\":1}}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( configurePlanForLoopback( router, server.serverPort(), &error ), qPrintable( error ) );

  QSignalSpy progressSpy( &router, &QgsAiModelRouter::requestProgress );
  QSignalSpy usageSpy( &router, &QgsAiModelRouter::usageReported );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Plan, { userMessage( u"ciao"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 2 ).toString(), u"Plan Account"_s );
  QCOMPARE( args.at( 3 ).toString(), u"ciao"_s );
  QVERIFY( !args.at( 3 ).toString().contains( u"text_delta"_s ) );

  QString streamedText;
  for ( const QList<QVariant> &progressArgs : progressSpy )
    streamedText += progressArgs.at( 1 ).toString();
  QCOMPARE( streamedText, u"ciao"_s );

  QCOMPARE( usageSpy.count(), 1 );
  const QgsAiUsage usage = usageSpy.takeFirst().at( 3 ).value<QgsAiUsage>();
  QCOMPARE( usage.promptTokens, static_cast<qint64>( 2 ) );
  QCOMPARE( usage.completionTokens, static_cast<qint64>( 1 ) );
}

void TestQgsAiModelRouter::planStreamAnthropicToolUse()
{
  removePlanTestSettings();
  const auto cleanup = qScopeGuard( []() { removePlanTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_stream\",\"name\":\"echo\",\"input\":{}}}\n\n" ),
    QByteArrayLiteral( "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"text\\\":\\\"hi\\\"}\"}}\n\n" ),
    QByteArrayLiteral( "data: {\"type\":\"content_block_stop\",\"index\":0}\n\n" ),
    QByteArrayLiteral( "data: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"input_tokens\":3,\"output_tokens\":1}}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( configurePlanForLoopback( router, server.serverPort(), &error ), qPrintable( error ) );

  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  router.startChatRequest( QgsAiModelRouter::Provider::Plan, { userMessage( u"echo hi"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( toolCallsSpy.count(), 1, 10000 );
  const QList<QVariant> args = toolCallsSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toString(), u"Plan Account"_s );
  QCOMPARE( args.at( 2 ).toString(), QString() );
  const QList<QgsAiToolCall> calls = args.at( 3 ).value<QList<QgsAiToolCall>>();
  QCOMPARE( calls.size(), 1 );
  QCOMPARE( calls.at( 0 ).id, u"toolu_stream"_s );
  QCOMPARE( calls.at( 0 ).name, u"echo"_s );
  QCOMPARE( calls.at( 0 ).args.value( u"text"_s ).toString(), u"hi"_s );
}

void TestQgsAiModelRouter::planNonStreamingAnthropicToolUse()
{
  removePlanTestSettings();
  const auto cleanup = qScopeGuard( []() { removePlanTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::jsonResponse(
    200,
    "OK",
    QByteArrayLiteral(
      "{\"type\":\"message\",\"role\":\"assistant\",\"model\":\"claude-test\",\"content\":[{\"type\":\"text\",\"text\":\"Checking.\"},{\"type\":\"tool_use\",\"id\":\"toolu_1\",\"name\":\"echo\","
      "\"input\":{\"text\":\"hi\"}}],\"stop_reason\":\"tool_use\",\"usage\":{\"input_tokens\":5,\"output_tokens\":2}}"
    )
  );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( configurePlanForLoopback( router, server.serverPort(), &error ), qPrintable( error ) );

  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  router.startChatRequest( QgsAiModelRouter::Provider::Plan, { userMessage( u"echo hi"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( toolCallsSpy.count(), 1, 10000 );
  const QList<QVariant> args = toolCallsSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toString(), u"Plan Account"_s );
  QCOMPARE( args.at( 2 ).toString(), u"Checking."_s );
  const QList<QgsAiToolCall> calls = args.at( 3 ).value<QList<QgsAiToolCall>>();
  QCOMPARE( calls.size(), 1 );
  QCOMPARE( calls.at( 0 ).id, u"toolu_1"_s );
  QCOMPARE( calls.at( 0 ).name, u"echo"_s );
  QCOMPARE( calls.at( 0 ).args.value( u"text"_s ).toString(), u"hi"_s );
}

void TestQgsAiModelRouter::planEmptyStreamIsFailure()
{
  removePlanTestSettings();
  const auto cleanup = qScopeGuard( []() { removePlanTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( { QByteArrayLiteral( "data: [DONE]\n\n" ) } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( configurePlanForLoopback( router, server.serverPort(), &error, 0 ), qPrintable( error ) );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Plan, { userMessage( u"ciao"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"without text or tool calls"_s, Qt::CaseInsensitive ), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( server.requestCount, 1 );
}

void TestQgsAiModelRouter::planEmptyStreamRetriesThenSucceeds()
{
  removePlanTestSettings();
  const auto cleanup = qScopeGuard( []() { removePlanTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( { QByteArrayLiteral( "data: [DONE]\n\n" ) } )
                   << QgsAiTestLoopbackServer::sseResponse( {
                        QByteArrayLiteral( "data: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"ok\"}}\n\n" ),
                        QByteArrayLiteral( "data: {\"type\":\"message_delta\",\"usage\":{\"input_tokens\":1,\"output_tokens\":1}}\n\ndata: [DONE]\n\n" ),
                      } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  QString error;
  QVERIFY2( configurePlanForLoopback( router, server.serverPort(), &error, 1 ), qPrintable( error ) );

  QElapsedTimer elapsed;
  elapsed.start();
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Plan, { userMessage( u"ciao"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 15000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"ok"_s );
  QCOMPARE( args.at( 6 ).toInt(), 1 );
  QCOMPARE( server.requestCount, 2 );
  QVERIFY2( elapsed.elapsed() >= 2000, qPrintable( u"elapsed=%1ms"_s.arg( elapsed.elapsed() ) ) );
}

void TestQgsAiModelRouter::openRouterStreamTextDeltas()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"content\":\"Hel\"}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"lo\"}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy progressSpy( &router, &QgsAiModelRouter::requestProgress );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"Hello"_s );
  QVERIFY( progressSpy.count() >= 2 );

  // The dispatched request used the Chat Completions wire format and attribution
  // headers (case-insensitive: Qt normalizes raw header casing, e.g. Http-Referer).
  QVERIFY( server.lastRequestBody().contains( "\"messages\"" ) );
  QVERIFY( server.lastRawRequest().toLower().contains( "x-title: strata" ) );
  QVERIFY( server.lastRawRequest().toLower().contains( "http-referer:" ) );
}

void TestQgsAiModelRouter::openRouterStreamToolCallDeltasAccumulateByIndex()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"type\":\"function\",\"function\":{\"name\":\"echo\",\"arguments\":\"\"}}]}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":1,\"id\":\"call_b\",\"type\":\"function\",\"function\":{\"name\":\"list_files\",\"arguments\":\"{\\\"glob\"}}]}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"{\\\"text\\\":\\\"hi\\\"}\"}}]}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":1,\"function\":{\"arguments\":\"\\\":\\\"*.txt\\\"}\"}}]}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"tool_calls\"}]}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy progressSpy( &router, &QgsAiModelRouter::requestProgress );
  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"run the tools"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( toolCallsSpy.count(), 1, 10000 );
  const QList<QVariant> args = toolCallsSpy.takeFirst();
  const QList<QgsAiToolCall> calls = args.at( 3 ).value<QList<QgsAiToolCall>>();
  QCOMPARE( calls.size(), 2 );
  QCOMPARE( calls.at( 0 ).id, u"call_a"_s );
  QCOMPARE( calls.at( 0 ).name, u"echo"_s );
  QCOMPARE( calls.at( 0 ).args.value( u"text"_s ).toString(), u"hi"_s );
  QCOMPARE( calls.at( 1 ).id, u"call_b"_s );
  QCOMPARE( calls.at( 1 ).name, u"list_files"_s );
  QCOMPARE( calls.at( 1 ).args.value( u"glob"_s ).toString(), u"*.txt"_s );

  // Tool-call argument fragments must never leak into the chat text stream.
  for ( const QList<QVariant> &progressArgs : progressSpy )
    QVERIFY( !progressArgs.at( 1 ).toString().contains( u"glob"_s ) );
}

void TestQgsAiModelRouter::openRouterStreamFinishReasonErrorFails()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"partial\"}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"error\":{\"code\":502,\"message\":\"provider crashed\"},\"choices\":[{\"delta\":{},\"finish_reason\":\"error\"}]}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"provider crashed"_s ), qPrintable( args.at( 4 ).toString() ) );
}

void TestQgsAiModelRouter::openRouterStreamFinishReasonLengthWithToolCallFails()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  // max_tokens hit mid tool-call: the arguments JSON is truncated and the turn
  // must fail instead of executing the tool with empty args.
  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral(
      "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"type\":\"function\",\"function\":{\"name\":\"run_python\",\"arguments\":\"{\\\"code\\\":\\\"print(\"}}]}}]}\n\n"
    ),
    QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  QCOMPARE( toolCallsSpy.count(), 0 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"max_tokens"_s ), qPrintable( args.at( 4 ).toString() ) );
}

void TestQgsAiModelRouter::openRouterStreamWithoutFinishChunkHandlesToolArguments()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  // Stream cut before the finish chunk, with TRUNCATED arguments: the safety net
  // must abort the turn instead of dispatching the tool with empty args.
  {
    QgsAiTestLoopbackServer server;
    server.responses << QgsAiTestLoopbackServer::sseResponse( {
      QByteArrayLiteral( "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"type\":\"function\",\"function\":{\"name\":\"echo\",\"arguments\":\"{\\\"text\"}}]}}]}\n\n" ),
    } );
    QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

    QgsAiModelRouter router;
    configureOpenRouterForLoopback( router, server.serverPort() );

    QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
    QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
    router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

    QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
    QCOMPARE( toolCallsSpy.count(), 0 );
    const QList<QVariant> args = finishedSpy.takeFirst();
    QCOMPARE( args.at( 1 ).toBool(), false );
    QVERIFY2( args.at( 4 ).toString().contains( u"incomplete tool-call arguments"_s ), qPrintable( args.at( 4 ).toString() ) );
  }

  // Stream cut before the finish chunk, but with COMPLETE arguments: the safety
  // net parses them and the tool call is still dispatched.
  {
    QgsAiTestLoopbackServer server;
    server.responses << QgsAiTestLoopbackServer::sseResponse( {
      QByteArrayLiteral(
        "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"type\":\"function\",\"function\":{\"name\":\"echo\",\"arguments\":\"{\\\"text\\\":\\\"hi\\\"}\"}}]}}]}\n\n"
      ),
    } );
    QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

    QgsAiModelRouter router;
    configureOpenRouterForLoopback( router, server.serverPort() );

    QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
    router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

    QTRY_COMPARE_WITH_TIMEOUT( toolCallsSpy.count(), 1, 10000 );
    const QList<QgsAiToolCall> calls = toolCallsSpy.takeFirst().at( 3 ).value<QList<QgsAiToolCall>>();
    QCOMPARE( calls.size(), 1 );
    QCOMPARE( calls.at( 0 ).args.value( u"text"_s ).toString(), u"hi"_s );
  }
}

void TestQgsAiModelRouter::openRouterNonStreamingToolCalls()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::
      jsonResponse( 200, "OK", QByteArrayLiteral( "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":null,\"tool_calls\":[{\"id\":\"call_1\",\"type\":\"function\",\"function\":{\"name\":\"echo\",\"arguments\":\"{\\\"text\\\":\\\"hi\\\"}\"}}]},\"finish_reason\":\"tool_calls\"}]}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"echo hi"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( toolCallsSpy.count(), 1, 10000 );
  const QList<QgsAiToolCall> calls = toolCallsSpy.takeFirst().at( 3 ).value<QList<QgsAiToolCall>>();
  QCOMPARE( calls.size(), 1 );
  QCOMPARE( calls.at( 0 ).id, u"call_1"_s );
  QCOMPARE( calls.at( 0 ).name, u"echo"_s );
  QCOMPARE( calls.at( 0 ).args.value( u"text"_s ).toString(), u"hi"_s );
}

void TestQgsAiModelRouter::keepAliveCommentLinesAreIgnored()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( ": OPENROUTER PROCESSING\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"OK\"}}]}\n\n" ),
    QByteArrayLiteral( ": OPENROUTER PROCESSING\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy logSpy( QgsApplication::messageLog(), &QgsMessageLog::messageReceivedWithFormat );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"OK"_s );

  // Keep-alive comments are not data frames: nothing must be logged as malformed.
  for ( const QList<QVariant> &logArgs : logSpy )
    QVERIFY( !logArgs.at( 0 ).toString().contains( u"malformed SSE"_s, Qt::CaseInsensitive ) );
}

void TestQgsAiModelRouter::malformedSseDataLineIsLoggedAndSkipped()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Va\"}}]}\n\n" ),
    QByteArrayLiteral( "data: {corrupted json\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"le\"}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy logSpy( QgsApplication::messageLog(), &QgsMessageLog::messageReceivedWithFormat );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"Vale"_s );

  int malformedLogs = 0;
  for ( const QList<QVariant> &logArgs : logSpy )
  {
    if ( logArgs.at( 0 ).toString().contains( u"malformed SSE"_s, Qt::CaseInsensitive ) )
      ++malformedLogs;
  }
  QCOMPARE( malformedLogs, 1 );
}

void TestQgsAiModelRouter::midStreamErrorEventFailsRequest()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"error\":{\"code\":429,\"message\":\"upstream rate limited mid-stream\"}}\n\ndata: [DONE]\n\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"upstream rate limited mid-stream"_s ), qPrintable( args.at( 4 ).toString() ) );
}

void TestQgsAiModelRouter::retryHonorsRetryAfterHeader()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses
    << QgsAiTestLoopbackServer::
         jsonResponse( 429, "Too Many Requests", QByteArrayLiteral( "{\"error\":{\"code\":429,\"message\":\"slow down\"}}" ), { { QByteArrayLiteral( "Retry-After" ), QByteArrayLiteral( "1" ) } } )
    << QgsAiTestLoopbackServer::jsonResponse( 200, "OK", QByteArrayLiteral( "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"OK\"},\"finish_reason\":\"stop\"}]}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort(), 2 );

  QElapsedTimer elapsed;
  elapsed.start();
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 15000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"OK"_s );
  QCOMPARE( args.at( 6 ).toInt(), 1 ); // one retry happened
  QCOMPARE( server.requestCount, 2 );
  QVERIFY2( elapsed.elapsed() >= 1000, qPrintable( u"elapsed=%1ms"_s.arg( elapsed.elapsed() ) ) );
}

void TestQgsAiModelRouter::http408IsRetriable()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses
    << QgsAiTestLoopbackServer::jsonResponse( 408, "Request Timeout", QByteArrayLiteral( "{\"error\":{\"code\":408,\"message\":\"timed out\"}}" ) )
    << QgsAiTestLoopbackServer::jsonResponse( 200, "OK", QByteArrayLiteral( "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"OK\"},\"finish_reason\":\"stop\"}]}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort(), 2 );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 15000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( server.requestCount, 2 );
}

void TestQgsAiModelRouter::http402MapsToCreditsMessage()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::jsonResponse( 402, "Payment Required", QByteArrayLiteral( "{\"error\":{\"code\":402,\"message\":\"Insufficient credits\"}}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"openrouter.ai/credits"_s ), qPrintable( args.at( 4 ).toString() ) );
}

void TestQgsAiModelRouter::http403ModerationIncludesReasons()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::
      jsonResponse( 403, "Forbidden", QByteArrayLiteral( "{\"error\":{\"code\":403,\"message\":\"Forbidden\",\"metadata\":{\"reasons\":[\"unsafe content\"],\"flagged_input\":\"redacted text\",\"provider_name\":\"X\",\"model_slug\":\"y\"}}}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"unsafe content"_s ), qPrintable( args.at( 4 ).toString() ) );
  QVERIFY( args.at( 4 ).toString().contains( u"redacted text"_s ) );
}

void TestQgsAiModelRouter::http503MapsToNoProviderMessage()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::jsonResponse( 503, "Service Unavailable", QByteArrayLiteral( "{\"error\":{\"code\":503,\"message\":\"No provider available\"}}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QCOMPARE( args.at( 1 ).toBool(), false );
  QVERIFY2( args.at( 4 ).toString().contains( u"routing requirements"_s ), qPrintable( args.at( 4 ).toString() ) );
}

void TestQgsAiModelRouter::openRouterUsageParsedFromFinalStreamChunk()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::sseResponse( {
    QByteArrayLiteral( "data: {\"model\":\"anthropic/claude-sonnet-4.6\",\"choices\":[{\"index\":0,\"delta\":{\"content\":\"OK\"}}]}\n\n" ),
    QByteArrayLiteral( "data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}\n\n" ),
    QByteArrayLiteral(
      "data: "
      "{\"choices\":[],\"usage\":{\"prompt_tokens\":12,\"completion_tokens\":4,\"total_tokens\":16,\"cost\":0.000123,\"prompt_tokens_details\":{\"cached_tokens\":6},\"completion_tokens_details\":{"
      "\"reasoning_tokens\":2}}}\n\ndata: [DONE]\n\n"
    ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy usageSpy( &router, &QgsAiModelRouter::usageReported );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  QCOMPARE( usageSpy.count(), 1 );
  const QList<QVariant> args = usageSpy.takeFirst();
  // The model that actually served the response is reported, not the requested one.
  QCOMPARE( args.at( 2 ).toString(), u"anthropic/claude-sonnet-4.6"_s );
  const QgsAiUsage usage = args.at( 3 ).value<QgsAiUsage>();
  QCOMPARE( usage.promptTokens, static_cast<qint64>( 12 ) );
  QCOMPARE( usage.completionTokens, static_cast<qint64>( 4 ) );
  QCOMPARE( usage.totalTokens, static_cast<qint64>( 16 ) );
  QCOMPARE( usage.cachedTokens, static_cast<qint64>( 6 ) );
  QCOMPARE( usage.reasoningTokens, static_cast<qint64>( 2 ) );
  QVERIFY( usage.costUsd > 0.0001 && usage.costUsd < 0.0002 );
}

void TestQgsAiModelRouter::openRouterUsageParsedFromNonStreamingBody()
{
  QgsSettings settings;
  settings.remove( u"ai/provider/openrouter"_s );
  const auto cleanup = qScopeGuard( []() { removeOpenRouterTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::
      jsonResponse( 200, "OK", QByteArrayLiteral( "{\"model\":\"served/model\",\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"OK\"},\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":7,\"completion_tokens\":3,\"total_tokens\":10,\"cost\":0.0005}}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOpenRouterForLoopback( router, server.serverPort() );

  QSignalSpy usageSpy( &router, &QgsAiModelRouter::usageReported );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { userMessage( u"hello"_s ) }, false );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  QCOMPARE( usageSpy.count(), 1 );
  const QList<QVariant> args = usageSpy.takeFirst();
  QCOMPARE( args.at( 2 ).toString(), u"served/model"_s );
  const QgsAiUsage usage = args.at( 3 ).value<QgsAiUsage>();
  QCOMPARE( usage.promptTokens, static_cast<qint64>( 7 ) );
  QCOMPARE( usage.completionTokens, static_cast<qint64>( 3 ) );
  QCOMPARE( usage.totalTokens, static_cast<qint64>( 10 ) );
}

void TestQgsAiModelRouter::liveOpenAiRequest()
{
  if ( !liveAiSmokeTestsEnabled() )
    QSKIP( "Set STRATA_RUN_LIVE_AI_TESTS=1 to run live provider smoke tests." );

  const QString apiKey = qEnvironmentVariable( "OPENAI_API_KEY" );
  if ( apiKey.trimmed().isEmpty() )
    QSKIP( "OPENAI_API_KEY non disponibile: test live OpenAI skippato." );

  // Native-keychain opt-in exercises the same persistence, reload and request
  // path used by the desktop. The test profile is isolated by QGSTEST_MAIN.
  if ( qEnvironmentVariable( "STRATA_TEST_NATIVE_KEYCHAIN" ) == "1"_L1 )
    QgsAiSecretStore::setBackendForTesting( {} );
  QgsAiModelRouter router;
  const QString key = u"ai/provider/openai/apiKey"_s;
  const auto cleanup = qScopeGuard( [key]() {
    QgsAiSecretStore::removeSecret( key );
    QCoreApplication::processEvents();
    if ( qEnvironmentVariable( "STRATA_TEST_NATIVE_KEYCHAIN" ) == "1"_L1 )
    {
      QEventLoop loop;
      QKeychain::DeletePasswordJob remove( u"Strata AI"_s );
      remove.setAutoDelete( false );
      remove.setInsecureFallback( false );
      remove.setKey( QgsAiSecretStore::keychainKey( key ) );
      QObject::connect( &remove, &QKeychain::Job::finished, &loop, &QEventLoop::quit );
      remove.start();
      loop.exec();
      QVERIFY( remove.error() == QKeychain::NoError || remove.error() == QKeychain::EntryNotFound );
    }
  } );
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenAi, apiKey ) );
  QVERIFY( !QgsSettings().contains( key ) );
  QgsAiSecretStore::resetCredentialCacheForTesting();
  bool loaded = false;
  QgsAiSecretStore::loadSecretsAsync( this, [&loaded]() { loaded = true; } );
  QTRY_VERIFY( loaded );
  QgsAiModelRouter reloaded;
  auto settings = reloaded.providerSettings( QgsAiModelRouter::Provider::OpenAi );
  settings.model = u"gpt-4.1-mini"_s;
  reloaded.setProviderSettings( QgsAiModelRouter::Provider::OpenAi, settings );
  reloaded.setActiveProvider( QgsAiModelRouter::Provider::OpenAi );
  QSignalSpy finished( &reloaded, &QgsAiModelRouter::requestFinished );
  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"Reply with OK."_s;
  reloaded.startChatRequest( QgsAiModelRouter::Provider::OpenAi, { message }, false );
  QTRY_VERIFY_WITH_TIMEOUT( !finished.isEmpty(), 45000 );
  QVERIFY2( finished.last().at( 1 ).toBool(), "Live API request failed; inspect sanitized request status." );
  QVERIFY( !finished.last().at( 3 ).toString().isEmpty() );
  QCOMPARE( reloaded.credentialStatus( QgsAiModelRouter::Provider::OpenAi ), tr( "Connection verified" ) );
}

void TestQgsAiModelRouter::liveStoredOpenRouterRequest()
{
  if ( !liveAiSmokeTestsEnabled() )
    QSKIP( "Set STRATA_RUN_LIVE_AI_TESTS=1 for live provider smoke tests." );
  const QString apiKey = qEnvironmentVariable( "OPENROUTER_API_KEY" ).trimmed();
  if ( apiKey.isEmpty() )
    QSKIP( "OPENROUTER_API_KEY unavailable." );
  // Native-keychain opt-in exercises the same persistence, reload and request
  // path used by the desktop. The test profile is isolated by QGSTEST_MAIN.
  if ( qEnvironmentVariable( "STRATA_TEST_NATIVE_KEYCHAIN" ) == "1"_L1 )
    QgsAiSecretStore::setBackendForTesting( {} );
  QgsAiModelRouter router;
  const QString key = u"ai/provider/openrouter/apiKey"_s;
  const auto cleanup = qScopeGuard( [key]() {
    QgsAiSecretStore::removeSecret( key );
    QCoreApplication::processEvents();
    if ( qEnvironmentVariable( "STRATA_TEST_NATIVE_KEYCHAIN" ) == "1"_L1 )
    {
      QEventLoop loop;
      QKeychain::DeletePasswordJob remove( u"Strata AI"_s );
      remove.setAutoDelete( false );
      remove.setInsecureFallback( false );
      remove.setKey( QgsAiSecretStore::keychainKey( key ) );
      QObject::connect( &remove, &QKeychain::Job::finished, &loop, &QEventLoop::quit );
      remove.start();
      loop.exec();
      QVERIFY( remove.error() == QKeychain::NoError || remove.error() == QKeychain::EntryNotFound );
    }
  } );
  QVERIFY( router.storeApiKey( QgsAiModelRouter::Provider::OpenRouter, apiKey ) );
  QVERIFY( !QgsSettings().contains( key ) );
  QgsAiSecretStore::resetCredentialCacheForTesting();
  bool loaded = false;
  QgsAiSecretStore::loadSecretsAsync( this, [&loaded]() { loaded = true; } );
  QTRY_VERIFY( loaded );
  QgsAiModelRouter reloaded;
  auto settings = reloaded.providerSettings( QgsAiModelRouter::Provider::OpenRouter );
  settings.model = u"openai/gpt-4.1-mini"_s;
  reloaded.setProviderSettings( QgsAiModelRouter::Provider::OpenRouter, settings );
  reloaded.setActiveProvider( QgsAiModelRouter::Provider::OpenRouter );
  QSignalSpy finished( &reloaded, &QgsAiModelRouter::requestFinished );
  QgsAiChatMessage message;
  message.role = QgsAiChatRole::User;
  message.content = u"Reply with OK."_s;
  reloaded.startChatRequest( QgsAiModelRouter::Provider::OpenRouter, { message }, false );
  QTRY_VERIFY_WITH_TIMEOUT( !finished.isEmpty(), 45000 );
  QVERIFY2( finished.last().at( 1 ).toBool(), "Live API request failed; inspect sanitized request status." );
  QVERIFY( !finished.last().at( 3 ).toString().isEmpty() );
  QCOMPARE( reloaded.credentialStatus( QgsAiModelRouter::Provider::OpenRouter ), tr( "Connection verified" ) );
}

void TestQgsAiModelRouter::liveClaudeRequest()
{
  if ( !liveAiSmokeTestsEnabled() )
    QSKIP( "Set STRATA_RUN_LIVE_AI_TESTS=1 to run live provider smoke tests." );

  const QString apiKey = !qEnvironmentVariable( "CLAUDE_API_KEY" ).trimmed().isEmpty() ? qEnvironmentVariable( "CLAUDE_API_KEY" ) : qEnvironmentVariable( "ANTHROPIC_API_KEY" );
  if ( apiKey.trimmed().isEmpty() )
    QSKIP( "CLAUDE_API_KEY non disponibile: test live Claude skippato." );

  QgsAiModelRouter router;
  const QString model = !qEnvironmentVariable( "CLAUDE_MODEL" ).trimmed().isEmpty() ? qEnvironmentVariable( "CLAUDE_MODEL" ) : router.providerSettings( QgsAiModelRouter::Provider::Claude ).model;

  QNetworkRequest request( QUrl( u"https://api.anthropic.com/v1/messages"_s ) );
  request.setHeader( QNetworkRequest::ContentTypeHeader, u"application/json"_s );
  request.setRawHeader( "x-api-key", apiKey.toUtf8() );
  request.setRawHeader( "anthropic-version", "2023-06-01" );
  request.setTransferTimeout( 30000 );

  const QByteArray payload = QStringLiteral( R"({"model":"%1","max_tokens":16,"messages":[{"role":"user","content":[{"type":"text","text":"reply with OK"}]}]})" ).arg( model ).toUtf8();
  QNetworkAccessManager nam;
  QNetworkReply *reply = nam.post( request, payload );
  QVERIFY2( waitForReply( reply, 35000 ), "Timeout durante test live Claude" );

  const int status = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
  const QByteArray body = reply->readAll();
  reply->deleteLater();

  QVERIFY2( status >= 200 && status < 300, qPrintable( u"Claude HTTP status: %1"_s.arg( status ) ) );
  const QJsonDocument doc = QJsonDocument::fromJson( body );
  QVERIFY( doc.isObject() );
}

void TestQgsAiModelRouter::liveOpenRouterRequest()
{
  if ( !liveAiSmokeTestsEnabled() )
    QSKIP( "Set STRATA_RUN_LIVE_AI_TESTS=1 to run live provider smoke tests." );

  const QString apiKey = qEnvironmentVariable( "OPENROUTER_API_KEY" );
  if ( apiKey.trimmed().isEmpty() )
    QSKIP( "OPENROUTER_API_KEY non disponibile: test live OpenRouter skippato." );

  QgsAiModelRouter router;
  // Allow overriding the model under test; default to the pinned production model
  // so this test also verifies that the pinned slug is still valid on OpenRouter.
  const QString model = !qEnvironmentVariable( "OPENROUTER_MODEL" ).trimmed().isEmpty() ? qEnvironmentVariable( "OPENROUTER_MODEL" )
                                                                                        : router.providerSettings( QgsAiModelRouter::Provider::OpenRouter ).model;

  QNetworkRequest request( QUrl( u"https://openrouter.ai/api/v1/chat/completions"_s ) );
  request.setHeader( QNetworkRequest::ContentTypeHeader, u"application/json"_s );
  request.setRawHeader( "Authorization", QByteArray( "Bearer " ) + apiKey.toUtf8() );
  request.setRawHeader( "HTTP-Referer", "https://github.com/francemazzi/strata" );
  request.setRawHeader( "X-Title", "Strata" );
  request.setTransferTimeout( 30000 );

  const QByteArray payload = QStringLiteral( R"({"model":"%1","max_tokens":16,"messages":[{"role":"user","content":"reply with OK"}]})" ).arg( model ).toUtf8();
  QNetworkAccessManager nam;
  QNetworkReply *reply = nam.post( request, payload );
  QVERIFY2( waitForReply( reply, 35000 ), "Timeout durante test live OpenRouter" );

  const int status = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
  const QByteArray body = reply->readAll();
  reply->deleteLater();

  QVERIFY2( status >= 200 && status < 300, qPrintable( u"OpenRouter HTTP status: %1 body: %2"_s.arg( status ).arg( QString::fromUtf8( body.left( 300 ) ) ) ) );
  const QJsonDocument doc = QJsonDocument::fromJson( body );
  QVERIFY( doc.isObject() );
  QVERIFY( doc.object().contains( u"choices"_s ) );
  // Usage accounting is always included by OpenRouter.
  QVERIFY( doc.object().contains( u"usage"_s ) );
}

void TestQgsAiModelRouter::buildPayloadForOllamaUsesNativeChatFormat()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, 11434 );
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );

  QgsAiChatMessage system;
  system.role = QgsAiChatRole::System;
  system.content = u"You are Strata."_s;

  QgsAiChatMessage assistant;
  assistant.role = QgsAiChatRole::Assistant;
  QVariantMap call;
  call.insert( u"id"_s, u"call_1"_s );
  call.insert( u"name"_s, u"echo"_s );
  call.insert( u"args"_s, QVariantMap { { u"text"_s, u"hi"_s } } );
  assistant.metadata.insert( u"tool_calls"_s, QVariantList { call } );

  // Older history entries carry only the call id: the name is recovered from the call.
  QgsAiChatMessage toolResult;
  toolResult.role = QgsAiChatRole::Tool;
  toolResult.content = u"{\"text\":\"hi\"}"_s;
  toolResult.metadata.insert( u"tool_call_id"_s, u"call_1"_s );

  const QJsonObject payload = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Ollama, { system, userMessage( u"say hi"_s ), assistant, toolResult }, true ) ).object();

  QCOMPARE( payload.value( u"model"_s ).toString(), u"qwen3:14b"_s );
  QCOMPARE( payload.value( u"stream"_s ).toBool(), true );
  // The window is always requested explicitly: the server default can be 4k tokens.
  QCOMPARE( payload.value( u"options"_s ).toObject().value( u"num_ctx"_s ).toInt(), 32768 );
  // The native API has no tool_choice, max_tokens or keep-alive unless configured.
  QVERIFY( !payload.contains( u"tool_choice"_s ) );
  QVERIFY( !payload.contains( u"max_tokens"_s ) );
  QVERIFY( !payload.contains( u"keep_alive"_s ) );

  const QJsonArray tools = payload.value( u"tools"_s ).toArray();
  QCOMPARE( tools.size(), 1 );
  QCOMPARE( tools.first().toObject().value( u"function"_s ).toObject().value( u"name"_s ).toString(), u"echo"_s );

  const QJsonArray messages = payload.value( u"messages"_s ).toArray();
  QCOMPARE( messages.size(), 4 );
  QCOMPARE( messages.at( 0 ).toObject().value( u"role"_s ).toString(), u"system"_s );
  QCOMPARE( messages.at( 1 ).toObject().value( u"role"_s ).toString(), u"user"_s );

  const QJsonObject sentCall = messages.at( 2 ).toObject().value( u"tool_calls"_s ).toArray().first().toObject().value( u"function"_s ).toObject();
  QCOMPARE( sentCall.value( u"name"_s ).toString(), u"echo"_s );
  // Arguments travel as a JSON object, not as a serialized string.
  QVERIFY( sentCall.value( u"arguments"_s ).isObject() );
  QCOMPARE( sentCall.value( u"arguments"_s ).toObject().value( u"text"_s ).toString(), u"hi"_s );

  const QJsonObject sentResult = messages.at( 3 ).toObject();
  QCOMPARE( sentResult.value( u"role"_s ).toString(), u"tool"_s );
  QCOMPARE( sentResult.value( u"tool_name"_s ).toString(), u"echo"_s );

  QgsSettings().setValue( u"ai/provider/ollama/keepAlive"_s, u"30m"_s );
  const QJsonObject withKeepAlive = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hi"_s ) }, true ) ).object();
  QCOMPARE( withKeepAlive.value( u"keep_alive"_s ).toString(), u"30m"_s );
}

void TestQgsAiModelRouter::ollamaContextWindowIsCappedToTheModel()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiTestLoopbackServer server;
  serveOllamaCatalog( server );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, server.serverPort() );
  QCOMPARE( router.localContextTokens( QgsAiModelRouter::Provider::OpenRouter ), 0 );

  // Unknown model: the configured window is used as is.
  QgsSettings().setValue( u"ai/provider/ollama/numCtx"_s, 65536 );
  QCOMPARE( router.localContextTokens( QgsAiModelRouter::Provider::Ollama ), 65536 );

  // Once the server reports a 40960-token model, asking for more is pointless.
  router.refreshLocalServers( true );
  QgsAiLocalServerCatalog *catalog = router.localServerCatalog( QgsAiModelRouter::Provider::Ollama );
  QTRY_COMPARE_WITH_TIMEOUT( catalog->models().size(), 1, 10000 );
  QCOMPARE( router.localContextTokens( QgsAiModelRouter::Provider::Ollama ), 40960 );

  QgsSettings().setValue( u"ai/provider/ollama/numCtx"_s, 8192 );
  QCOMPARE( router.localContextTokens( QgsAiModelRouter::Provider::Ollama ), 8192 );
  const QJsonObject payload = QJsonDocument::fromJson( router.buildRequestPayload( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hi"_s ) }, true ) ).object();
  QCOMPARE( payload.value( u"options"_s ).toObject().value( u"num_ctx"_s ).toInt(), 8192 );
}

void TestQgsAiModelRouter::ollamaAvailabilityFollowsTheServer()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiTestLoopbackServer server;
  serveOllamaCatalog( server );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  QVERIFY( QgsAiModelRouter::isLocalProvider( QgsAiModelRouter::Provider::Ollama ) );
  QVERIFY( !QgsAiModelRouter::isLocalProvider( QgsAiModelRouter::Provider::OpenRouter ) );
  QVERIFY( !router.localServerCatalog( QgsAiModelRouter::Provider::Claude ) );

  // Not offered before the server has been seen, and no key can be stored for it.
  configureOllamaForLoopback( router, server.serverPort() );
  QVERIFY( !router.isProviderAvailable( QgsAiModelRouter::Provider::Ollama ) );
  QCOMPARE( router.credentialStatus( QgsAiModelRouter::Provider::Ollama ), u"Not checked yet"_s );
  QString error;
  QVERIFY( !router.storeApiKey( QgsAiModelRouter::Provider::Ollama, u"sk-whatever"_s, &error ) );
  QVERIFY( !router.hasStoredApiKey( QgsAiModelRouter::Provider::Ollama ) );
  QCOMPARE( router.providerSettings( QgsAiModelRouter::Provider::Ollama ).credentialMode, QgsAiModelRouter::CredentialMode::None );

  router.refreshLocalServers( true );
  QTRY_VERIFY_WITH_TIMEOUT( router.isProviderAvailable( QgsAiModelRouter::Provider::Ollama ), 10000 );
  QCOMPARE( router.credentialStatus( QgsAiModelRouter::Provider::Ollama ), u"Running (version 0.40.14)"_s );
  QVERIFY( router.isProviderUsable( QgsAiModelRouter::Provider::Ollama ) );

  // The selection survives a restart, including the provider itself.
  router.setActiveProvider( QgsAiModelRouter::Provider::Ollama );
  QgsAiModelRouter reloaded;
  QCOMPARE( reloaded.activeProvider(), QgsAiModelRouter::Provider::Ollama );
  QCOMPARE( reloaded.providerSettings( QgsAiModelRouter::Provider::Ollama ).model, u"qwen3:14b"_s );
  QCOMPARE( reloaded.providerSettings( QgsAiModelRouter::Provider::Ollama ).endpoint, u"http://127.0.0.1:%1"_s.arg( server.serverPort() ) );
  QgsSettings().remove( u"ai/activeProvider"_s );
}

void TestQgsAiModelRouter::ollamaStreamDeliversTextWithoutCredentials()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::ndjsonResponse( {
    // Reasoning is streamed apart from the answer and must stay out of the chat text.
    QByteArrayLiteral( "{\"model\":\"qwen3:14b\",\"message\":{\"role\":\"assistant\",\"content\":\"\",\"thinking\":\"The user greets me.\"},\"done\":false}\n" ),
    QByteArrayLiteral( "{\"model\":\"qwen3:14b\",\"message\":{\"role\":\"assistant\",\"content\":\"Hel\"},\"done\":false}\n" ),
    QByteArrayLiteral( "{\"model\":\"qwen3:14b\",\"message\":{\"role\":\"assistant\",\"content\":\"lo\"},\"done\":false}\n" ),
    QByteArrayLiteral( "{\"model\":\"qwen3:14b\",\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"stop\",\"prompt_eval_count\":120,\"eval_count\":7}\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, server.serverPort() );

  QSignalSpy progressSpy( &router, &QgsAiModelRouter::requestProgress );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  QSignalSpy usageSpy( &router, &QgsAiModelRouter::usageReported );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 2 ).toString(), u"Ollama"_s );
  QCOMPARE( args.at( 3 ).toString(), u"Hello"_s );
  QCOMPARE( progressSpy.count(), 2 );

  // The chat path is appended to the server address, and nothing identifies the user.
  const QByteArray raw = server.lastRawRequest();
  QVERIFY( raw.startsWith( "POST /api/chat " ) );
  QVERIFY( !raw.toLower().contains( "authorization:" ) );
  QVERIFY( !raw.toLower().contains( "x-api-key:" ) );

  QCOMPARE( usageSpy.count(), 1 );
  const QgsAiUsage usage = usageSpy.first().at( 3 ).value<QgsAiUsage>();
  QCOMPARE( usage.promptTokens, 120LL );
  QCOMPARE( usage.completionTokens, 7LL );
}

void TestQgsAiModelRouter::ollamaStreamToolCallsCarryObjectArguments()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::ndjsonResponse( {
    QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"Checking.\"},\"done\":false}\n" ),
    QByteArrayLiteral(
      "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"tool_calls\":["
      "{\"function\":{\"name\":\"echo\",\"arguments\":{\"text\":\"hi\"}}},"
      "{\"function\":{\"name\":\"list_files\",\"arguments\":{\"glob\":\"*.txt\"}}}"
      "]},\"done\":false}\n"
    ),
    QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"stop\"}\n" ),
  } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, server.serverPort() );

  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"run the tools"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( toolCallsSpy.count(), 1, 10000 );
  const QList<QVariant> args = toolCallsSpy.takeFirst();
  QCOMPARE( args.at( 2 ).toString(), u"Checking."_s );
  const QList<QgsAiToolCall> calls = args.at( 3 ).value<QList<QgsAiToolCall>>();
  QCOMPARE( calls.size(), 2 );
  QCOMPARE( calls.at( 0 ).name, u"echo"_s );
  QCOMPARE( calls.at( 0 ).args.value( u"text"_s ).toString(), u"hi"_s );
  QCOMPARE( calls.at( 1 ).name, u"list_files"_s );
  QCOMPARE( calls.at( 1 ).args.value( u"glob"_s ).toString(), u"*.txt"_s );
  // Ollama sends no call ids: each call still needs its own to pair with a result.
  QVERIFY( !calls.at( 0 ).id.isEmpty() );
  QVERIFY( calls.at( 0 ).id != calls.at( 1 ).id );
  // A tool turn is not a finished reply.
  QCOMPARE( finishedSpy.count(), 0 );
}

void TestQgsAiModelRouter::ollamaOutOfContextWithoutTextFails()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses
    << QgsAiTestLoopbackServer::ndjsonResponse( {
         QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"\",\"thinking\":\"Let me think\"},\"done\":false}\n" ),
         QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"length\"}\n" ),
       } )
    // A reply cut short after visible text is still delivered.
    << QgsAiTestLoopbackServer::ndjsonResponse( {
         QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"Partial answer\"},\"done\":false}\n" ),
         QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"length\"}\n" ),
       } );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );
  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY( !args.at( 1 ).toBool() );
  QVERIFY2( args.at( 4 ).toString().contains( u"num_ctx"_s ), qPrintable( args.at( 4 ).toString() ) );
  // Repeating the same over-long prompt cannot help.
  QCOMPARE( server.requestCount, 1 );

  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );
  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"Partial answer"_s );
}

void TestQgsAiModelRouter::ollamaStoppedServerGivesActionableError()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  // First a running server, so the provider is on offer...
  auto server = std::make_unique<QgsAiTestLoopbackServer>();
  serveOllamaCatalog( *server );
  QVERIFY( server->listen( QHostAddress::LocalHost, 0 ) );
  const quint16 port = server->serverPort();

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, port );
  router.refreshLocalServers( true );
  QTRY_VERIFY_WITH_TIMEOUT( router.isProviderAvailable( QgsAiModelRouter::Provider::Ollama ), 10000 );

  // ...then it is quit while Strata keeps running.
  server.reset();

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  QSignalSpy changedSpy( router.localServerCatalog( QgsAiModelRouter::Provider::Ollama ), &QgsAiLocalServerCatalog::changed );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );

  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY( !args.at( 1 ).toBool() );
  const QString error = args.at( 4 ).toString();
  QVERIFY2( error.contains( u"Ollama is not running at http://127.0.0.1:%1"_s.arg( port ) ), qPrintable( error ) );
  // Not retriable: asking again changes nothing until the user starts the server.
  QVERIFY( !args.at( 7 ).toBool() );

  // The failed request is enough for the model picker to drop the server's models.
  QCOMPARE( changedSpy.count(), 1 );
  QVERIFY( !router.isProviderAvailable( QgsAiModelRouter::Provider::Ollama ) );
  QCOMPARE( router.credentialStatus( QgsAiModelRouter::Provider::Ollama ), u"Not running"_s );
}

void TestQgsAiModelRouter::ollamaMissingModelIsExplained()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiTestLoopbackServer server;
  server.responses << QgsAiTestLoopbackServer::jsonResponse( 404, "Not Found", QByteArrayLiteral( "{\"error\":\"model 'gone:latest' not found\"}" ) );
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, server.serverPort(), u"gone:latest"_s );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );
  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY( !args.at( 1 ).toBool() );
  QCOMPARE( args.at( 5 ).toInt(), 404 );
  QVERIFY2( args.at( 4 ).toString().contains( u"ollama pull"_s ), qPrintable( args.at( 4 ).toString() ) );
  QVERIFY( args.at( 4 ).toString().contains( u"gone:latest"_s ) );

  // Without a selected model nothing is sent at all.
  configureOllamaForLoopback( router, server.serverPort(), QString() );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );
  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  args = finishedSpy.takeFirst();
  QVERIFY( !args.at( 1 ).toBool() );
  QVERIFY2( args.at( 4 ).toString().contains( u"Choose one of the models"_s ), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( server.requestCount, 1 );
}

void TestQgsAiModelRouter::ollamaHistoryBudgetFitsTheContextWindow()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, 11434 );

  // Cloud providers keep the caller's budget untouched.
  QCOMPARE( router.historyTokenBudget( QgsAiModelRouter::Provider::OpenRouter, 32768, 400000 ), 32768 );

  // 16384 window - 4096 reply reserve - 8000/4 system prompt = 10288.
  QgsSettings().setValue( u"ai/provider/ollama/numCtx"_s, 16384 );
  QCOMPARE( router.historyTokenBudget( QgsAiModelRouter::Provider::Ollama, 32768, 8000 ), 10288 );

  // Advertised tool schemas take their share of the window too.
  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );
  const int withTools = router.historyTokenBudget( QgsAiModelRouter::Provider::Ollama, 32768, 8000 );
  QVERIFY( withTools < 10288 );
  QVERIFY( withTools > 9000 );

  // A huge window never raises the budget above the cloud one, and a prompt
  // that fills a small window still leaves room for the latest exchange.
  QgsSettings().setValue( u"ai/provider/ollama/numCtx"_s, 262144 );
  QCOMPARE( router.historyTokenBudget( QgsAiModelRouter::Provider::Ollama, 32768, 8000 ), 32768 );
  QgsSettings().setValue( u"ai/provider/ollama/numCtx"_s, 4096 );
  QCOMPARE( router.historyTokenBudget( QgsAiModelRouter::Provider::Ollama, 32768, 8000 ), 1024 );
}

void TestQgsAiModelRouter::ollamaSlowModelLoadOutlastsTheNetworkTimeout()
{
  QgsSettings().remove( u"ai/provider/ollama"_s );
  const int savedNetworkTimeout = QgsNetworkAccessManager::timeout();
  const auto cleanup = qScopeGuard( [savedNetworkTimeout]() {
    removeOllamaTestSettings();
    QgsNetworkAccessManager::setTimeout( savedNetworkTimeout );
  } );

  // QGIS aborts a reply that receives nothing for its network timeout. A large
  // local model being loaded into memory stays silent longer than that.
  QgsNetworkAccessManager::setTimeout( 1000 );

  QgsAiTestLoopbackServer server;
  QgsAiTestLoopbackServer::ScriptedResponse slowLoad = QgsAiTestLoopbackServer::ndjsonResponse( {
    QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"Ready\"},\"done\":false}\n" ),
    QByteArrayLiteral( "{\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"stop\"}\n" ),
  } );
  slowLoad.responseDelayMs = 2500;
  server.responses << slowLoad;
  QVERIFY( server.listen( QHostAddress::LocalHost, 0 ) );

  QgsAiModelRouter router;
  configureOllamaForLoopback( router, server.serverPort() );

  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, { userMessage( u"hello"_s ) }, true );
  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 10000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QCOMPARE( args.at( 3 ).toString(), u"Ready"_s );
}

void TestQgsAiModelRouter::ollamaLiveToolRoundTrip()
{
  // Runs against a real Ollama server:
  //   STRATA_RUN_LIVE_AI_TESTS=1 STRATA_LIVE_OLLAMA_MODEL=qwen3:8b <test binary> ollamaLiveToolRoundTrip
  const QString model = qEnvironmentVariable( "STRATA_LIVE_OLLAMA_MODEL" ).trimmed();
  if ( !liveAiSmokeTestsEnabled() || model.isEmpty() )
    QSKIP( "Set STRATA_RUN_LIVE_AI_TESTS=1 and STRATA_LIVE_OLLAMA_MODEL to run against a local Ollama server." );

  QgsSettings().remove( u"ai/provider/ollama"_s );
  const auto cleanup = qScopeGuard( []() { removeOllamaTestSettings(); } );

  QgsAiToolRegistry registry;
  registry.registerTool( std::make_unique<QgsAiEchoTool>() );

  QgsAiModelRouter router;
  QgsAiModelRouter::ProviderSettings providerSettings = router.providerSettings( QgsAiModelRouter::Provider::Ollama );
  providerSettings.model = model;
  providerSettings.enabled = true;
  router.setProviderSettings( QgsAiModelRouter::Provider::Ollama, providerSettings );
  router.setToolRegistry( &registry );
  router.setToolUseEnabled( true );

  // The installed model must be detected as tool-capable.
  router.refreshLocalServers( true );
  QgsAiLocalServerCatalog *catalog = router.localServerCatalog( QgsAiModelRouter::Provider::Ollama );
  QTRY_VERIFY_WITH_TIMEOUT( catalog->state() != QgsAiLocalServerCatalog::ServerState::Unknown, 15000 );
  QVERIFY2( router.isProviderAvailable( QgsAiModelRouter::Provider::Ollama ), qPrintable( router.credentialStatus( QgsAiModelRouter::Provider::Ollama ) ) );
  QVERIFY2( !catalog->model( model ).id.isEmpty(), "The model is not installed or does not support tools." );

  QgsAiChatMessage system;
  system.role = QgsAiChatRole::System;
  system.content = u"You are a test assistant. Use the available tools when asked."_s;
  QList<QgsAiChatMessage> history = { system, userMessage( u"Call the echo tool once, then tell me exactly what it returned."_s ) };

  // Turn 1: the model asks for the tool.
  QSignalSpy toolCallsSpy( &router, &QgsAiModelRouter::toolCallsRequested );
  QSignalSpy finishedSpy( &router, &QgsAiModelRouter::requestFinished );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, history, true );
  QTRY_VERIFY_WITH_TIMEOUT( toolCallsSpy.count() + finishedSpy.count() == 1, 300000 );
  QVERIFY2( toolCallsSpy.count() == 1, finishedSpy.isEmpty() ? "no tool call" : qPrintable( finishedSpy.first().at( 3 ).toString() + finishedSpy.first().at( 4 ).toString() ) );
  const QList<QgsAiToolCall> calls = toolCallsSpy.takeFirst().at( 3 ).value<QList<QgsAiToolCall>>();
  QVERIFY( !calls.isEmpty() );
  QCOMPARE( calls.first().name, u"echo"_s );

  // Turn 2: the tool result goes back and the model answers from it.
  QgsAiChatMessage assistant;
  assistant.role = QgsAiChatRole::Assistant;
  QVariantMap call;
  call.insert( u"id"_s, calls.first().id );
  call.insert( u"name"_s, calls.first().name );
  call.insert( u"args"_s, calls.first().args.toVariantMap() );
  assistant.metadata.insert( u"tool_calls"_s, QVariantList { call } );
  QgsAiChatMessage toolResult;
  toolResult.role = QgsAiChatRole::Tool;
  toolResult.content = u"{\"echo\":\"strata-marker-7391\"}"_s;
  toolResult.metadata.insert( u"tool_call_id"_s, calls.first().id );
  toolResult.metadata.insert( u"tool_name"_s, calls.first().name );
  history << assistant << toolResult;

  router.setToolUseEnabled( false );
  router.startChatRequest( QgsAiModelRouter::Provider::Ollama, history, true );
  QTRY_COMPARE_WITH_TIMEOUT( finishedSpy.count(), 1, 300000 );
  const QList<QVariant> args = finishedSpy.takeFirst();
  QVERIFY2( args.at( 1 ).toBool(), qPrintable( args.at( 4 ).toString() ) );
  QVERIFY2( args.at( 3 ).toString().contains( u"strata-marker-7391"_s ), qPrintable( args.at( 3 ).toString() ) );
}

QGSTEST_MAIN( TestQgsAiModelRouter )
#include "testqgsaimodelrouter.moc"
