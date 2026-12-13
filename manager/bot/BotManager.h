#ifndef BOTMANAGER_H
#define BOTMANAGER_H

#include <QObject>
#include <QVector>
#include <QString>
#include <QProcess>
#include <QDateTime>
#include <QMap>
#include <QSet>
#include <QMutex>
#include <QSemaphore>
#include <QHash>
#include <QReadWriteLock>
#include <QPointer>
#include <memory>
#include <optional>
#include "PendingRequestMap.h"
#include "protocol.qpb.h"
#include "connection.qpb.h"
#include "player.qpb.h"
#include "inventory.qpb.h"
#include "chat.qpb.h"
#include "commands.qpb.h"
#include "input.qpb.h"
#include "common.qpb.h"
#include "meteor.qpb.h"
#include "baritone.qpb.h"
#include "world.qpb.h"
#include "screen.qpb.h"
#include "registry.qpb.h"
#include "entities.qpb.h"
#include "stats.qpb.h"
#include "window.qpb.h"
#include "plugin.qpb.h"
#include "WindowLayout.h"
#include "WorldData.h"
#include "SectionDirtyTracker.h"
#include "RetainedSections.h"
#include "RetainedExtras.h"
#include "world/BlockRegistry.h"
#include "world/ItemRegistry.h"
#include "saving/WorldAutoSaver.h"
#include "crafting/RecipeRegistry.h"

using SettingType = mankool::mcbot::protocol::SettingInfo::SettingType;
using BaritoneSettingType = mankool::mcbot::protocol::BaritoneSettingInfo::SettingType;

class LogManager;
class BotConsoleWidget;
class MeteorModulesWidget;
class BaritoneWidget;
class BotDebugWidget;
class ScriptEngine;
class ScriptsWidget;

// Custom types for Baritone settings
struct RGBColor {
    uint32_t red = 0;
    uint32_t green = 0;
    uint32_t blue = 0;
};

struct Vec3i {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
};

enum class BlockRotation {
    None = 0,
    Clockwise90 = 1,
    Clockwise180 = 2,
    CounterClockwise90 = 3
};

enum class BlockMirror {
    None = 0,
    LeftRight = 1,
    FrontBack = 2
};

struct MapMetadata {
    QStringList possibleKeys;
    QStringList possibleValues;
};

// Custom types for Meteor settings
struct RGBAColor {
    uint32_t red = 0;
    uint32_t green = 0;
    uint32_t blue = 0;
    uint32_t alpha = 255;
};

struct Vector3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Keybind {
    QString keyName;
};

struct ESPBlockData {
    enum ShapeMode {
        Lines = 0,
        Sides = 1,
        Both = 2
    };
    ShapeMode shapeMode = Lines;
    RGBAColor lineColor;
    RGBAColor sideColor;
    bool tracer = false;
    RGBAColor tracerColor;
};

// Type aliases for QMap types (needed for Q_DECLARE_METATYPE)
using StringMap = QMap<QString, QString>;
using StringListMap = QMap<QString, QStringList>;
using ESPBlockDataMap = QMap<QString, ESPBlockData>;

// Declare metatypes for QVariant
Q_DECLARE_METATYPE(RGBColor)
Q_DECLARE_METATYPE(Vec3i)
Q_DECLARE_METATYPE(BlockRotation)
Q_DECLARE_METATYPE(BlockMirror)
Q_DECLARE_METATYPE(MapMetadata)
Q_DECLARE_METATYPE(RGBAColor)
Q_DECLARE_METATYPE(Vector3d)
Q_DECLARE_METATYPE(Keybind)
Q_DECLARE_METATYPE(ESPBlockData)
Q_DECLARE_METATYPE(StringMap)
Q_DECLARE_METATYPE(StringListMap)
Q_DECLARE_METATYPE(ESPBlockDataMap)

enum class BotStatus {
    Offline,
    Starting,
    Online,
    Stopping,
    Error
};

struct MeteorSettingData {
    QString name;
    QString groupName;
    QVariant currentValue;
    QString description;
    SettingType type;
    double minValue;
    double maxValue;
    bool hasMin;
    bool hasMax;
    QStringList possibleValues;  // For enum types
};

struct MeteorModuleData {
    QString name;
    QString category;
    QString description;
    bool enabled;
    QMap<QString, MeteorSettingData> settings;
};

struct BaritoneSettingData {
    QString name;
    BaritoneSettingType type;
    QVariant currentValue;
    QVariant defaultValue;
    QString description;
    QStringList possibleValues;
    MapMetadata mapMetadata;
};

struct BaritoneCommandData {
    QString name;
    QStringList aliases;
    QString shortDesc;
    QStringList longDesc;
};

struct BaritoneProcessInfo {
    QString processName;
    QString displayName;
    double priority = 0.0;
    bool isActive = false;
    bool isTemporary = false;
};

struct BaritoneProcessStatus {
    mankool::mcbot::protocol::PathEventTypeGadget::PathEventType eventType = mankool::mcbot::protocol::PathEventTypeGadget::PathEventType::PATH_EVENT_CALC_STARTED;
    bool isPathing = false;
    bool isCalculating = false;
    QString goalDescription;
    BaritoneProcessInfo activeProcess;
    bool hasActiveProcess = false;
    double estimatedTicksToGoal = 0.0;
    bool hasEstimatedTicks = false;
    double ticksRemainingInSegment = 0.0;
    bool hasTicksRemaining = false;
};

struct TabListPlayerData {
    QString name;
    QString uuid;
    int ping = 0;
    int gamemode = 0;
    QString displayName;
};

struct BotConfig {
    QString name;
    QString instance;
    QString account;
    QString accountId;
    QString server;
    int maxMemory = 4096;
    double restartThreshold = 48.0;
    bool autoConnect = true;
    bool autoRestart = true;
    bool tokenRefresh = true;
    bool debugLogging = false;
    bool saveWorldToDisk = true;

    WorldSaveSettings worldSaveSettings;

    struct ProxySettings {
        bool enabled = false;
        QString type = "SOCKS5";
        QString host;
        int port = 1080;
        QString username;
        QString password;
    } proxySettings;
};

struct BotInstance : public BotConfig {
    BotInstance() = default;
    explicit BotInstance(const BotConfig &config) : BotConfig(config) {}

    BotStatus status = BotStatus::Offline;
    mankool::mcbot::protocol::ServerConnectionStatus_QtProtobufNested::Status serverConnectionStatus = mankool::mcbot::protocol::ServerConnectionStatus_QtProtobufNested::Status::INITIAL;
    int connectionId = -1;
    int currentMemory = 0;
    bool tokenRefreshPending = false;

    enum class ProxyHealth { Unknown, Alive, Dead } proxyHealth = ProxyHealth::Unknown;
    bool proxyDisabledAutoReconnect = false;

    bool manualStop = false;
    // Set by a launch that should join bot->server, consumed at that launch's handshake.
    bool joinServerOnConnect = false;
    QDateTime startTime;

    QString playerUuid;
    int ownEntityId = 0; // 0 means unknown
    WorldPos position;
    bool positionKnown = false;
    float yaw = 0.0f;
    float pitch = 0.0f;
    mankool::mcbot::protocol::CameraTypeGadget::CameraType cameraType = mankool::mcbot::protocol::CameraTypeGadget::CameraType::FIRST_PERSON;
    QString dimension;

    float health = 0.0f;
    int foodLevel = 0;
    float saturation = 0.0f;
    int air = 0;
    int experienceLevel = 0;
    float experienceProgress = 0.0f;

    bool isRaining = false;
    bool isThundering = false;
    float rainLevel = 0.0f;
    float thunderLevel = 0.0f;

    QVector<mankool::mcbot::protocol::ItemStack> inventory;
    QVector<mankool::mcbot::protocol::ItemStack> enderChestItems;
    bool enderChestLoaded = false;  // true once ender chest has been opened this session
    int selectedSlot = 0;
    mankool::mcbot::protocol::ItemStack cursorItem;

    // Container state
    struct {
        bool isOpen = false;
        int containerId = -1;
        mankool::mcbot::protocol::ContainerUpdate::ContainerType containerType = mankool::mcbot::protocol::ContainerUpdate::ContainerType::OTHER;
        std::optional<mankool::mcbot::protocol::BlockPos> position;
        QVector<mankool::mcbot::protocol::ItemStack> items;
        std::optional<bool> contentsLoaded;   // unset: a mod from before contents_loaded
        std::optional<int> containerSize;     // unset: a mod from before container_size

        void clear() {
            isOpen = false;
            containerId = -1;
            containerType = mankool::mcbot::protocol::ContainerUpdate::ContainerType::OTHER;
            position.reset();
            items.clear();
            contentsLoaded.reset();
            containerSize.reset();
        }
    } containerState;

    QProcess* process = nullptr;
    qint64 minecraftPid = 0;
    // The latest launch's startup timeout; an earlier launch's, firing later, does nothing.
    quint64 startupTimeoutSerial = 0;

    // Network statistics
    qint64 bytesReceived = 0;
    qint64 bytesSent = 0;
    double dataRateIn = 0.0;   // bytes/sec
    double dataRateOut = 0.0;  // bytes/sec

    QPointer<BotConsoleWidget> consoleWidget;
    QPointer<MeteorModulesWidget> meteorWidget;
    QPointer<BaritoneWidget> baritoneWidget;
    QPointer<BotDebugWidget> debugWidget;
    ScriptEngine* scriptEngine = nullptr;
    QPointer<ScriptsWidget> scriptsWidget;

    // Custom instance-table column values (columnName -> display string),
    // computed by global scripts. Written and read on the main thread only.
    QMap<QString, QString> customColumns;

    // Meteor modules data
    QMap<QString, MeteorModuleData> meteorModules;

    QStringList meteorFriends;
    bool meteorFriendsKnown = false;

    QList<mankool::mcbot::protocol::HotkeyWatch> hotkeys;

    // Baritone data
    QMap<QString, BaritoneSettingData> baritoneSettings;
    QMap<QString, BaritoneCommandData> baritoneCommands;
    BaritoneProcessStatus baritoneProcessStatus;

    // Screen state (from ScreenDump)
    struct GuiWidgetData {
        int index = 0;
        QString widgetType;
        QString className;
        int x = 0, y = 0, width = 0, height = 0;
        bool active = false, visible = false, selected = false;
        QString text;
        QString editValue;
        bool editEditable = false;
    };

    struct GuiSlotData {
        int index = 0;
        int x = 0, y = 0;
        bool active = false;
        mankool::mcbot::protocol::ItemStack item;
    };

    struct ScreenState {
        QString screenId;
        QString screenClass;
        QString title;
        int width = 0, height = 0;
        QVector<GuiWidgetData> widgets;
        QVector<GuiSlotData> guiSlots;
    } screenState;

    // World data
    BotWorldData worldData;
    std::shared_ptr<BlockRegistry> blockRegistry;
    std::shared_ptr<ItemRegistry> itemRegistry;
    int dataVersion = 0;
    QString versionName;
    QString versionSeries = "main";
    bool versionIsSnapshot = false;
    QString modVersion;
    // Optional features the connected mod supports (e.g. "meteor", "baritone", "proxy").
    // Only meaningful while Online - the mod reports these in its handshake.
    QSet<QString> capabilities;
    bool hasCapability(const QString &cap) const { return capabilities.contains(cap); }
    // Game window geometry and monitor list as last reported by the mod (guarded by dataMutex).
    mankool::mcbot::protocol::WindowStateResponse windowState;
    bool windowStateKnown = false;
    // Auto-tiling cell, main thread only. Held while connected, and kept after a disconnect so a
    // relaunch can take it back if nobody else has.
    int windowCell = -1;
    bool isSingleplayer = false;
    QString singleplayerWorld;
    QString serverMotd;
    qint64 serverPing = 0;
    QString serverVersionName;
    int serverPlayersOnline = 0;
    int serverPlayersMax = 0;
    QMap<QString, TabListPlayerData> tabList;  // keyed by UUID

    std::shared_ptr<WorldAutoSaver> worldAutoSaver;
    QString worldAutoSaverServerIp;
    QVector<ChunkData> earlyChunkQueue;

    // Which chunk sections changed, for world.changed_sections(). Fed by
    // BotManager::markWorldDirty, never marked from handlers directly. shared_ptr so a
    // script thread can copy it out and keep polling safely after dropping the GIL.
    std::shared_ptr<SectionDirtyTracker> sectionDirty = std::make_shared<SectionDirtyTracker>();
    // Sections of unloaded columns, still readable by the section API for a while.
    // Under worldDataLock.
    std::shared_ptr<RetainedSections> retainedSections = std::make_shared<RetainedSections>();
    // Which columns' extras (biomes, block entities) changed, for world.changed_extras(); one
    // entry per column, at section_y 0. Same rules as sectionDirty.
    std::shared_ptr<SectionDirtyTracker> extrasDirty = std::make_shared<SectionDirtyTracker>();
    // Extras of unloaded columns, under worldDataLock.
    std::shared_ptr<RetainedExtras> retainedExtras = std::make_shared<RetainedExtras>();

    // Recipe registry
    RecipeRegistry recipeRegistry;

    std::shared_ptr<QMutex> dataMutex = std::make_shared<QMutex>();
    std::shared_ptr<QReadWriteLock> worldDataLock = std::make_shared<QReadWriteLock>();
};

class BotManager : public QObject
{
    Q_OBJECT

public:
    static BotManager& instance();

    // Delete copy constructor and assignment operator
    BotManager(const BotManager&) = delete;
    BotManager& operator=(const BotManager&) = delete;

    static QVector<BotInstance*>& getBots();
    static BotInstance* getBotByConnectionId(int connectionId);
    static BotInstance* getBotByName(const QString &name);

    static void addBot(const BotConfig &config);
    static void removeBot(const QString &name);
    static void clearAllBots();
    static void updateBot(const QString &name, const BotConfig &config);
    static void armStartupTimeout(const QString &botName);
    static bool verifyModVersion(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info);

    // Message handlers
    static void handleConnectionInfo(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info);
    static void handleServerStatus(int connectionId, const mankool::mcbot::protocol::ServerConnectionStatus &status);
    static void handlePlayerState(int connectionId, const mankool::mcbot::protocol::PlayerStateUpdate &state);
    static void handleInventoryUpdate(int connectionId, const mankool::mcbot::protocol::InventoryUpdate &inventory);
    static void handleInventoryDeltaUpdate(int connectionId, const mankool::mcbot::protocol::InventoryDeltaUpdate &delta);
    static void handleChatMessage(int connectionId, const mankool::mcbot::protocol::ChatMessage &chat);
    static void handleCommandResponse(int connectionId, const mankool::mcbot::protocol::CommandResponse &response);
    static void handleHeartbeat(int connectionId, const mankool::mcbot::protocol::HeartbeatMessage &heartbeat);
    static void handleModulesResponse(int connectionId, const mankool::mcbot::protocol::GetModulesResponse &response);
    static void handleModuleConfigResponse(int connectionId, const mankool::mcbot::protocol::SetModuleConfigResponse &response);
    static void handleModuleStateChanged(int connectionId, const mankool::mcbot::protocol::ModuleStateChanged &stateChange);
    static void handleFriendsUpdate(int connectionId, const mankool::mcbot::protocol::FriendsUpdate &update);

    // Baritone handlers
    static void handleBaritoneSettingsResponse(int connectionId, const mankool::mcbot::protocol::GetBaritoneSettingsResponse &response);
    static void handleBaritoneCommandsResponse(int connectionId, const mankool::mcbot::protocol::GetBaritoneCommandsResponse &response);
    static void handleBaritoneSettingsSetResponse(int connectionId, const mankool::mcbot::protocol::SetBaritoneSettingsResponse &response);
    static void handleBaritoneCommandResponse(int connectionId, const mankool::mcbot::protocol::ExecuteBaritoneCommandResponse &response);
    static void handleBaritoneSettingUpdate(int connectionId, const mankool::mcbot::protocol::BaritoneSettingUpdate &update);
    static void handleBaritoneProcessStatus(int connectionId, const mankool::mcbot::protocol::BaritoneProcessStatusUpdate &status);
    static void handleBaritoneLog(int connectionId, const mankool::mcbot::protocol::BaritoneLogMessage &log);

    static void handleHotkeyPressed(int connectionId, const mankool::mcbot::protocol::HotkeyPressed &event);

    // Block registry handlers
    static void handleQueryRegistry(int connectionId, const mankool::mcbot::protocol::QueryBlockRegistryMessage &query);
    static void handleBlockRegistry(int connectionId, const mankool::mcbot::protocol::BlockRegistryMessage &registry);

    // Item registry handlers
    static void handleQueryItemRegistry(int connectionId, const mankool::mcbot::protocol::QueryItemRegistryMessage &query);
    static void handleItemRegistry(int connectionId, const mankool::mcbot::protocol::ItemRegistryMessage &registry);

    // Entity tracking handler
    static void handleEntityUpdate(int connectionId, const mankool::mcbot::protocol::EntityUpdate &batch);

    // Tab list handlers
    static void handleTabListUpdate(int connectionId, const mankool::mcbot::protocol::TabListPlayerUpdate &update);
    static void handleTabListRemove(int connectionId, const mankool::mcbot::protocol::TabListPlayerRemove &remove);

    // Weather handler
    static void handleWeatherUpdate(int connectionId, const mankool::mcbot::protocol::WeatherUpdate &weather);

    // Map data handler
    static void handleMapData(int connectionId, const mankool::mcbot::protocol::MapDataMessage &mapData);

    // World data handlers
    static void handleChunkData(int connectionId, const mankool::mcbot::protocol::ChunkDataMessage &chunkData);
    static void handleBlockUpdate(int connectionId, const mankool::mcbot::protocol::BlockUpdateMessage &blockUpdate);
    static void handleMultiBlockUpdate(int connectionId, const mankool::mcbot::protocol::MultiBlockUpdateMessage &multiBlockUpdate);
    static void handleBlockEntityUpdate(int connectionId, const mankool::mcbot::protocol::BlockEntityUpdateMessage &update);
    static void handleChunkUnload(int connectionId, const mankool::mcbot::protocol::ChunkUnloadMessage &chunkUnload);
    static void handleLightUpdate(int connectionId, const mankool::mcbot::protocol::LightUpdateMessage &lightUpdate);
    static void handleContainerUpdate(int connectionId, const mankool::mcbot::protocol::ContainerUpdate &containerUpdate);
    static void handleScreenUpdate(int connectionId, const mankool::mcbot::protocol::ScreenDump &screen);

    // World interaction commands

    struct ReachQuery {
        int x = 0;
        int y = 0;
        int z = 0;
        bool sneak = false;
        bool hasFrom = false;
        int fromX = 0;
        int fromY = 0;
        int fromZ = 0;
        int face = 0;
    };

    static int maxReachQueriesPerCall();

    struct ReachBatchResult {
        enum class Status {
            Ok,             // result is fully populated and every entry is meaningful
            NotConnected,   // bot vanished between the caller's check and the send
            SendFailed,
            TimedOut,
            Partial,        // client answered fewer queries than asked (bot not in a world)
            TooLarge        // request would not fit in one message the client can receive
        };
        Status status = Status::Ok;
        QList<bool> results;
        int evaluated = 0;  // Partial: how many queries the client actually answered
        int maxQueries = 0; // TooLarge: how many would have fit
    };

    static ReachBatchResult sendCanReachBlocks(const QString &botName, const QList<ReachQuery> &queries, int timeoutMs = 5000);
    static void handleCanReachBlocksResponse(int connectionId, const mankool::mcbot::protocol::CanReachBlocksResponse &response);
    static void sendHoldAttack(const QString &botName, bool enabled, int durationTicks = 0,
                               const std::optional<mankool::mcbot::protocol::BlockPos> &target = std::nullopt);
    static bool getHoldAttackStatus(const QString &botName, int timeoutMs = 3000);
    static void handleHoldAttackStatusResponse(int connectionId, const mankool::mcbot::protocol::HoldAttackStatusResponse &response);
    static void sendHoldUse(const QString &botName, bool enabled, int durationTicks = 0);
    static bool getHoldUseStatus(const QString &botName, int timeoutMs = 3000);
    static void handleHoldUseStatusResponse(int connectionId, const mankool::mcbot::protocol::HoldUseStatusResponse &response);
    static void sendHoldKey(const QString &botName, mankool::mcbot::protocol::HeldKeyGadget::HeldKey key,
                            bool enabled, int durationTicks = 0);
    // nullopt when the bot is offline or did not answer in time.
    static std::optional<QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey>> getHeldKeys(const QString &botName, int timeoutMs = 3000);
    static void handleHeldKeysResponse(int connectionId, const mankool::mcbot::protocol::HeldKeysResponse &response);
    static std::optional<mankool::mcbot::protocol::PluginLoadResult> loadPlugin(const QString &botName, const QString &name,
        const QList<mankool::mcbot::protocol::PluginSource> &sources, const QString &mainClass, int timeoutMs = 120000);
    static void unloadPlugin(const QString &botName, const QString &name);
    static std::optional<mankool::mcbot::protocol::PluginListResponse> listPlugins(const QString &botName, int timeoutMs = 3000);
    static void sendPluginMessage(const QString &botName, const QString &plugin, const QString &channel, const QString &payload);
    // The reply's JSON; nullopt when the bot is offline or did not answer in time.
    static std::optional<QString> requestPluginMessage(const QString &botName, const QString &plugin, const QString &channel,
                                                       const QString &payload, int timeoutMs = 3000);
    static void handlePluginLoadResult(int connectionId, const mankool::mcbot::protocol::PluginLoadResult &result);
    static void handlePluginListResponse(int connectionId, const mankool::mcbot::protocol::PluginListResponse &response);
    static void handlePluginMessage(int connectionId, const mankool::mcbot::protocol::PluginMessage &message);
    static void handleMojangMappingsRequest(int connectionId, const mankool::mcbot::protocol::MojangMappingsRequest &request);
    static std::optional<QMap<QString, QMap<QString, qint64>>> getStatistics(const QString &botName, int timeoutMs = 5000);
    static void handlePlayerStatisticsResponse(int connectionId, const mankool::mcbot::protocol::PlayerStatisticsResponse &response);

    // Game window placement. Both calls block for the mod's reply; nullopt on timeout/offline.
    static std::optional<mankool::mcbot::protocol::WindowStateResponse> getWindowState(const QString &botName, int timeoutMs = 3000);
    static std::optional<mankool::mcbot::protocol::WindowStateResponse> setWindow(const QString &botName, const mankool::mcbot::protocol::SetWindowCommand &cmd, int timeoutMs = 3000);
    static void handleWindowState(int connectionId, const mankool::mcbot::protocol::WindowStateResponse &response);
    // Re-reads the BotWindows settings and re-tiles every online bot.
    static void reloadWindowLayout();
    // Forgets the bot's window state (on disconnect). Its grid cell is its list index, so
    // nothing moves until it reconnects and takes the same cell again.
    static void clearWindowState(const QString &botName);
    // Monitor names reported by online bots, for the settings UI.
    static QStringList knownMonitorNames();
    static void sendInteractWithBlock(const QString &botName, int x, int y, int z,
                                      mankool::mcbot::protocol::HandGadget::Hand hand = mankool::mcbot::protocol::HandGadget::Hand::MAIN_HAND,
                                      bool sneak = false,
                                      bool lookAtBlock = true,
                                      mankool::mcbot::protocol::BlockFaceGadget::BlockFace face = mankool::mcbot::protocol::BlockFaceGadget::BlockFace::FACE_AUTO);

    // Container interaction commands
    static void sendClickContainerSlot(const QString &botName, int slotIndex, int button, int clickType, bool silent = false);
    static void sendCloseContainer(const QString &botName);
    static void sendOpenInventory(const QString &botName);
    static void sendRequestInventoryResync(const QString &botName);

    // Whether bot consoles show Meteor module changes (the whole module, per change) and the
    // script actions that succeeded. Failures show either way. From Global Settings > Console.
    static void setConsoleLogging(bool moduleChanges, bool actionSuccess);

    // Screen widget interaction commands
    static void sendClickScreenWidget(const QString &botName, const QString &screenId, int widgetIndex, int button);
    static void sendClickScreenPosition(const QString &botName, const QString &screenId, double x, double y, int button);
    static void sendTypeText(const QString &botName, const QString &screenId, const QString &text);
    static void sendPressKey(const QString &botName, const QString &screenId, int keyCode, int modifiers);
    static void sendOpenGameMenu(const QString &botName);
    static void sendSwitchHotbarSlot(const QString &botName, int slot);
    static void sendLookAt(const QString &botName, double x, double y, double z,
                           mankool::mcbot::protocol::BlockFaceGadget::BlockFace face = mankool::mcbot::protocol::BlockFaceGadget::BlockFace::FACE_AUTO,
                           bool sneak = false);
    static void sendLookAtEntity(const QString &botName, int entityId, bool sneak = false, bool silent = false);
    static void sendSetRotation(const QString &botName, float yaw, float pitch, bool silent = false);
    static void sendSetCameraType(const QString &botName, mankool::mcbot::protocol::CameraTypeGadget::CameraType cameraType, bool silent = false);
    static void sendUseItem(const QString &botName, mankool::mcbot::protocol::HandGadget::Hand hand, bool silent = false);
    static void sendDropItem(const QString &botName, bool dropAll, bool silent = false);
    // Returns false without sending when the bot is unknown, not connected, or its proxy is dead.
    static bool sendConnectToServer(const QString &botName, const QString &address, bool silent = false);
    static void sendDisconnect(const QString &botName, const QString &reason = QString(), bool silent = false);
    static void sendChat(const QString &botName, const QString &message, bool silent = false);

    static void sendCommand(const QString &botName, const QString &commandText, bool silent = false);
    static void sendShutdownCommand(const QString &botName, const QString &reason = "");
    static void requestBaritoneSettings(const QString &botName);
    static void requestBaritoneCommands(const QString &botName);
    static void sendBaritoneCommand(const QString &botName, const QString &commandText);
    static void sendBaritoneSettingChange(const QString &botName, const QString &settingName, const QVariant &value);
    static void sendMeteorSettingChange(const QString &botName, const QString &moduleName, const QString &settingPath, const QVariant &value);
    static void setMeteorModuleEnabled(const QString &botName, const QString &moduleName, bool enabled);
    static void sendMeteorFriendChange(const QString &botName, const QStringList &add, const QStringList &remove);
    static void sendProxyConfig(const QString &botName);

    static void setHotkeys(const QString &botName, const QList<mankool::mcbot::protocol::HotkeyWatch> &hotkeys);
    static QList<mankool::mcbot::protocol::HotkeyWatch> getHotkeys(const QString &botName);
    static void sendHotkeys(const QString &botName);

    static QString getSettingPath(const mankool::mcbot::protocol::SettingInfo &setting);

signals:
    void botAdded(const QString &name);
    void botRemoved(const QString &name);
    void botUpdated(const QString &name);
    void proxyDisconnectDetected(const QString &botName);
    void meteorModulesReceived(const QString &botName);
    void meteorFriendsReceived(const QString &botName);
    void meteorSingleModuleUpdated(const QString &botName, const QString &moduleName);
    void baritoneSettingsReceived(const QString &botName);
    void baritoneCommandsReceived(const QString &botName);
    void baritoneSingleSettingUpdated(const QString &botName, const QString &settingName);
    void baritoneProcessStatusUpdated(const QString &botName);

private:
    explicit BotManager(QObject *parent = nullptr);

    QVector<BotInstance*>& getBotsImpl() { return botInstances; }
    BotInstance* getBotByConnectionIdImpl(int connectionId);
    BotInstance* getBotByNameImpl(const QString &name);
    BotInstance* findStartingBotByUuid(const QString &playerUuid);
    void armStartupTimeoutImpl(const QString &botName);
    void addBotImpl(const BotConfig &config);
    void removeBotImpl(const QString &name);
    void updateBotImpl(const QString &name, const BotConfig &config);
    bool verifyModVersionImpl(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info);
    void handleConnectionInfoImpl(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info);
    void loadRecipesFor(BotInstance *bot, const QString &version);
    void handleServerStatusImpl(int connectionId, const mankool::mcbot::protocol::ServerConnectionStatus &status);
    void handlePlayerStateImpl(int connectionId, const mankool::mcbot::protocol::PlayerStateUpdate &state);
    void handleInventoryUpdateImpl(int connectionId, const mankool::mcbot::protocol::InventoryUpdate &inventory);
    void handleInventoryDeltaUpdateImpl(int connectionId, const mankool::mcbot::protocol::InventoryDeltaUpdate &delta);
    void notifyInventoryChanged(BotInstance *bot);
    void handleChatMessageImpl(int connectionId, const mankool::mcbot::protocol::ChatMessage &chat);
    void handleCommandResponseImpl(int connectionId, const mankool::mcbot::protocol::CommandResponse &response);
    void handleHeartbeatImpl(int connectionId, const mankool::mcbot::protocol::HeartbeatMessage &heartbeat);
    void handleModulesResponseImpl(int connectionId, const mankool::mcbot::protocol::GetModulesResponse &response);
    void handleModuleConfigResponseImpl(int connectionId, const mankool::mcbot::protocol::SetModuleConfigResponse &response);
    void handleModuleStateChangedImpl(int connectionId, const mankool::mcbot::protocol::ModuleStateChanged &stateChange);
    void handleFriendsUpdateImpl(int connectionId, const mankool::mcbot::protocol::FriendsUpdate &update);
    void handleBaritoneSettingsResponseImpl(int connectionId, const mankool::mcbot::protocol::GetBaritoneSettingsResponse &response);
    void handleBaritoneCommandsResponseImpl(int connectionId, const mankool::mcbot::protocol::GetBaritoneCommandsResponse &response);
    void handleBaritoneSettingsSetResponseImpl(int connectionId, const mankool::mcbot::protocol::SetBaritoneSettingsResponse &response);
    void handleBaritoneCommandResponseImpl(int connectionId, const mankool::mcbot::protocol::ExecuteBaritoneCommandResponse &response);
    void handleBaritoneSettingUpdateImpl(int connectionId, const mankool::mcbot::protocol::BaritoneSettingUpdate &update);
    void handleBaritoneProcessStatusImpl(int connectionId, const mankool::mcbot::protocol::BaritoneProcessStatusUpdate &status);
    void handleBaritoneLogImpl(int connectionId, const mankool::mcbot::protocol::BaritoneLogMessage &log);
    void handleHotkeyPressedImpl(int connectionId, const mankool::mcbot::protocol::HotkeyPressed &event);
    void handleQueryRegistryImpl(int connectionId, const mankool::mcbot::protocol::QueryBlockRegistryMessage &query);
    void handleBlockRegistryImpl(int connectionId, const mankool::mcbot::protocol::BlockRegistryMessage &registry);
    void handleQueryItemRegistryImpl(int connectionId, const mankool::mcbot::protocol::QueryItemRegistryMessage &query);
    void handleItemRegistryImpl(int connectionId, const mankool::mcbot::protocol::ItemRegistryMessage &registry);
    void handleChunkDataImpl(int connectionId, const mankool::mcbot::protocol::ChunkDataMessage &chunkData);
    void handleBlockUpdateImpl(int connectionId, const mankool::mcbot::protocol::BlockUpdateMessage &blockUpdate);
    void handleMultiBlockUpdateImpl(int connectionId, const mankool::mcbot::protocol::MultiBlockUpdateMessage &multiBlockUpdate);
    void handleBlockEntityUpdateImpl(int connectionId, const mankool::mcbot::protocol::BlockEntityUpdateMessage &update);
    void handleChunkUnloadImpl(int connectionId, const mankool::mcbot::protocol::ChunkUnloadMessage &chunkUnload);

    void handleLightUpdateImpl(int connectionId, const mankool::mcbot::protocol::LightUpdateMessage &lightUpdate);
    void handleContainerUpdateImpl(int connectionId, const mankool::mcbot::protocol::ContainerUpdate &containerUpdate);
    void handleScreenUpdateImpl(int connectionId, const mankool::mcbot::protocol::ScreenDump &screen);

    // What a world mutation invalidates. Block entities are not part of the section
    // digest but are part of the column's extras, and a chunk load hands the saver the whole
    // column directly instead of going through its dirty set, so the trackers do not always
    // all apply.
    enum class WorldChange {
        Blocks,       // block states changed: section digests and the on-disk column both go stale
        BlockEntity,  // block entity NBT only: resave the column and its extras, digests are unaffected
        ChunkLoad,    // column (re)loaded: every section and its extras are stale, the saver got the chunk directly
        Contents,     // a container's contents were seen: its extras are stale, the saver got the chunk directly
    };

    // Single funnel for world mutations. Every dirty-tracking consumer is marked here so
    // adding one is a change in this function rather than an edit in each handler, and so
    // handlers cannot half-update the set of trackers. Call it after releasing worldDataLock:
    // the trackers take their own locks and must not nest inside it.
    void markWorldDirty(BotInstance *bot, WorldChange kind, const QVector<SectionKey> &sections);

    // Drops a column from world data and from every tracker, flushing pending saves first.
    void unloadColumn(BotInstance *bot, qint32 chunkX, qint32 chunkZ);

    void handleEntityUpdateImpl(int connectionId, const mankool::mcbot::protocol::EntityUpdate &batch);
    void handleWeatherUpdateImpl(int connectionId, const mankool::mcbot::protocol::WeatherUpdate &weather);
    void handleMapDataImpl(int connectionId, const mankool::mcbot::protocol::MapDataMessage &mapData);
    void handleTabListUpdateImpl(int connectionId, const mankool::mcbot::protocol::TabListPlayerUpdate &update);
    void handleTabListRemoveImpl(int connectionId, const mankool::mcbot::protocol::TabListPlayerRemove &remove);
    ReachBatchResult sendCanReachBlocksImpl(const QString &botName, const QList<ReachQuery> &queries, int timeoutMs);
    void handleCanReachBlocksResponseImpl(int connectionId, const mankool::mcbot::protocol::CanReachBlocksResponse &response);
    void sendHoldAttackImpl(const QString &botName, bool enabled, int durationTicks,
                            const std::optional<mankool::mcbot::protocol::BlockPos> &target);
    bool getHoldAttackStatusImpl(const QString &botName, int timeoutMs);
    void handleHoldAttackStatusResponseImpl(int connectionId, const mankool::mcbot::protocol::HoldAttackStatusResponse &response);
    void sendHoldUseImpl(const QString &botName, bool enabled, int durationTicks);
    bool getHoldUseStatusImpl(const QString &botName, int timeoutMs);
    void handleHoldUseStatusResponseImpl(int connectionId, const mankool::mcbot::protocol::HoldUseStatusResponse &response);
    void sendHoldKeyImpl(const QString &botName, mankool::mcbot::protocol::HeldKeyGadget::HeldKey key, bool enabled, int durationTicks);
    std::optional<QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey>> getHeldKeysImpl(const QString &botName, int timeoutMs);
    void handleHeldKeysResponseImpl(int connectionId, const mankool::mcbot::protocol::HeldKeysResponse &response);
    std::optional<mankool::mcbot::protocol::PluginLoadResult> loadPluginImpl(const QString &botName, const QString &name,
        const QList<mankool::mcbot::protocol::PluginSource> &sources, const QString &mainClass, int timeoutMs);
    void unloadPluginImpl(const QString &botName, const QString &name);
    std::optional<mankool::mcbot::protocol::PluginListResponse> listPluginsImpl(const QString &botName, int timeoutMs);
    void sendPluginMessageImpl(const QString &botName, const QString &plugin, const QString &channel, const QString &payload);
    std::optional<QString> requestPluginMessageImpl(const QString &botName, const QString &plugin, const QString &channel,
                                                    const QString &payload, int timeoutMs);
    void handlePluginLoadResultImpl(int connectionId, const mankool::mcbot::protocol::PluginLoadResult &result);
    void handlePluginListResponseImpl(int connectionId, const mankool::mcbot::protocol::PluginListResponse &response);
    void handlePluginMessageImpl(int connectionId, const mankool::mcbot::protocol::PluginMessage &message);
    void handleMojangMappingsRequestImpl(int connectionId, const mankool::mcbot::protocol::MojangMappingsRequest &request);
    std::optional<QMap<QString, QMap<QString, qint64>>> getStatisticsImpl(const QString &botName, int timeoutMs);
    void handlePlayerStatisticsResponseImpl(int connectionId, const mankool::mcbot::protocol::PlayerStatisticsResponse &response);
    std::optional<mankool::mcbot::protocol::WindowStateResponse> requestWindowStateImpl(const QString &botName, mankool::mcbot::protocol::ManagerToClientMessage &msg, int timeoutMs);
    void handleWindowStateImpl(int connectionId, const mankool::mcbot::protocol::WindowStateResponse &response);
    void applyWindowLayoutImpl(BotInstance *bot);
    void reloadWindowLayoutImpl();
    void sendInteractWithBlockImpl(const QString &botName, int x, int y, int z,
                                   mankool::mcbot::protocol::HandGadget::Hand hand, bool sneak, bool lookAtBlock,
                                   mankool::mcbot::protocol::BlockFaceGadget::BlockFace face);
    void sendClickContainerSlotImpl(const QString &botName, int slotIndex, int button, int clickType, bool silent = false);
    void sendCloseContainerImpl(const QString &botName);
    void sendOpenInventoryImpl(const QString &botName);
    void sendRequestInventoryResyncImpl(const QString &botName);
    void sendClickScreenWidgetImpl(const QString &botName, const QString &screenId, int widgetIndex, int button);
    void sendClickScreenPositionImpl(const QString &botName, const QString &screenId, double x, double y, int button);
    void sendTypeTextImpl(const QString &botName, const QString &screenId, const QString &text);
    void sendPressKeyImpl(const QString &botName, const QString &screenId, int keyCode, int modifiers);
    void sendOpenGameMenuImpl(const QString &botName);
    void sendSwitchHotbarSlotImpl(const QString &botName, int slot);
    void sendLookAtImpl(const QString &botName, double x, double y, double z,
                        mankool::mcbot::protocol::BlockFaceGadget::BlockFace face, bool sneak);
    void sendLookAtEntityImpl(const QString &botName, int entityId, bool sneak, bool silent);
    void sendSetRotationImpl(const QString &botName, float yaw, float pitch, bool silent);
    void sendSetCameraTypeImpl(const QString &botName, mankool::mcbot::protocol::CameraTypeGadget::CameraType cameraType, bool silent);
    void sendUseItemImpl(const QString &botName, mankool::mcbot::protocol::HandGadget::Hand hand, bool silent);
    void sendDropItemImpl(const QString &botName, bool dropAll, bool silent);
    bool sendConnectToServerImpl(const QString &botName, const QString &address, bool silent);
    void sendDisconnectImpl(const QString &botName, const QString &reason, bool silent);
    void sendChatImpl(const QString &botName, const QString &message, bool silent);
    // Bot lookup for a command: logs and returns nullptr when unknown or not connected.
    BotInstance *connectedBotForCommand(const QString &botName, const QString &action);
    void sendCommandImpl(const QString &botName, const QString &commandText, bool silent);
    void sendShutdownCommandImpl(const QString &botName, const QString &reason);
    void requestBaritoneSettingsImpl(const QString &botName);
    void requestBaritoneCommandsImpl(const QString &botName);
    void sendBaritoneCommandImpl(const QString &botName, const QString &commandText);
    void sendBaritoneSettingChangeImpl(const QString &botName, const QString &settingName, const QVariant &value);
    void sendMeteorSettingChangeImpl(const QString &botName, const QString &moduleName, const QString &settingPath, const QVariant &value);
    void sendMeteorFriendChangeImpl(const QString &botName, const QStringList &add, const QStringList &remove);

    // Helper to initialize WorldAutoSaver when both server and dataVersion are available
    void tryInitializeWorldAutoSaver(BotInstance* bot);

    // Drops everything cached for one play session (chunks, entities, block entities,
    // statistics, tab list), flushing it to disk first when world saving is on.
    void resetWorldState(BotInstance* bot);

    bool sendOutboundMessage(int connectionId, mankool::mcbot::protocol::ManagerToClientMessage &msg, bool silent = false, const QString &messageId = {});

    QVector<BotInstance*> botInstances;
    QMap<QString, std::shared_ptr<WorldAutoSaver>> m_sharedWorldSavers;
    QSet<QString> silentMessageIds;
    bool m_logModuleChanges = true;
    quint64 m_startupTimeoutSerial = 0;
    bool m_logActionSuccess = true;
    PendingRequestMap<QList<bool>> m_pendingCanReachBlocks;
    PendingRequestMap<bool> m_pendingHoldAttackStatus;
    PendingRequestMap<bool> m_pendingHoldUseStatus;
    PendingRequestMap<QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey>> m_pendingHeldKeys;
    PendingRequestMap<mankool::mcbot::protocol::PluginLoadResult> m_pendingPluginLoad;
    PendingRequestMap<mankool::mcbot::protocol::PluginListResponse> m_pendingPluginList;
    PendingRequestMap<QString> m_pendingPluginReply;
    // Payload is unused: the reply is merged into m_statsCache by the handler before the wake.
    PendingRequestMap<bool> m_pendingStatistics;
    QMutex m_statsCacheMutex;
    QHash<QString, QMap<QString, QMap<QString, qint64>>> m_statsCache;
    PendingRequestMap<mankool::mcbot::protocol::WindowStateResponse> m_pendingWindowState;
    // Main thread only: the settings dialog and the inbound handler both run there.
    WindowLayoutSettings m_windowLayoutSettings = WindowLayoutSettings::load();

    // Block state registry cache: data_version -> (state_id -> block_state_string)
    QMap<int, QMap<quint32, QString>> blockRegistryCache;
};

#endif // BOTMANAGER_H
