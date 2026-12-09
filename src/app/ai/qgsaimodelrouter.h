/***************************************************************************
    qgsaimodelrouter.h
    ---------------------
    begin                : April 2026
    copyright            : (C) 2026 by Francesco Mazzi
    email                : francemazzi at gmail dot com
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef QGSAIMODELROUTER_H
#define QGSAIMODELROUTER_H

#include "qgis_app.h"
#include "qgsaiprovidermodelcatalog.h"
#include "qgsaimodels.h"

#include <functional>
#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QNetworkReply>
#include <QObject>
#include <QQueue>
#include <QUrl>

class QgsAiLocalServerCatalog;
class QgsAiToolRegistry;
class QgsAiClaudeCodeRuntime;
class QNetworkRequest;
class QTimer;

class APP_EXPORT QgsAiModelRouter : public QObject
{
    Q_OBJECT

  public:
    enum class Provider
    {
      OpenAi,
      Codex,
      Claude,
      OpenRouter,
      Plan,
      Ollama //!< Local Ollama server; appended so persisted integer values stay stable
    };
    Q_ENUM( Provider )

    enum class CredentialMode
    {
      ApiKey,
      OAuth,
      ClaudeCode,
      None //!< Local servers: no credential is sent
    };
    Q_ENUM( CredentialMode )

    enum class OpenRouterRoutingProfile
    {
      CostOptimized,
      ToolUseOptimized
    };
    Q_ENUM( OpenRouterRoutingProfile )

    struct ProviderSettings
    {
        QString endpoint;
        QString model;
        QString authConfigId;
        CredentialMode credentialMode = CredentialMode::ApiKey;
        bool enabled = false;
        bool autoRouting = true;
    };

    explicit QgsAiModelRouter( QObject *parent = nullptr );
    static QString defaultClaudeModel();
    bool requiresProviderSelection() const;
    QString credentialStatus( Provider provider ) const;

    ProviderSettings providerSettings( Provider provider ) const;
    void setProviderSettings( Provider provider, const ProviderSettings &settings );

    QString startChatRequest( Provider provider, const QList<QgsAiChatMessage> &messages, bool stream = true );
    void cancelRequest( const QString &requestId );
    bool hasActiveRequest( const QString &requestId ) const;

    bool storeApiKey( Provider provider, const QString &apiKey, QString *errorMessage = nullptr );
    bool setCredentialMode( Provider provider, CredentialMode mode, QString *errorMessage = nullptr );
    bool setPlanSessionToken( const QString &token, QString *errorMessage = nullptr );
    bool clearPlanSessionToken( QString *errorMessage = nullptr );
    QString planSessionToken() const;
    QString planCredentialScope() const;
    QString verifiedPlanAccountId( bool refresh = false );
    QString cachedPlanAccountId() const;
    void setPlanAuthConfigId( const QString &authConfigId );
    //! Binds OpenRouter's managed prompt-cache session to the active local chat.
    void setPlanConversationId( const QString &conversationId );
    //! Binds an approved backend agent task to managed Plan requests only.
    void setPlanAgentRunId( const QString &agentRunId ) { mPlanAgentRunId = agentRunId.trimmed(); }
    QString planAgentRunId() const { return mPlanAgentRunId; }
    void setPlanClientSessionId( const QString &clientSessionId ) { mPlanClientSessionId = clientSessionId.trimmed(); }
    QString planClientSessionId() const { return mPlanClientSessionId; }
    //! Adds non-empty Plan agent context keys used by managed tool POSTs.
    void appendManagedToolContext( QJsonObject &body ) const;
    //! Starts a fresh OpenRouter prompt-cache session without deleting chat history.
    void resetPlanPromptCacheSession();

    bool applyAuthentication( Provider provider, QNetworkRequest &request, QString *errorMessage = nullptr ) const;
    Provider resolveProvider() const;

    /**
     * Returns true when \a provider is ready to serve a request: enabled, with
     * stored credentials (API key, OAuth token or env fallback) and — for the
     * Plan backend — a usable endpoint. The provider fallback chain only
     * contains usable providers.
     */
    bool isProviderUsable( Provider provider ) const;

    /**
     * Returns true when \a provider is "synced": it has stored credentials
     * (and, for the Plan backend, a usable endpoint), independent of the
     * \c enabled flag or the active selection. Used to filter the model picker
     * so only configured providers' models are offered.
     */
    bool isProviderAvailable( Provider provider ) const;

    //! Returns true for providers served by an inference server on the user's machine.
    static bool isLocalProvider( Provider provider ) { return provider == Provider::Ollama; }

    /**
     * Catalog that detects the local server behind \a provider and lists its
     * models. Returns nullptr for cloud providers.
     */
    QgsAiLocalServerCatalog *localServerCatalog( Provider provider ) const;

    /**
     * Probes every local server. Never called implicitly: the UI triggers it at
     * startup, when the model menu opens and from the settings page.
     */
    void refreshLocalServers( bool force = false );
    QgsAiProviderModelCatalog *providerCatalog( QgsAiProviderModelCatalog::Source source ) const;
    void refreshProviderCatalog( QgsAiProviderModelCatalog::Source source, bool force = false );
    void refreshProviderCatalogs();

    /**
     * Context window, in tokens, requested from the local server for the
     * selected model: the configured \c numCtx capped to the model's native
     * window. Returns 0 for cloud providers.
     */
    int localContextTokens( Provider provider ) const;

    /**
     * Token budget left for the chat history once the system prompt, the
     * advertised tool schemas and a reply reserve are subtracted from a local
     * model's context window. Returns \a defaultBudget for cloud providers.
     */
    int historyTokenBudget( Provider provider, int defaultBudget, int systemPromptChars ) const;

    /**
     * The provider the user explicitly selected as active. Persisted across
     * sessions in QgsSettings (\c ai/activeProvider). resolveProvider() returns
     * the selected provider; an unavailable selection never authorizes a switch.
     */
    Provider activeProvider() const;
    void setActiveProvider( Provider provider );

    static bool isUsablePlanEndpoint( const QString &endpoint );

    //! Default Plan chat endpoint used when nothing is configured yet.
    static QString defaultPlanEndpoint();

    /**
     * Resolves the Plan chat endpoint for this process: \c STRATA_PLAN_ENDPOINT when set
     * (dev launchers), otherwise a saved URL, including localhost and 127.0.0.1.
     * An empty value or example.invalid falls back to production.
     */
    static QString resolvedPlanEndpoint( const QString &persistedEndpoint );

    /**
     * Error reported by requestFinished() when a 2xx reply carried neither text nor tool calls
     * and no provider error. Callers compare against it to tell an empty reply from a real error.
     */
    static QString emptyCompletionErrorMessage();

    QString providerDisplayName( Provider provider ) const;
    QByteArray buildRequestPayload( Provider provider, const QList<QgsAiChatMessage> &messages, bool stream ) const;
    QString sanitizeErrorText( const QString &errorText ) const;
    bool hasStoredApiKey( Provider provider ) const;
    bool hasStoredOAuthRefreshToken( Provider provider ) const;
    bool hasClaudeCodeLogin() const;
    using ExternalToolExecutor = std::function<QJsonObject( const QString &, const QJsonObject &, const QString & )>;
    void setExternalToolExecutor( ExternalToolExecutor executor ) { mExternalToolExecutor = std::move( executor ); }
    void setOpenRouterRoutingProfile( OpenRouterRoutingProfile profile ) { mOpenRouterRoutingProfile = profile; }
    OpenRouterRoutingProfile openRouterRoutingProfile() const { return mOpenRouterRoutingProfile; }

    /**
     * Returns the OpenRouter `provider` routing preferences object. When
     * \a toolsAdvertised is true, `require_parameters` is always requested so
     * OpenRouter only routes to providers that support tool calling.
     */
    QJsonObject openRouterProviderPreferences( bool toolsAdvertised = false ) const;

    /**
     * Sets the tool registry used to advertise tools to the LLM. Pointer is borrowed,
     * caller retains ownership. Pass nullptr to disable tool advertising.
     */
    void setToolRegistry( QgsAiToolRegistry *registry ) { mToolRegistry = registry; }

    /**
     * Master switch for advertising tools to the model. When false, the request payload
     * will not include the `tools`/`tool_choice` fields, so the model cannot request a
     * tool call even if the registry has tools available.
     */
    void setToolUseEnabled( bool enabled ) { mToolUseEnabled = enabled; }
    bool toolUseEnabled() const { return mToolUseEnabled; }

    /**
     * Restricts advertised tools to \a toolNames. An empty list with this filter enabled
     * means no tools are advertised. clearAllowedToolsFilter() restores the default
     * "all available tools" behavior.
     */
    void setAllowedTools( const QStringList &toolNames );
    void clearAllowedToolsFilter();
    QStringList allowedTools() const { return mAllowedTools; }
    bool hasAllowedToolsFilter() const { return mAllowedToolsFilterEnabled; }

    void setAgentMode( const QString &mode ) { mAgentMode = mode.trimmed(); }
    QString agentMode() const { return mAgentMode; }

  signals:
    void retryWaiting( const QString &requestId, qint64 retryAtMs, int remainingSeconds, int retryNumber );
    void requestProgress( const QString &requestId, const QString &chunk );
    void requestFinished(
      const QString &requestId, bool success, const QString &providerName, const QString &responseText, const QString &errorMessage, int httpStatus, int retryCount, bool retriable, qint64 latencyMs
    );

    /**
     * Emitted when the model finishes a turn requesting one or more tool calls
     * (Anthropic stop_reason="tool_use" or OpenAI Responses function_call output items).
     * The session manager is expected to execute the tools and then call
     * \a continueWithToolResults to continue the conversation.
     */
    void toolCallsRequested( const QString &requestId, const QString &providerName, const QString &assistantText, const QList<QgsAiToolCall> &calls );

    /**
     * Emitted once per completed model response carrying token/cost accounting,
     * including responses that end in a tool-call turn. \a model is the model that
     * actually served the response when the provider reports it (OpenRouter routing
     * may differ from the requested model), otherwise the configured model.
     */
    void usageReported( const QString &requestId, const QString &providerName, const QString &model, const QgsAiUsage &usage );

  private slots:
    void onReplyReadyRead();
    void onReplyFinished();

  private:
    //! Wire protocol used to build payloads and parse responses, decoupled from Provider.
    enum class ApiWireFormat
    {
      OpenAiResponses,       //!< OpenAI Responses API (`input` items, `response.*` SSE events)
      OpenAiChatCompletions, //!< OpenAI Chat Completions API (`messages`, `choices[].delta` SSE chunks)
      AnthropicMessages,     //!< Anthropic Messages API
      OllamaChat,            //!< Ollama native `/api/chat` (NDJSON stream, tool arguments as objects)
      PlainMessages          //!< Simple `{role, content}` messages (Plan backend)
    };

    struct PendingToolCall
    {
        QString id; // tool_use_id (Anthropic) / call_id (OpenAI)
        QString name;
        QString argumentsRaw;        // accumulated JSON string (OpenAI streams it as deltas)
        QJsonObject argumentsObject; // Anthropic gives us this directly in the final response
        bool argumentsArePreParsed = false;
    };

    struct RequestContext
    {
        QString requestId;
        Provider provider = Provider::OpenAi;
        QList<QgsAiChatMessage> messages;
        bool stream = true;
        int attempt = 0;
        int maxRetries = 1;
        qint64 startedAtMs = 0;
        qint64 firstAttemptAtMs = 0;
        QString retryScope;
        bool retryForbidden = false;
        QString applicationErrorCode;
        QByteArray streamingBuffer;
        bool lineStream = false;
        QString aggregatedText;
        QString stopReason;                       // "end_turn", "tool_use", "stop", etc.
        QList<PendingToolCall> toolCalls;         // collected during streaming/parse
        QMap<int, int> streamItemIndexToToolCall; // Claude content_block index OR OpenAI output_index/tool_calls index → toolCalls index
        QgsAiClaudeCodeRuntime *claudeRuntime = nullptr;
        QNetworkReply *reply = nullptr;
        QTimer *watchdogTimer = nullptr;
        QString preDispatchError;
        int midStreamStatus = 0;
        QString midStreamError; // error delivered inside the SSE stream over HTTP 200
        int retryAfterSeconds = -1;               // from Retry-After header or SSE error.retry_after
        QgsAiUsage usage;       // token/cost accounting harvested from the response
        QString responseModel;
        QString requestedModel; // model that actually served the response (may differ from the requested one under routing)
    };

    QString requestScope( Provider provider ) const;
    bool dispatchRequest( RequestContext &context );
    void consumeReplyData( QNetworkReply *reply, bool atEnd );
    void finishRequest( const QString &requestId, bool success, const QString &responseText, const QString &errorMessage, int httpStatus, int retryCount, bool retriable, qint64 latencyMs );
    void queueFailedRequestFinish( const QString &requestId, const QString &errorMessage );
    void clearRequestTransport( RequestContext &context );
    void startRequestWatchdog( RequestContext &context, int transferTimeoutSeconds );
    bool shouldRetry( int httpStatus, QNetworkReply::NetworkError networkError, int attempt, int maxRetries ) const;
    QString extractTextFromResponse( Provider provider, const QJsonObject &object ) const;
    QString extractTextFromStreamEvent( Provider provider, const QJsonObject &object ) const;
    void extractToolCallsFromResponse( Provider provider, const QJsonObject &object, RequestContext &context ) const;
    void absorbStreamEvent( Provider provider, const QJsonObject &object, RequestContext &context );
    QString extractErrorMessageFromBody( Provider provider, const QByteArray &body ) const; //#spellok
    QString composeHttpErrorMessage( Provider provider, int httpStatus, const QByteArray &body ) const;
    QString roleForProvider( Provider provider, QgsAiChatRole role ) const;
    QJsonArray buildAnthropicAssistantContent( const QgsAiChatMessage &message ) const;
    QJsonArray buildAnthropicUserContent( const QgsAiChatMessage &message ) const;
    void appendOpenAiInputItems( Provider provider, const QgsAiChatMessage &message, QJsonArray &input ) const;
    void appendOpenAiChatMessages( const QgsAiChatMessage &message, QJsonArray &messages, QJsonArray &pendingImageMessages ) const;
    QJsonArray buildOllamaMessages( const QList<QgsAiChatMessage> &messages, bool attachImages ) const;
    QJsonArray advertisedToolSchemas( ApiWireFormat wireFormat ) const;
    void absorbOllamaChunk( const QJsonObject &object, RequestContext &context ) const;
    QUrl requestUrl( Provider provider ) const;
    ApiWireFormat wireFormatForProvider( Provider provider ) const;
    void finalizePendingToolCallArguments( RequestContext &context ) const;

    static QString generateRequestId();
    QString authHeaderName( Provider provider ) const;
    QString authHeaderValue( Provider provider, const QString &secret ) const;
    QString authConfigSettingKey( Provider provider ) const;
    QString providerSettingPrefix( Provider provider ) const;
    QString endpointSettingKey( Provider provider ) const;
    QString modelSettingKey( Provider provider ) const;
    QString enabledSettingKey( Provider provider ) const;
    QString credentialModeSettingKey( Provider provider ) const;
    QString autoRoutingSettingKey( Provider provider ) const;
    QString apiKeySettingKey( Provider provider ) const;
    QString planAuthConfigIdSettingKey() const;
    QString planSessionTokenSettingKey() const;
    QString planPromptCacheSessionId() const;
    QString storedApiKey( Provider provider ) const;
    QString resolvedRequestModel( Provider provider ) const;
    bool hasConfiguredCredential( Provider provider ) const;
    QString normalizedModelForProvider( Provider provider, const QString &model ) const;
    void loadPersistedProviderSettings();
    void persistProviderSettings( Provider provider, const ProviderSettings &settings ) const;
    RequestContext *contextFromReply( QNetworkReply *reply );

    bool mPlanIdentityFetching = false;
    QString mPlanIdentityScope, mPlanAccountId;
    qint64 mPlanIdentityExpires = 0;
    QMap<Provider, ProviderSettings> mProviderSettings;
    QSet<Provider> mVerifiedProviders;
    Provider mActiveProvider = Provider::OpenAi;
    QMap<QString, RequestContext> mRequests;
    ExternalToolExecutor mExternalToolExecutor;
    QgsAiToolRegistry *mToolRegistry = nullptr;
    QgsAiLocalServerCatalog *mOllamaCatalog = nullptr;
    QMap<QgsAiProviderModelCatalog::Source, QgsAiProviderModelCatalog *> mProviderCatalogs;
    bool mToolUseEnabled = false;
    bool mAllowedToolsFilterEnabled = false;
    QStringList mAllowedTools;
    QString mAgentMode;
    QString mPlanConversationId;
    QString mPlanAgentRunId;
    QString mPlanClientSessionId;
    mutable QString mCodexPromptCacheKey;
    OpenRouterRoutingProfile mOpenRouterRoutingProfile = OpenRouterRoutingProfile::CostOptimized;
};

#endif // QGSAIMODELROUTER_H
