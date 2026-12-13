#include "BotManager.h"
#include "logging/LogManager.h"
#include "network/PipeServer.h"
#include "prism/PrismLauncherManager.h"
#include "ui/BotConsoleWidget.h"
#include "ui/MeteorModulesWidget.h"
#include "ui/BaritoneWidget.h"
#include "ui/BotDebugWidget.h"
#include "scripting/ScriptEngine.h"
#include "scripting/ScriptMessageBus.h"
#include "ui/ScriptsWidget.h"
#include "scripting/PythonAPI.h"
#include "bot/ColumnExtrasObservation.h"
#include "world/MojangMappings.h"
#include <io/stream_reader.h>
#include <nbt_tags.h>
#include <optional>
#include <sstream>
#include <QCoreApplication>
#include <QDateTime>
#include <QDataStream>
#include <QTimer>
#include <QUuid>
#include <QtProtobuf/QProtobufSerializer>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QDir>

static QVariant baritoneProtoToVariant(
    const mankool::mcbot::protocol::BaritoneSettingValue &value,
    BaritoneSettingType type)
{
    switch (type) {
        case BaritoneSettingType::BOOLEAN:
            return value.boolValue();
        case BaritoneSettingType::INTEGER:
            return static_cast<int>(value.intValue());
        case BaritoneSettingType::DOUBLE:
            return static_cast<double>(value.doubleValue());
        case BaritoneSettingType::FLOAT:
            return value.floatValue();
        case BaritoneSettingType::LONG:
            return QVariant::fromValue(value.longValue());
        case BaritoneSettingType::STRING:
            if (value.hasStringValue()) {
                return value.stringValue();
            }
            return QVariant();
        case BaritoneSettingType::COLOR:
            return QVariant::fromValue(RGBColor{
                static_cast<uint32_t>(value.colorValue().red()),
                static_cast<uint32_t>(value.colorValue().green()),
                static_cast<uint32_t>(value.colorValue().blue())
            });
        case BaritoneSettingType::LIST:
            return QVariant::fromValue(value.listValue().items());
        case BaritoneSettingType::MAP_BLOCK_TO_BLOCK_LIST: {
            StringListMap map;
            for (auto it = value.blockToBlockListMapValue().entries().constBegin();
                 it != value.blockToBlockListMapValue().entries().constEnd(); ++it) {
                map[it.key()] = it.value().items();
            }
            return QVariant::fromValue(map);
        }
        case BaritoneSettingType::VEC3I:
            return QVariant::fromValue(Vec3i{
                static_cast<int32_t>(value.vec3iValue().x()),
                static_cast<int32_t>(value.vec3iValue().y()),
                static_cast<int32_t>(value.vec3iValue().z())
            });
        case BaritoneSettingType::BLOCK_ROTATION:
            return QVariant::fromValue(static_cast<BlockRotation>(value.rotationValue()));
        case BaritoneSettingType::BLOCK_MIRROR:
            return QVariant::fromValue(static_cast<BlockMirror>(value.mirrorValue()));
        case BaritoneSettingType::BI_CONSUMER:
        case BaritoneSettingType::CONSUMER:
            // These are not editable values
            return QVariant();
    }
    return QVariant();
}

static QVariant meteorProtoToVariant(
    const mankool::mcbot::protocol::MeteorSettingValue &value,
    SettingType type)
{
    switch (type) {
        case SettingType::BOOLEAN:
            return value.boolValue();
        case SettingType::INTEGER:
            return static_cast<int>(value.intValue());
        case SettingType::DOUBLE:
            return static_cast<double>(value.doubleValue());
        case SettingType::FLOAT:
            return static_cast<float>(value.floatValue());
        case SettingType::LONG:
            return QVariant::fromValue(value.longValue());
        case SettingType::STRING:
        case SettingType::ENUM:
            if (value.hasStringValue()) {
                return value.stringValue();
            }
            return QVariant();
        case SettingType::COLOR:
            return QVariant::fromValue(RGBAColor{
                static_cast<uint32_t>(value.colorValue().red()),
                static_cast<uint32_t>(value.colorValue().green()),
                static_cast<uint32_t>(value.colorValue().blue()),
                static_cast<uint32_t>(value.colorValue().alpha())
            });
        case SettingType::KEYBIND:
            return QVariant::fromValue(Keybind{value.keybindValue().keyName()});
        case SettingType::VECTOR3D:
            return QVariant::fromValue(Vector3d{
                value.vector3dValue().x(),
                value.vector3dValue().y(),
                value.vector3dValue().z()
            });
        case SettingType::BLOCK_LIST:
            return QStringList(value.blockListValue().blocks());
        case SettingType::ITEM_LIST:
            return QStringList(value.itemListValue().items());
        case SettingType::ENTITY_TYPE_LIST:
            return QStringList(value.entityTypeListValue().entityTypes());
        case SettingType::STATUS_EFFECT_LIST:
            return QStringList(value.statusEffectListValue().effects());
        case SettingType::PARTICLE_TYPE_LIST:
            return QStringList(value.particleTypeListValue().particles());
        case SettingType::MODULE_LIST:
            return QStringList(value.moduleListValue().modules());
        case SettingType::PACKET_LIST:
            return QStringList(value.packetListValue().packets());
        case SettingType::ENCHANTMENT_LIST:
            return QStringList(value.enchantmentListValue().enchantments());
        case SettingType::STORAGE_BLOCK_LIST:
            return QStringList(value.storageBlockListValue().storageBlocks());
        case SettingType::SOUND_EVENT_LIST:
            return QStringList(value.soundEventListValue().sounds());
        case SettingType::SCREEN_HANDLER_LIST:
            return QStringList(value.screenHandlerListValue().handlers());
        case SettingType::STRING_LIST:
            return QStringList(value.stringListValue().strings());
        case SettingType::ESP_BLOCK_DATA: {
            if (!value.hasEspBlockDataValue()) {
                LogManager::log("ESP_BLOCK_DATA setting received but espBlockDataValue not set in protobuf", LogManager::Warning);
                return QVariant();
            }
            const auto &espData = value.espBlockDataValue();
            ESPBlockData data;
            data.shapeMode = static_cast<ESPBlockData::ShapeMode>(espData.shapeMode());
            data.lineColor = RGBAColor{
                static_cast<uint32_t>(espData.lineColor().red()),
                static_cast<uint32_t>(espData.lineColor().green()),
                static_cast<uint32_t>(espData.lineColor().blue()),
                static_cast<uint32_t>(espData.lineColor().alpha())
            };
            data.sideColor = RGBAColor{
                static_cast<uint32_t>(espData.sideColor().red()),
                static_cast<uint32_t>(espData.sideColor().green()),
                static_cast<uint32_t>(espData.sideColor().blue()),
                static_cast<uint32_t>(espData.sideColor().alpha())
            };
            data.tracer = espData.tracer();
            data.tracerColor = RGBAColor{
                static_cast<uint32_t>(espData.tracerColor().red()),
                static_cast<uint32_t>(espData.tracerColor().green()),
                static_cast<uint32_t>(espData.tracerColor().blue()),
                static_cast<uint32_t>(espData.tracerColor().alpha())
            };
            return QVariant::fromValue(data);
        }
        case SettingType::BLOCK_ESP_CONFIG_MAP: {
            if (!value.hasBlockEspConfigMapValue()) {
                LogManager::log("BLOCK_ESP_CONFIG_MAP setting received but blockEspConfigMapValue not set in protobuf", LogManager::Warning);
                return QVariant();
            }
            const auto &mapProto = value.blockEspConfigMapValue();
            ESPBlockDataMap configMap;

            for (auto it = mapProto.configs().constBegin(); it != mapProto.configs().constEnd(); ++it) {
                const QString &blockName = it.key();
                const auto &espData = it.value();

                ESPBlockData data;
                data.shapeMode = static_cast<ESPBlockData::ShapeMode>(espData.shapeMode());
                data.lineColor = RGBAColor{
                    static_cast<uint32_t>(espData.lineColor().red()),
                    static_cast<uint32_t>(espData.lineColor().green()),
                    static_cast<uint32_t>(espData.lineColor().blue()),
                    static_cast<uint32_t>(espData.lineColor().alpha())
                };
                data.sideColor = RGBAColor{
                    static_cast<uint32_t>(espData.sideColor().red()),
                    static_cast<uint32_t>(espData.sideColor().green()),
                    static_cast<uint32_t>(espData.sideColor().blue()),
                    static_cast<uint32_t>(espData.sideColor().alpha())
                };
                data.tracer = espData.tracer();
                data.tracerColor = RGBAColor{
                    static_cast<uint32_t>(espData.tracerColor().red()),
                    static_cast<uint32_t>(espData.tracerColor().green()),
                    static_cast<uint32_t>(espData.tracerColor().blue()),
                    static_cast<uint32_t>(espData.tracerColor().alpha())
                };

                configMap.insert(blockName, data);
            }

            return QVariant::fromValue(configMap);
        }
        case SettingType::POTION:
        case SettingType::GENERIC:
            // Generic types - store as string if available
            if (value.hasStringValue()) {
                return value.stringValue();
            }
            return QVariant();
    }
    return QVariant();
}

static mankool::mcbot::protocol::BaritoneSettingValue variantToBaritoneProto(
    const QVariant &variant,
    BaritoneSettingType type)
{
    mankool::mcbot::protocol::BaritoneSettingValue protoValue;

    switch (type) {
        case BaritoneSettingType::BOOLEAN:
            protoValue.setBoolValue(variant.toBool());
            break;
        case BaritoneSettingType::INTEGER:
            protoValue.setIntValue(variant.toInt());
            break;
        case BaritoneSettingType::DOUBLE:
            protoValue.setDoubleValue(variant.toDouble());
            break;
        case BaritoneSettingType::FLOAT:
            protoValue.setFloatValue(variant.toFloat());
            break;
        case BaritoneSettingType::LONG:
            protoValue.setLongValue(variant.toLongLong());
            break;
        case BaritoneSettingType::STRING:
            protoValue.setStringValue(variant.toString());
            break;
        case BaritoneSettingType::COLOR: {
            RGBColor color = variant.value<RGBColor>();
            mankool::mcbot::protocol::RGBColor protoColor;
            protoColor.setRed(color.red);
            protoColor.setGreen(color.green);
            protoColor.setBlue(color.blue);
            protoValue.setColorValue(protoColor);
            break;
        }
        case BaritoneSettingType::LIST: {
            mankool::mcbot::protocol::StringList list;
            list.setItems(variant.toStringList());
            protoValue.setListValue(list);
            break;
        }
        case BaritoneSettingType::MAP_BLOCK_TO_BLOCK_LIST: {
            StringListMap map = variant.value<StringListMap>();
            mankool::mcbot::protocol::BlockToBlockListMap protoMap;
            QHash<QString, mankool::mcbot::protocol::StringList> hash;
            for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
                mankool::mcbot::protocol::StringList list;
                list.setItems(it.value());
                hash.insert(it.key(), list);
            }
            protoMap.setEntries(hash);
            protoValue.setBlockToBlockListMapValue(protoMap);
            break;
        }
        case BaritoneSettingType::VEC3I: {
            Vec3i vec = variant.value<Vec3i>();
            mankool::mcbot::protocol::Vec3i protoVec;
            protoVec.setX(vec.x);
            protoVec.setY(vec.y);
            protoVec.setZ(vec.z);
            protoValue.setVec3iValue(protoVec);
            break;
        }
        case BaritoneSettingType::BLOCK_ROTATION: {
            BlockRotation localRot = variant.value<BlockRotation>();
            protoValue.setRotationValue(
                static_cast<mankool::mcbot::protocol::BlockRotationGadget::BlockRotation>(
                    static_cast<int>(localRot)));
            break;
        }
        case BaritoneSettingType::BLOCK_MIRROR: {
            BlockMirror localMirror = variant.value<BlockMirror>();
            protoValue.setMirrorValue(
                static_cast<mankool::mcbot::protocol::BlockMirrorGadget::BlockMirror>(
                    static_cast<int>(localMirror)));
            break;
        }
        case BaritoneSettingType::BI_CONSUMER:
        case BaritoneSettingType::CONSUMER:
            // Not editable
            break;
    }

    return protoValue;
}

static QString variantToDisplayString(const QVariant &variant)
{
    if (variant.typeId() == QMetaType::Bool) {
        return variant.toBool() ? "true" : "false";
    } else if (variant.typeId() == QMetaType::Int || variant.typeId() == QMetaType::Double ||
               variant.typeId() == QMetaType::Float || variant.typeId() == QMetaType::LongLong) {
        return variant.toString();
    } else if (variant.typeId() == QMetaType::QString) {
        return variant.toString();
    } else if (variant.typeId() == QMetaType::QStringList) {
        return variant.toStringList().join(", ");
    } else if (variant.canConvert<RGBColor>()) {
        RGBColor c = variant.value<RGBColor>();
        return QString("rgb(%1,%2,%3)").arg(c.red).arg(c.green).arg(c.blue);
    } else if (variant.canConvert<RGBAColor>()) {
        RGBAColor c = variant.value<RGBAColor>();
        return QString("rgba(%1,%2,%3,%4)").arg(c.red).arg(c.green).arg(c.blue).arg(c.alpha);
    } else if (variant.canConvert<Vec3i>()) {
        Vec3i v = variant.value<Vec3i>();
        return QString("(%1, %2, %3)").arg(v.x).arg(v.y).arg(v.z);
    } else if (variant.canConvert<Vector3d>()) {
        Vector3d v = variant.value<Vector3d>();
        return QString("(%1, %2, %3)").arg(v.x).arg(v.y).arg(v.z);
    } else if (variant.canConvert<Keybind>()) {
        return variant.value<Keybind>().keyName;
    } else if (variant.canConvert<BlockRotation>()) {
        switch (variant.value<BlockRotation>()) {
            case BlockRotation::None: return "NONE";
            case BlockRotation::Clockwise90: return "CLOCKWISE_90";
            case BlockRotation::Clockwise180: return "CLOCKWISE_180";
            case BlockRotation::CounterClockwise90: return "COUNTERCLOCKWISE_90";
        }
    } else if (variant.canConvert<BlockMirror>()) {
        switch (variant.value<BlockMirror>()) {
            case BlockMirror::None: return "NONE";
            case BlockMirror::LeftRight: return "LEFT_RIGHT";
            case BlockMirror::FrontBack: return "FRONT_BACK";
        }
    } else if (variant.canConvert<QMap<QString, QString>>()) {
        QMap<QString, QString> map = variant.value<QMap<QString, QString>>();
        QStringList pairs;
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            pairs.append(QString("%1=%2").arg(it.key(), it.value()));
        }
        return pairs.join(", ");
    } else if (variant.canConvert<ESPBlockDataMap>()) {
        ESPBlockDataMap map = variant.value<ESPBlockDataMap>();
        if (map.isEmpty()) {
            return "(empty map)";
        }
        QStringList blockNames;
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            blockNames.append(it.key());
        }
        return QString("%1 block(s): %2").arg(map.size()).arg(blockNames.join(", "));
    }
    return "[Complex Data]";
}

static mankool::mcbot::protocol::MeteorSettingValue variantToMeteorProto(
    const QVariant &variant,
    SettingType type)
{
    mankool::mcbot::protocol::MeteorSettingValue protoValue;

    switch (type) {
        case SettingType::BOOLEAN:
            protoValue.setBoolValue(variant.toBool());
            break;
        case SettingType::INTEGER:
            protoValue.setIntValue(variant.toInt());
            break;
        case SettingType::DOUBLE:
            protoValue.setDoubleValue(variant.toDouble());
            break;
        case SettingType::FLOAT:
            protoValue.setFloatValue(variant.toFloat());
            break;
        case SettingType::LONG:
            protoValue.setLongValue(variant.toLongLong());
            break;
        case SettingType::STRING:
        case SettingType::ENUM:
        case SettingType::POTION:
        case SettingType::GENERIC:
            protoValue.setStringValue(variant.toString());
            break;
        case SettingType::COLOR: {
            RGBAColor color = variant.value<RGBAColor>();
            mankool::mcbot::protocol::RGBAColor protoColor;
            protoColor.setRed(color.red);
            protoColor.setGreen(color.green);
            protoColor.setBlue(color.blue);
            protoColor.setAlpha(color.alpha);
            protoValue.setColorValue(protoColor);
            break;
        }
        case SettingType::KEYBIND: {
            Keybind kb = variant.value<Keybind>();
            mankool::mcbot::protocol::Keybind protoKb;
            protoKb.setKeyName(kb.keyName);
            protoValue.setKeybindValue(protoKb);
            break;
        }
        case SettingType::VECTOR3D: {
            Vector3d vec = variant.value<Vector3d>();
            mankool::mcbot::protocol::Vector3d protoVec;
            protoVec.setX(vec.x);
            protoVec.setY(vec.y);
            protoVec.setZ(vec.z);
            protoValue.setVector3dValue(protoVec);
            break;
        }
        case SettingType::BLOCK_LIST: {
            mankool::mcbot::protocol::BlockList list;
            list.setBlocks(variant.toStringList());
            protoValue.setBlockListValue(list);
            break;
        }
        case SettingType::ITEM_LIST: {
            mankool::mcbot::protocol::ItemList list;
            list.setItems(variant.toStringList());
            protoValue.setItemListValue(list);
            break;
        }
        case SettingType::ENTITY_TYPE_LIST: {
            mankool::mcbot::protocol::EntityTypeList list;
            list.setEntityTypes(variant.toStringList());
            protoValue.setEntityTypeListValue(list);
            break;
        }
        case SettingType::STATUS_EFFECT_LIST: {
            mankool::mcbot::protocol::StatusEffectList list;
            list.setEffects(variant.toStringList());
            protoValue.setStatusEffectListValue(list);
            break;
        }
        case SettingType::PARTICLE_TYPE_LIST: {
            mankool::mcbot::protocol::ParticleTypeList list;
            list.setParticles(variant.toStringList());
            protoValue.setParticleTypeListValue(list);
            break;
        }
        case SettingType::MODULE_LIST: {
            mankool::mcbot::protocol::ModuleList list;
            list.setModules(variant.toStringList());
            protoValue.setModuleListValue(list);
            break;
        }
        case SettingType::PACKET_LIST: {
            mankool::mcbot::protocol::PacketList list;
            list.setPackets(variant.toStringList());
            protoValue.setPacketListValue(list);
            break;
        }
        case SettingType::ENCHANTMENT_LIST: {
            mankool::mcbot::protocol::EnchantmentList list;
            list.setEnchantments(variant.toStringList());
            protoValue.setEnchantmentListValue(list);
            break;
        }
        case SettingType::STORAGE_BLOCK_LIST: {
            mankool::mcbot::protocol::StorageBlockList list;
            list.setStorageBlocks(variant.toStringList());
            protoValue.setStorageBlockListValue(list);
            break;
        }
        case SettingType::SOUND_EVENT_LIST: {
            mankool::mcbot::protocol::SoundEventList list;
            list.setSounds(variant.toStringList());
            protoValue.setSoundEventListValue(list);
            break;
        }
        case SettingType::SCREEN_HANDLER_LIST: {
            mankool::mcbot::protocol::ScreenHandlerList list;
            list.setHandlers(variant.toStringList());
            protoValue.setScreenHandlerListValue(list);
            break;
        }
        case SettingType::STRING_LIST: {
            mankool::mcbot::protocol::MeteorStringList list;
            list.setStrings(variant.toStringList());
            protoValue.setStringListValue(list);
            break;
        }
        case SettingType::ESP_BLOCK_DATA: {
            ESPBlockData data = variant.value<ESPBlockData>();
            mankool::mcbot::protocol::ESPBlockData protoData;
            protoData.setShapeMode(static_cast<mankool::mcbot::protocol::ESPBlockData::ShapeMode>(data.shapeMode));

            mankool::mcbot::protocol::RGBAColor lineColor;
            lineColor.setRed(data.lineColor.red);
            lineColor.setGreen(data.lineColor.green);
            lineColor.setBlue(data.lineColor.blue);
            lineColor.setAlpha(data.lineColor.alpha);
            protoData.setLineColor(lineColor);

            mankool::mcbot::protocol::RGBAColor sideColor;
            sideColor.setRed(data.sideColor.red);
            sideColor.setGreen(data.sideColor.green);
            sideColor.setBlue(data.sideColor.blue);
            sideColor.setAlpha(data.sideColor.alpha);
            protoData.setSideColor(sideColor);

            protoData.setTracer(data.tracer);

            mankool::mcbot::protocol::RGBAColor tracerColor;
            tracerColor.setRed(data.tracerColor.red);
            tracerColor.setGreen(data.tracerColor.green);
            tracerColor.setBlue(data.tracerColor.blue);
            tracerColor.setAlpha(data.tracerColor.alpha);
            protoData.setTracerColor(tracerColor);

            protoValue.setEspBlockDataValue(protoData);
            break;
        }
        case SettingType::BLOCK_ESP_CONFIG_MAP: {
            ESPBlockDataMap configMap = variant.value<ESPBlockDataMap>();
            mankool::mcbot::protocol::BlockESPConfigMap protoMap;
            QHash<QString, mankool::mcbot::protocol::ESPBlockData> protoConfigs;

            for (auto it = configMap.constBegin(); it != configMap.constEnd(); ++it) {
                const QString &blockName = it.key();
                const ESPBlockData &data = it.value();

                mankool::mcbot::protocol::ESPBlockData protoData;
                protoData.setShapeMode(static_cast<mankool::mcbot::protocol::ESPBlockData::ShapeMode>(data.shapeMode));

                mankool::mcbot::protocol::RGBAColor lineColor;
                lineColor.setRed(data.lineColor.red);
                lineColor.setGreen(data.lineColor.green);
                lineColor.setBlue(data.lineColor.blue);
                lineColor.setAlpha(data.lineColor.alpha);
                protoData.setLineColor(lineColor);

                mankool::mcbot::protocol::RGBAColor sideColor;
                sideColor.setRed(data.sideColor.red);
                sideColor.setGreen(data.sideColor.green);
                sideColor.setBlue(data.sideColor.blue);
                sideColor.setAlpha(data.sideColor.alpha);
                protoData.setSideColor(sideColor);

                protoData.setTracer(data.tracer);

                mankool::mcbot::protocol::RGBAColor tracerColor;
                tracerColor.setRed(data.tracerColor.red);
                tracerColor.setGreen(data.tracerColor.green);
                tracerColor.setBlue(data.tracerColor.blue);
                tracerColor.setAlpha(data.tracerColor.alpha);
                protoData.setTracerColor(tracerColor);

                protoConfigs.insert(blockName, protoData);
            }

            protoMap.setConfigs(protoConfigs);
            protoValue.setBlockEspConfigMapValue(protoMap);
            break;
        }
    }

    return protoValue;
}

BotManager::BotManager(QObject *parent)
    : QObject(parent)
{
}

BotManager& BotManager::instance()
{
    static BotManager instance;
    return instance;
}

QVector<BotInstance*>& BotManager::getBots()
{
    return instance().getBotsImpl();
}

BotInstance* BotManager::getBotByConnectionId(int connectionId)
{
    return instance().getBotByConnectionIdImpl(connectionId);
}

BotInstance* BotManager::getBotByConnectionIdImpl(int connectionId)
{
    for (BotInstance *bot : std::as_const(botInstances)) {
        if (bot->connectionId == connectionId) {
            return bot;
        }
    }
    return nullptr;
}

BotInstance* BotManager::getBotByName(const QString &name)
{
    return instance().getBotByNameImpl(name);
}

BotInstance* BotManager::getBotByNameImpl(const QString &name)
{
    for (BotInstance *bot : std::as_const(botInstances)) {
        if (bot->name == name) {
            return bot;
        }
    }
    return nullptr;
}

bool BotManager::sendOutboundMessage(int connectionId, mankool::mcbot::protocol::ManagerToClientMessage &msg, bool silent, const QString &messageId)
{
    QString id = messageId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : messageId;
    msg.setMessageId(id);
    msg.setTimestamp(QDateTime::currentMSecsSinceEpoch());
    if (silent)
        silentMessageIds.insert(id);
    QProtobufSerializer serializer;
    QByteArray protoData = serializer.serialize(&msg);
    if (protoData.isEmpty()) {
        LogManager::log("Failed to serialize outbound message", LogManager::Error);
        return false;
    }
    QByteArray packet;
    QDataStream stream(&packet, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint32>(protoData.size());
    packet.append(protoData);
    PipeServer::sendToClient(connectionId, packet);
    return true;
}

// Called when a bot leaves a server and when a fresh client completes the handshake.
void BotManager::resetWorldState(BotInstance* bot)
{
    if (!bot) {
        return;
    }

    // The saver's own entity tracking is deliberately left alone: it is shared with
    // every other bot on this world, and is keyed by uuid so it needs no reset.
    if (bot->worldAutoSaver && bot->saveWorldToDisk) {
        bot->worldAutoSaver->flushAll();
    }

    {
        // Under the write lock, like unloadColumn: every pending section is logged as dropped
        // with its column's dimension while the chunks are still there to say what it is.
        QWriteLocker locker(bot->worldDataLock.get());
        bot->sectionDirty->clear([bot](qint32 chunkX, qint32 chunkZ) {
            const ChunkData *chunk = bot->worldData.getChunk(chunkX, chunkZ);
            return chunk ? chunk->dimension.toUtf8() : QByteArray();
        });
        bot->extrasDirty->clear([bot](qint32 chunkX, qint32 chunkZ) {
            const ChunkData *chunk = bot->worldData.getChunk(chunkX, chunkZ);
            return chunk ? chunk->dimension.toUtf8() : QByteArray();
        });
        // Otherwise a poll after the reconnect would read the previous world's sections.
        bot->retainedSections->clear();
        bot->retainedExtras->clear();
        bot->worldData.clearWorldState();
    }

    {
        QMutexLocker statsLocker(&m_statsCacheMutex);
        m_statsCache.remove(bot->name);
    }

    bot->ownEntityId = 0;

    QMutexLocker tabLocker(bot->dataMutex.get());
    bot->tabList.clear();
    bot->positionKnown = false;
    bot->dimension.clear();
}

void BotManager::tryInitializeWorldAutoSaver(BotInstance* bot)
{
    if (!bot) return;

    // Skip if world saving is disabled for this bot
    if (!bot->saveWorldToDisk) {
        return;
    }

    // Check if we have both requirements: server address/world and data version
    const bool hasTarget = bot->isSingleplayer ? !bot->singleplayerWorld.isEmpty() : !bot->server.isEmpty();
    if (!hasTarget || bot->dataVersion == 0) {
        return;
    }

    // Only initialize WorldAutoSaver when actually connected to a server
    if (bot->serverConnectionStatus != mankool::mcbot::protocol::ServerConnectionStatus_QtProtobufNested::Status::SUCCESSFUL) {
        return;
    }

    const QString saveKey = bot->isSingleplayer
        ? (bot->instance.isEmpty() ? "singleplayer" : bot->instance) + "/" + bot->singleplayerWorld
        : bot->server;

    // Check if already using the correct saver
    if (bot->worldAutoSaver && bot->worldAutoSaverServerIp == saveKey) {
        return;
    }

    // Server/world changed - disassociate from old saver
    if (bot->worldAutoSaver && bot->worldAutoSaverServerIp != saveKey) {
        LogManager::log(QString("[%1] Server changed from %2 to %3 - switching WorldAutoSaver")
                       .arg(bot->name, bot->worldAutoSaverServerIp, saveKey), LogManager::Info);
        QString oldKey = bot->worldAutoSaverServerIp;
        bot->worldAutoSaver.reset();

        bool stillUsed = false;
        for (const auto* b : std::as_const(botInstances)) {
            if (b != bot && b->worldAutoSaverServerIp == oldKey) {
                stillUsed = true;
                break;
            }
        }
        if (!stillUsed) {
            m_sharedWorldSavers.remove(oldKey);
        }
    }

    // Reuse existing shared saver if one already exists for this save key
    auto it = m_sharedWorldSavers.find(saveKey);
    if (it != m_sharedWorldSavers.end()) {
        LogManager::log(QString("[%1] Attaching to existing WorldAutoSaver for %2")
                       .arg(bot->name, saveKey), LogManager::Info);

        // Warn if this bot's save settings differ from the shared saver's
        const WorldSaveSettings& existing = (*it)->getSaveSettings();
        const WorldSaveSettings& incoming = bot->worldSaveSettings;
        if (existing.saveBlockEntities != incoming.saveBlockEntities ||
            existing.saveEntities      != incoming.saveEntities      ||
            existing.saveItemEntities  != incoming.saveItemEntities  ||
            existing.savePlayerData    != incoming.savePlayerData)
        {
            LogManager::log(QString("[%1] WorldSaveSettings mismatch for %2 - using settings from first bot that connected")
                           .arg(bot->name, saveKey), LogManager::Warning);
        }

        bot->worldAutoSaver = *it;
        bot->worldAutoSaverServerIp = saveKey;
    } else {
        MinecraftVersion version;
        version.dataVersion = bot->dataVersion;
        version.versionName = bot->versionName;
        version.series = bot->versionSeries;
        version.isSnapshot = bot->versionIsSnapshot;

        LogManager::log(QString("[%1] Creating WorldAutoSaver for %2 with version %3 (data version %4)")
                       .arg(bot->name, saveKey, version.versionName).arg(version.dataVersion), LogManager::Info);

        auto saver = std::make_shared<WorldAutoSaver>(saveKey, version, bot->worldSaveSettings);

        // Chunk provider searches all bots sharing this save key
        saver->setChunkProvider([saveKey, this](int cx, int cz, const QString& dim)
            -> std::optional<std::pair<ChunkData, QVector<BlockEntityData>>> {
            for (auto* b : std::as_const(botInstances)) {
                if (b->worldAutoSaverServerIp != saveKey) continue;
                QReadLocker locker(b->worldDataLock.get());
                const ChunkData* chunk = b->worldData.getChunk(cx, cz);
                if (!chunk) continue;
                auto bes = b->worldData.getBlockEntitiesInChunk(cx, cz, dim);
                return std::make_pair(*chunk, bes);
            }
            return std::nullopt;
        });

        m_sharedWorldSavers[saveKey] = saver;
        bot->worldAutoSaver = saver;
        bot->worldAutoSaverServerIp = saveKey;
    }

    // Process any chunks that were queued before the saver was ready
    if (!bot->earlyChunkQueue.isEmpty()) {
        LogManager::log(QString("[%1] Processing %2 early chunks...")
                       .arg(bot->name).arg(bot->earlyChunkQueue.size()), LogManager::Info);
        for (const auto& earlyChunk : std::as_const(bot->earlyChunkQueue)) {
            QVector<BlockEntityData> earlyBEs;
            {
                QReadLocker locker(bot->worldDataLock.get());
                earlyBEs = bot->worldData.getBlockEntitiesInChunk(earlyChunk.chunkX, earlyChunk.chunkZ, earlyChunk.dimension);
            }
            bot->worldAutoSaver->saveChunkAsync(earlyChunk, earlyBEs);
        }
        bot->earlyChunkQueue.clear();
        LogManager::log(QString("[%1] Finished processing early chunks").arg(bot->name), LogManager::Success);
    }
}

void BotManager::addBot(const BotConfig &config)
{
    instance().addBotImpl(config);
}

void BotManager::addBotImpl(const BotConfig &config)
{
    botInstances.append(new BotInstance(config));
    emit botAdded(config.name);
}

void BotManager::removeBot(const QString &name)
{
    instance().removeBotImpl(name);
}

void BotManager::removeBotImpl(const QString &name)
{
    for (int i = 0; i < botInstances.size(); ++i) {
        if (botInstances[i]->name == name) {
            if (botInstances[i]->scriptsWidget) {
                delete botInstances[i]->scriptsWidget;
                botInstances[i]->scriptsWidget = nullptr;
            }
            if (botInstances[i]->scriptEngine) {
                delete botInstances[i]->scriptEngine;
                botInstances[i]->scriptEngine = nullptr;
            }
            if (botInstances[i]->consoleWidget) {
                delete botInstances[i]->consoleWidget;
                botInstances[i]->consoleWidget = nullptr;
            }
            if (botInstances[i]->meteorWidget) {
                delete botInstances[i]->meteorWidget;
                botInstances[i]->meteorWidget = nullptr;
            }
            if (botInstances[i]->baritoneWidget) {
                delete botInstances[i]->baritoneWidget;
                botInstances[i]->baritoneWidget = nullptr;
            }
            if (botInstances[i]->debugWidget) {
                delete botInstances[i]->debugWidget;
                botInstances[i]->debugWidget = nullptr;
            }

            // The QProcess is owned by the launcher manager and would
            // otherwise outlive the bot it was started for.
            PrismLauncherManager::dropLaunchProcess(botInstances[i]);

            QString serverKey = botInstances[i]->worldAutoSaverServerIp;
            delete botInstances[i];
            botInstances.removeAt(i);

            // Remove shared saver if no remaining bot uses this server
            if (!serverKey.isEmpty()) {
                bool stillUsed = false;
                for (const auto* b : std::as_const(botInstances)) {
                    if (b->worldAutoSaverServerIp == serverKey) {
                        stillUsed = true;
                        break;
                    }
                }
                if (!stillUsed) {
                    m_sharedWorldSavers.remove(serverKey);
                }
            }

            emit botRemoved(name);
            return;
        }
    }
}

void BotManager::clearAllBots()
{
    while (!instance().botInstances.isEmpty()) {
        // Copied: removeBotImpl deletes the bot before emitting botRemoved(name)
        const QString name = instance().botInstances.first()->name;
        instance().removeBotImpl(name);
    }
}

void BotManager::updateBot(const QString &name, const BotConfig &config)
{
    instance().updateBotImpl(name, config);
}

void BotManager::updateBotImpl(const QString &name, const BotConfig &config)
{
    for (int i = 0; i < botInstances.size(); ++i) {
        if (botInstances[i]->name == name) {
            static_cast<BotConfig &>(*botInstances[i]) = config;
            emit botUpdated(name);
            return;
        }
    }
}

BotInstance* BotManager::findStartingBotByUuid(const QString &playerUuid)
{
    const QString normalizedUuid = QString(playerUuid).remove('-');
    for (BotInstance *b : std::as_const(botInstances)) {
        if (b->status == BotStatus::Starting && !b->accountId.isEmpty() &&
            QString(b->accountId).remove('-') == normalizedUuid) {
            return b;
        }
    }
    return nullptr;
}

void BotManager::armStartupTimeout(const QString &botName)
{
    instance().armStartupTimeoutImpl(botName);
}

void BotManager::armStartupTimeoutImpl(const QString &botName)
{
    BotInstance *armed = getBotByNameImpl(botName);
    if (!armed) return;
    // Counted across all bots, so a bot removed and added again cannot match an old timer.
    const quint64 serial = ++m_startupTimeoutSerial;
    armed->startupTimeoutSerial = serial;
    QTimer::singleShot(120000, this, [this, botName, serial]() {
        BotInstance *bot = getBotByNameImpl(botName);
        // A bot stopped and started again within the timeout is Starting for its new launch, whose own timer
        // is the one that counts.
        if (!bot || bot->startupTimeoutSerial != serial || bot->status != BotStatus::Starting) return;

        // A connection tells the two failures apart: with one, the game came up and then hung
        // (usually on its server connection). Left running it holds the Prism instance, which
        // silently swallows every later launch for that bot.
        const bool connected = bot->connectionId >= 0;
        LogManager::log(connected
                            ? QString("[%1] Startup timed out (connected, but never came up)").arg(botName)
                            : QString("[%1] Startup timed out (no connection after 2 minutes)").arg(botName),
                        LogManager::Error);
        bot->status = BotStatus::Error;

        // Only a pid from a live connection: one left over from an earlier run may name anything.
        if (connected && bot->minecraftPid != 0) {
            LogManager::log(QString("[%1] Stopping the Minecraft process it left behind (pid %2) so "
                                    "instance '%3' can be launched again")
                                .arg(botName).arg(bot->minecraftPid).arg(bot->instance),
                            LogManager::Warning);
            PrismLauncherManager::stopBot(bot->minecraftPid);
        }
        emit botUpdated(botName);
    });
}

bool BotManager::verifyModVersion(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info)
{
    return instance().verifyModVersionImpl(connectionId, info);
}

bool BotManager::verifyModVersionImpl(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info)
{
    const QString modVersion = info.modVersion();
    const QString managerVersion = QCoreApplication::applicationVersion();
    if (modVersion == managerVersion) {
        return true;
    }

    BotInstance *bot = findStartingBotByUuid(info.playerUuid());
    const QString name = bot ? bot->name : info.playerName();
    const QString displayModVersion = modVersion.isEmpty() ? QStringLiteral("unknown") : modVersion;
    LogManager::log(QString("[%1] Version mismatch: mod=%2 manager=%3 - update the mod/manager")
                        .arg(name, displayModVersion, managerVersion),
                    LogManager::Error);

    if (bot) {
        bot->status = BotStatus::Error;
        emit botUpdated(bot->name);
    }

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    mankool::mcbot::protocol::HandshakeReject reject;
    reject.setReason(QString("Version mismatch: mod is %1, manager is %2. "
                             "Update the mod and manager to matching versions.")
                         .arg(displayModVersion, managerVersion));
    reject.setManagerVersion(managerVersion);
    reject.setModVersion(modVersion);
    msg.setHandshakeReject(reject);
    sendOutboundMessage(connectionId, msg, true);

    return false;
}

void BotManager::handleConnectionInfo(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info)
{
    instance().handleConnectionInfoImpl(connectionId, info);
}

void BotManager::handleConnectionInfoImpl(int connectionId, const mankool::mcbot::protocol::ConnectionInfo &info)
{
    QString playerName = info.playerName();
    QString clientVersion = info.clientVersion();
    QString playerUuid = info.playerUuid();

    BotInstance *bot = findStartingBotByUuid(playerUuid);

    if (bot) {
        resetWorldState(bot);

        bot->connectionId = connectionId;
        bot->status = BotStatus::Online;
        bot->minecraftPid = info.processId();
        bot->startTime = QDateTime::currentDateTime();

        // Update max memory from connection info (convert bytes to MB)
        if (info.maxMemory() > 0) {
            bot->maxMemory = info.maxMemory() / (1024 * 1024);
        }

        // Store version info
        bot->dataVersion = info.dataVersion();
        bot->versionName = info.clientVersion();
        bot->versionSeries = info.versionSeries();
        bot->versionIsSnapshot = info.versionIsSnapshot();
        bot->modVersion = info.modVersion();
        const QStringList caps = info.capabilities();
        bot->capabilities = QSet<QString>(caps.begin(), caps.end());

        loadRecipesFor(bot, clientVersion);

        emit botUpdated(bot->name);

        // Send proxy config immediately so it's applied before any server connection.
        if (bot->hasCapability(QStringLiteral("proxy"))) {
            sendProxyConfig(bot->name);
        }

        // A script set these once; the mod starts with none.
        if (!bot->hotkeys.isEmpty()) {
            sendHotkeys(bot->name);
        }

        // Notify scripts: the bot's own engine and the global engine.
        if (bot->scriptEngine)
            bot->scriptEngine->fireEvent(QStringLiteral("bot_connected"), {bot->name});
        ScriptMessageBus::instance().fireEventForScope(
            QStringLiteral("_global"), QStringLiteral("bot_connected"), {bot->name});

        LogManager::log(QString("[%1] Connected as '%2' (Connection ID: %3)")
                       .arg(bot->name, playerName).arg(connectionId), LogManager::Success);

        // Sent after the proxy config on the same pipe, so the proxy is in place first.
        if (bot->joinServerOnConnect) {
            bot->joinServerOnConnect = false;
            LogManager::log(QString("[%1] Auto-connecting to %2").arg(bot->name, bot->server), LogManager::Info);
            sendConnectToServerImpl(bot->name, bot->server, true);
        }
    } else {
        LogManager::log(QString("Received ConnectionInfo for unknown bot '%1'")
                       .arg(playerName), LogManager::Warning);
    }

    if (bot && bot->debugLogging) {
        LogManager::log(QString("[%1] ConnectionInfo received").arg(bot->name), LogManager::Debug);
    }
}

void BotManager::loadRecipesFor(BotInstance *bot, const QString &version)
{
    if (RecipeRegistry::isCached(version)) {
        if (!bot->recipeRegistry.loadFromCache(version)) {
            LogManager::log(QString("[%1] Failed to load recipes for version %2").arg(bot->name, version),
                            LogManager::Error);
        }
        return;
    }

    // First time this version is seen. Fetched in the background rather than
    // waited for: this runs inside PipeServer's read loop, where spinning an
    // event loop lets a disconnect delete the socket that loop is still using.
    LogManager::log(QString("[%1] Downloading recipe data for version %2").arg(bot->name, version),
                    LogManager::Info);
    const QString name = bot->name;
    const int connectionId = bot->connectionId;
    RecipeRegistry::fetchCache(version, this, [this, name, version, connectionId](bool ok) {
        BotInstance *bot = getBotByNameImpl(name);
        // Gone, reconnected since, or back on another version.
        if (!bot || bot->status != BotStatus::Online || bot->connectionId != connectionId
            || bot->versionName != version) {
            return;
        }
        if (!ok || !bot->recipeRegistry.loadFromCache(version)) {
            LogManager::log(QString("[%1] Failed to load recipes for version %2").arg(name, version),
                            LogManager::Error);
            return;
        }
        LogManager::log(QString("[%1] Recipe data for version %2 ready").arg(name, version), LogManager::Info);
        emit botUpdated(name);
    });
}

void BotManager::handleServerStatus(int connectionId, const mankool::mcbot::protocol::ServerConnectionStatus &status)
{
    instance().handleServerStatusImpl(connectionId, status);
}

void BotManager::handleServerStatusImpl(int connectionId, const mankool::mcbot::protocol::ServerConnectionStatus &status)
{
    QString serverAddr = status.serverAddress();

    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (bot) {
        if (!serverAddr.isEmpty() && serverAddr != "Disconnected") {
            if (status.isSingleplayer()) {
                bot->singleplayerWorld = serverAddr;
            } else {
                bot->server = serverAddr;
                bot->singleplayerWorld.clear();
            }
            bot->isSingleplayer = status.isSingleplayer();
        }
        bot->serverConnectionStatus = status.status();

        // Persist server metadata fields
        if (!status.motd().isEmpty()) {
            bot->serverMotd = status.motd();
        }
        bot->serverPing = status.ping();
        if (!status.versionName().isEmpty()) {
            bot->serverVersionName = status.versionName();
        }
        bot->serverPlayersOnline = status.playersOnline();
        bot->serverPlayersMax = status.playersMax();

        // Detect abrupt connection drop (no disconnect packet) - may indicate proxy failure
        if (bot->proxySettings.enabled && status.disconnectReason() == "NETWORK_DROP") {
            emit proxyDisconnectDetected(bot->name);
        }

        // Detect invalid session (expired token) - set flag so manager can re-launch via Prism
        if (status.disconnectReason() == "INVALID_SESSION") {
            if (bot->tokenRefresh) {
                LogManager::log(QString("[%1] Invalid session detected, token refresh pending").arg(bot->name), LogManager::Warning);
                bot->tokenRefreshPending = true;
                sendShutdownCommandImpl(bot->name, "Token expired");
            }
        }

        // Clear world state and tab list when bot disconnects from server
        using Status = mankool::mcbot::protocol::ServerConnectionStatus_QtProtobufNested::Status;
        if (status.status() != Status::SUCCESSFUL) {
            resetWorldState(bot);
        }

        // Try to initialize WorldAutoSaver now that we have server address
        tryInitializeWorldAutoSaver(bot);

        emit botUpdated(bot->name);
    }

    if (bot && bot->debugLogging) {
        LogManager::log(QString("[%1] ServerStatus received").arg(bot->name), LogManager::Debug);
    }
}

void BotManager::handlePlayerState(int connectionId, const mankool::mcbot::protocol::PlayerStateUpdate &state)
{
    instance().handlePlayerStateImpl(connectionId, state);
}

void BotManager::handlePlayerStateImpl(int connectionId, const mankool::mcbot::protocol::PlayerStateUpdate &state)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (bot) {
        float oldHealth = bot->health;
        int oldFoodLevel = bot->foodLevel;

        if (!state.uuid().isEmpty()) {
            bot->playerUuid = state.uuid();
        }
        if (state.hasPosition()) {
            bot->position = {state.position().x(), state.position().y(), state.position().z()};
            bot->positionKnown = true;
        }
        bot->yaw   = state.yaw();
        bot->pitch = state.pitch();
        bot->cameraType = state.cameraType();
        if (!state.dimension().isEmpty()) {
            bot->dimension = state.dimension();
        }
        bot->ownEntityId = state.entityId();

        bot->health = state.health();
        bot->foodLevel = state.foodLevel();
        bot->saturation = state.saturation();
        bot->air = state.air();
        bot->experienceLevel = state.experienceLevel();
        bot->experienceProgress = state.experienceProgress();

        // Update player data for periodic save
        if (bot->saveWorldToDisk && bot->worldAutoSaver && bot->worldSaveSettings.savePlayerData) {
            PlayerSaveData psd;
            psd.uuid = bot->playerUuid;
            psd.x = bot->position.x();
            psd.y = bot->position.y();
            psd.z = bot->position.z();
            psd.yaw = bot->yaw;
            psd.pitch = bot->pitch;
            psd.dimension = bot->dimension;
            psd.health = bot->health;
            psd.foodLevel = bot->foodLevel;
            psd.saturation = bot->saturation;
            psd.experienceLevel = bot->experienceLevel;
            psd.experienceProgress = bot->experienceProgress;
            psd.totalExperience = state.totalExperience();
            psd.inventory = bot->inventory;
            if (bot->enderChestLoaded) {
                psd.enderItems = bot->enderChestItems;
            }
            bot->worldAutoSaver->setPlayerData(psd);
        }

        emit botUpdated(bot->name);

        if (bot->scriptEngine) {
            QVariantMap stateMap;
            stateMap["x"] = bot->position.x();
            stateMap["y"] = bot->position.y();
            stateMap["z"] = bot->position.z();
            stateMap["health"] = bot->health;
            stateMap["hunger"] = bot->foodLevel;
            stateMap["dimension"] = bot->dimension;

            QVariantList args;
            args << stateMap;
            bot->scriptEngine->fireEvent("player_state", args);

            if (oldHealth != bot->health) {
                QVariantList healthArgs;
                healthArgs << oldHealth << bot->health;
                bot->scriptEngine->fireEvent("health_change", healthArgs);
            }

            if (oldFoodLevel != bot->foodLevel) {
                QVariantList hungerArgs;
                hungerArgs << oldFoodLevel << bot->foodLevel;
                bot->scriptEngine->fireEvent("hunger_change", hungerArgs);
            }
        }
    }

    if (bot && bot->debugLogging) {
        LogManager::log(QString("[%1] PlayerState received").arg(bot->name), LogManager::Debug);
    }
}

void BotManager::handleInventoryUpdate(int connectionId, const mankool::mcbot::protocol::InventoryUpdate &inventory)
{
    instance().handleInventoryUpdateImpl(connectionId, inventory);
}

void BotManager::handleInventoryDeltaUpdate(int connectionId, const mankool::mcbot::protocol::InventoryDeltaUpdate &delta)
{
    instance().handleInventoryDeltaUpdateImpl(connectionId, delta);
}

static void applyInventorySlots(BotInstance *bot,
                                const QList<mankool::mcbot::protocol::ItemStack> &items)
{
    if (bot->inventory.isEmpty()) {
        bot->inventory.resize(41);
    }

    for (const auto &item : items) {
        int slot = item.slot();
        if (slot >= 0 && slot < bot->inventory.size()) {
            bot->inventory[slot] = item;
        }
    }
}

void BotManager::handleInventoryUpdateImpl(int connectionId, const mankool::mcbot::protocol::InventoryUpdate &inventory)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    {
        QMutexLocker locker(bot->dataMutex.get());
        bot->selectedSlot = inventory.selectedSlot();
        bot->cursorItem = inventory.cursorItem();
        applyInventorySlots(bot, inventory.items());
    }

    notifyInventoryChanged(bot);

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] InventoryUpdate received: %2 items, selected slot %3")
                            .arg(bot->name)
                            .arg(inventory.items().size())
                            .arg(static_cast<int>(inventory.selectedSlot())),
                        LogManager::Debug);
    }
}

void BotManager::handleInventoryDeltaUpdateImpl(int connectionId, const mankool::mcbot::protocol::InventoryDeltaUpdate &delta)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    {
        QMutexLocker locker(bot->dataMutex.get());
        if (delta.hasSelectedSlot()) {
            bot->selectedSlot = delta.selectedSlot();
        }
        if (delta.hasCursorItem()) {
            bot->cursorItem = delta.cursorItem();
        }
        applyInventorySlots(bot, delta.changedItems());
    }

    notifyInventoryChanged(bot);

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] InventoryDeltaUpdate received: %2 changed slots%3%4")
                            .arg(bot->name)
                            .arg(delta.changedItems().size())
                            .arg(delta.hasSelectedSlot()
                                     ? QString(", selected slot %1").arg(static_cast<int>(delta.selectedSlot()))
                                     : QString())
                            .arg(delta.hasCursorItem() ? QString(", cursor item") : QString()),
                        LogManager::Debug);
    }
}

// Fires inventory_update from the bot's merged inventory, so scripts see the same full state
// whether the message that triggered it was a full snapshot or a delta.
void BotManager::notifyInventoryChanged(BotInstance *bot)
{
    if (!bot->scriptEngine) return;

    QVector<mankool::mcbot::protocol::ItemStack> items;
    int selectedSlot = 0;
    {
        QMutexLocker locker(bot->dataMutex.get());
        items = bot->inventory;
        selectedSlot = bot->selectedSlot;
    }

    QVariantList inventoryList;
    for (const auto &item : std::as_const(items)) {
        if (!item.itemId().isEmpty()) {
            QVariantMap itemMap;
            itemMap["slot"] = static_cast<int>(item.slot());
            itemMap["item_id"] = item.itemId();
            itemMap["count"] = static_cast<int>(item.count());
            itemMap["display_name"] = item.displayName();
            QVariantMap enchMap;
            for (const auto &[k, v] : item.enchantments().asKeyValueRange())
                enchMap[k] = static_cast<int>(v);
            itemMap["enchantments"] = enchMap;
            inventoryList.append(itemMap);
        }
    }

    QVariantList args;
    args << selectedSlot << QVariant(inventoryList);
    bot->scriptEngine->fireEvent("inventory_update", args);
}

void BotManager::handleChatMessage(int connectionId, const mankool::mcbot::protocol::ChatMessage &chat)
{
    instance().handleChatMessageImpl(connectionId, chat);
}

void BotManager::handleChatMessageImpl(int connectionId, const mankool::mcbot::protocol::ChatMessage &chat)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    QString typePrefix;
    QString chatTypeStr;
    QString minecraftTypePrefix;

    switch (chat.type()) {
        case mankool::mcbot::protocol::ChatMessage::Type::PLAYER_CHAT:
            typePrefix = QString("[%1]").arg(chat.sender());
            chatTypeStr = "PLAYER_CHAT";
            break;
        case mankool::mcbot::protocol::ChatMessage::Type::SYSTEM_MESSAGE:
            typePrefix = "[SYSTEM]";
            chatTypeStr = "SYSTEM_MESSAGE";
            break;
    }

    if (chat.hasMinecraftChatType()) {
        switch (chat.minecraftChatType()) {
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::MSG_COMMAND_INCOMING:
            minecraftTypePrefix = "[WHISPER] ";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::MSG_COMMAND_OUTGOING:
            minecraftTypePrefix = "[WHISPER OUT] ";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::EMOTE_COMMAND:
            minecraftTypePrefix = "[EMOTE] ";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::SAY_COMMAND:
            minecraftTypePrefix = "[SAY] ";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::TEAM_MSG_COMMAND_INCOMING:
            minecraftTypePrefix = "[TEAM] ";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::TEAM_MSG_COMMAND_OUTGOING:
            minecraftTypePrefix = "[TEAM OUT] ";
            break;
        default:
            minecraftTypePrefix = "";
            break;
        }
    }

    QString output = QString("%1%2 %3").arg(minecraftTypePrefix, typePrefix, chat.content());

    if (bot->consoleWidget) {
        bot->consoleWidget->appendResponse(true, output);
    }

    QVariantMap chatData;
    chatData["sender"] = chat.sender();
    chatData["content"] = chat.content();
    chatData["type"] = chatTypeStr;
    chatData["timestamp"] = static_cast<long long>(chat.timestamp());
    chatData["is_signed"] = chat.isSigned();
    // Redundant for per-bot scripts, essential for the global-scope copy.
    chatData["bot_name"] = bot->name;

    if (chat.hasSenderUuid()) {
        chatData["sender_uuid"] = chat.senderUuid();
    }

    if (chat.hasMinecraftChatType()) {
        QString minecraftType;
        switch (chat.minecraftChatType()) {
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::CHAT:
            minecraftType = "CHAT";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::MSG_COMMAND_INCOMING:
            minecraftType = "MSG_COMMAND_INCOMING";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::MSG_COMMAND_OUTGOING:
            minecraftType = "MSG_COMMAND_OUTGOING";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::EMOTE_COMMAND:
            minecraftType = "EMOTE_COMMAND";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::SAY_COMMAND:
            minecraftType = "SAY_COMMAND";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::TEAM_MSG_COMMAND_INCOMING:
            minecraftType = "TEAM_MSG_COMMAND_INCOMING";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::TEAM_MSG_COMMAND_OUTGOING:
            minecraftType = "TEAM_MSG_COMMAND_OUTGOING";
            break;
        case mankool::mcbot::protocol::ChatMessage::MinecraftChatType::UNKNOWN:
            minecraftType = "UNKNOWN";
            break;
        }
        chatData["minecraft_chat_type"] = minecraftType;
    }

    QVariantList args;
    args << chatData;

    if (bot->scriptEngine)
        bot->scriptEngine->fireEvent(QStringLiteral("chat_message"), args);
    // Global scripts coordinate several bots at once, so they need every bot's
    // chat, not just the chat of whichever bot tab is selected.
    ScriptMessageBus::instance().fireEventForScope(
        QStringLiteral("_global"), QStringLiteral("chat_message"), args);

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] ChatMessage received: %2").arg(bot->name, output), LogManager::Debug);
    }
}

void BotManager::handleCommandResponse(int connectionId, const mankool::mcbot::protocol::CommandResponse &response)
{
    instance().handleCommandResponseImpl(connectionId, response);
}

void BotManager::handleCommandResponseImpl(int connectionId, const mankool::mcbot::protocol::CommandResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    bool isSilent = silentMessageIds.remove(response.requestId());

    QString statusText;
    bool success = false;
    switch (response.status()) {
        case mankool::mcbot::protocol::CommandResponse::Status::SUCCESS:
            statusText = "SUCCESS";
            success = true;
            break;
        case mankool::mcbot::protocol::CommandResponse::Status::FAILED:
            statusText = "FAILED";
            break;
        case mankool::mcbot::protocol::CommandResponse::Status::IN_PROGRESS:
            statusText = "IN_PROGRESS";
            success = true;
            break;
        case mankool::mcbot::protocol::CommandResponse::Status::CANCELLED:
            statusText = "CANCELLED";
            break;
    }

    QString output = QString("[%1] %2").arg(statusText, response.message());

    // A failure always shows: it is the only place a script's fire-and-forget action says why
    // it did nothing.
    if (!isSilent && (!success || m_logActionSuccess)) {
        if (bot->consoleWidget) {
            bot->consoleWidget->appendResponse(success, output);
        }
    }

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] CommandResponse received: %2").arg(bot->name, output), LogManager::Debug);
    }
}

void BotManager::handleModulesResponse(int connectionId, const mankool::mcbot::protocol::GetModulesResponse &response)
{
    instance().handleModulesResponseImpl(connectionId, response);
}

void BotManager::handleModulesResponseImpl(int connectionId, const mankool::mcbot::protocol::GetModulesResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // Scripts read these from their own thread, so the map is built aside and swapped in under the lock.
    QMap<QString, MeteorModuleData> modules;
    for (const auto &protoModule : response.modules()) {
        MeteorModuleData moduleData;
        moduleData.name = protoModule.name();
        moduleData.category = protoModule.category();
        moduleData.description = protoModule.description();
        moduleData.enabled = protoModule.enabled();

        for (const auto &protoSetting : protoModule.settings()) {
            MeteorSettingData settingData;
            settingData.name = protoSetting.name();
            settingData.groupName = protoSetting.hasGroupName() ? protoSetting.groupName() : QString();
            settingData.currentValue = meteorProtoToVariant(protoSetting.currentValue(), protoSetting.type());
            settingData.description = protoSetting.hasDescription() ? protoSetting.description() : QString();
            settingData.type = protoSetting.type();
            settingData.hasMin = protoSetting.hasMinValue();
            settingData.hasMax = protoSetting.hasMaxValue();
            settingData.minValue = protoSetting.hasMinValue() ? protoSetting.minValue() : 0.0;
            settingData.maxValue = protoSetting.hasMaxValue() ? protoSetting.maxValue() : 0.0;
            settingData.possibleValues = QStringList();
            for (const auto &val : protoSetting.possibleValues()) {
                settingData.possibleValues.append(val);
            }

            QString settingPath = getSettingPath(protoSetting);
            moduleData.settings.insert(settingPath, settingData);
        }

        modules.insert(moduleData.name, moduleData);
    }

    {
        QMutexLocker locker(bot->dataMutex.get());
        bot->meteorModules = std::move(modules);
    }

    silentMessageIds.remove(response.requestId());

    LogManager::log(QString("[%1] Received %2 Meteor modules").arg(bot->name).arg(response.modules().size()), LogManager::Info);

    emit meteorModulesReceived(bot->name);
}

void BotManager::handleModuleConfigResponse(int connectionId, const mankool::mcbot::protocol::SetModuleConfigResponse &response)
{
    instance().handleModuleConfigResponseImpl(connectionId, response);
}

void BotManager::handleModuleConfigResponseImpl(int connectionId, const mankool::mcbot::protocol::SetModuleConfigResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    QString output;
    QString updatedModuleName;
    bool moduleFound = false;
    if (response.success()) {
        const auto &protoModule = response.updatedModule();
        updatedModuleName = protoModule.name();

        QMap<QString, MeteorSettingData> settings;
        for (const auto &protoSetting : protoModule.settings()) {
            MeteorSettingData settingData;
            settingData.name = protoSetting.name();
            settingData.groupName = protoSetting.hasGroupName() ? protoSetting.groupName() : QString();
            settingData.currentValue = meteorProtoToVariant(protoSetting.currentValue(), protoSetting.type());
            settingData.description = protoSetting.hasDescription() ? protoSetting.description() : QString();
            settingData.type = protoSetting.type();
            settingData.hasMin = protoSetting.hasMinValue();
            settingData.hasMax = protoSetting.hasMaxValue();
            settingData.minValue = protoSetting.hasMinValue() ? protoSetting.minValue() : 0.0;
            settingData.maxValue = protoSetting.hasMaxValue() ? protoSetting.maxValue() : 0.0;
            settingData.possibleValues = QStringList();
            for (const auto &val : protoSetting.possibleValues()) {
                settingData.possibleValues.append(val);
            }

            settings.insert(getSettingPath(protoSetting), settingData);
        }

        {
            QMutexLocker locker(bot->dataMutex.get());
            auto moduleIt = bot->meteorModules.find(protoModule.name());
            if (moduleIt != bot->meteorModules.end()) {
                moduleIt->enabled = protoModule.enabled();
                moduleIt->category = protoModule.category();
                moduleIt->description = protoModule.description();
                moduleIt->settings = std::move(settings);
                moduleFound = true;
            }
        }
    }

    const bool isSilent = silentMessageIds.remove(response.requestId());
    // A script sets settings many times a second; each answer is the whole module, so it is only
    // written out when someone asked to see it. A failure always is.
    const bool show = !isSilent && (!response.success() || m_logModuleChanges);

    if (show && response.success()) {
        const auto &protoModule = response.updatedModule();
        QString statusIcon = protoModule.enabled() ? "[✓]" : "[ ]";
        output = QString("Module updated: %1 %2").arg(statusIcon, protoModule.name());

        if (!protoModule.settings().empty()) {
            output += "\nSettings:";

            QMap<QString, QVector<const mankool::mcbot::protocol::SettingInfo*>> groupedSettings;
            for (const auto &setting : protoModule.settings()) {
                QString group = setting.hasGroupName() ? setting.groupName() : QString();
                groupedSettings[group].append(&setting);
            }

            for (auto it = groupedSettings.constBegin(); it != groupedSettings.constEnd(); ++it) {
                const QString &groupName = it.key();
                const auto &settings = it.value();

                if (!groupName.isEmpty()) {
                    output += QString("\n  [%1]").arg(groupName);
                }

                for (const auto *setting : settings) {
                    QString settingPath = getSettingPath(*setting);
                    QVariant value = meteorProtoToVariant(setting->currentValue(), setting->type());
                    output += QString("\n    %1 = %2").arg(settingPath, variantToDisplayString(value));
                }
            }
        }
    } else if (show) {
        output = QString("Error: %1").arg(response.errorMessage());
    }

    if (show) {
        if (bot->consoleWidget) {
            bot->consoleWidget->appendResponse(response.success(), output);
        }

        LogManager::log(QString("[%1] %2").arg(bot->name, output),
                        response.success() ? LogManager::Info : LogManager::Warning);
    }

    if (moduleFound) {
        emit meteorSingleModuleUpdated(bot->name, updatedModuleName);
    }
}

void BotManager::handleModuleStateChanged(int connectionId, const mankool::mcbot::protocol::ModuleStateChanged &stateChange)
{
    instance().handleModuleStateChangedImpl(connectionId, stateChange);
}

void BotManager::handleModuleStateChangedImpl(int connectionId, const mankool::mcbot::protocol::ModuleStateChanged &stateChange)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    bool moduleFound = false;
    {
        QMutexLocker locker(bot->dataMutex.get());
        auto moduleIt = bot->meteorModules.find(stateChange.moduleName());
        if (moduleIt != bot->meteorModules.end()) {
            MeteorModuleData &moduleData = *moduleIt;
            moduleFound = true;

            if (stateChange.hasEnabled()) {
                moduleData.enabled = stateChange.enabled();
            }

            for (auto it = stateChange.changedSettings().constBegin();
                 it != stateChange.changedSettings().constEnd(); ++it) {
                auto settingIt = moduleData.settings.find(it.key());
                if (settingIt != moduleData.settings.end()) {
                    settingIt->currentValue = meteorProtoToVariant(it.value(), settingIt->type);
                }
            }
        }
    }

    if (moduleFound) {
        emit meteorSingleModuleUpdated(bot->name, stateChange.moduleName());
    }
}

void BotManager::handleFriendsUpdate(int connectionId, const mankool::mcbot::protocol::FriendsUpdate &update)
{
    instance().handleFriendsUpdateImpl(connectionId, update);
}

void BotManager::handleFriendsUpdateImpl(int connectionId, const mankool::mcbot::protocol::FriendsUpdate &update)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // The bot sends this unasked whenever the list changes, so a no-op arrives only on connect.
    const QStringList friends = update.friends();
    if (bot->meteorFriendsKnown && bot->meteorFriends == friends) return;

    {
        QMutexLocker locker(bot->dataMutex.get());
        bot->meteorFriends = friends;
        bot->meteorFriendsKnown = true;
    }

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Meteor friends: %2").arg(bot->name,
                        friends.isEmpty() ? QStringLiteral("none") : friends.join(", ")),
                        LogManager::Debug);
    }

    emit meteorFriendsReceived(bot->name);
}

static QStringList parseCommandWithQuotes(const QString &commandText)
{
    QStringList result;
    QString current;
    bool inQuotes = false;
    bool escaped = false;

    for (int i = 0; i < commandText.length(); ++i) {
        QChar c = commandText[i];

        if (escaped) {
            current += c;
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            inQuotes = !inQuotes;
        } else if (c == ' ' && !inQuotes) {
            if (!current.isEmpty()) {
                result.append(current);
                current.clear();
            }
        } else {
            current += c;
        }
    }

    if (!current.isEmpty()) {
        result.append(current);
    }

    return result;
}

void BotManager::sendCommand(const QString &botName, const QString &commandText, bool silent)
{
    instance().sendCommandImpl(botName, commandText, silent);
}

void BotManager::sendShutdownCommand(const QString &botName, const QString &reason)
{
    instance().sendShutdownCommandImpl(botName, reason);
}

void BotManager::sendShutdownCommandImpl(const QString &botName, const QString &reason)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot send shutdown: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot send shutdown: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::ShutdownCommand shutdown;
    shutdown.setReason(reason);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setShutdown(shutdown);
    sendOutboundMessage(bot->connectionId, msg);

    LogManager::log(QString("Sent graceful shutdown command to bot '%1'").arg(botName), LogManager::Info);
}

void BotManager::sendCommandImpl(const QString &botName, const QString &commandText, bool silent)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot send command: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot send command: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    QStringList parts = parseCommandWithQuotes(commandText);
    if (parts.isEmpty()) {
        return;
    }

    QString cmd = parts[0].toLower();

    mankool::mcbot::protocol::ManagerToClientMessage msg;

    if (cmd == "connect") {
        if (parts.size() < 2) {
            LogManager::log("Usage: connect <server_address>", LogManager::Warning);
            return;
        }
        sendConnectToServerImpl(botName, parts.mid(1).join(' '), silent);
        return;
    }
    else if (cmd == "disconnect") {
        sendDisconnectImpl(botName, parts.size() > 1 ? parts.mid(1).join(' ') : QString(), silent);
        return;
    }
    else if (cmd == "chat") {
        if (parts.size() < 2) {
            LogManager::log("Usage: chat <message>", LogManager::Warning);
            return;
        }
        // Raw remainder of the line, so quotes and spacing reach the server as typed
        QString trimmed = commandText.trimmed();
        sendChatImpl(botName, trimmed.mid(trimmed.indexOf(' ') + 1).trimmed(), silent);
        return;
    }
    else if (cmd == "lookat") {
        if (parts.size() < 2) {
            LogManager::log("Usage: lookat <x> <y> <z> | lookat entity <id>", LogManager::Warning);
            return;
        }
        if (parts[1].toLower() == "entity") {
            if (parts.size() < 3) {
                LogManager::log("Usage: lookat entity <id>", LogManager::Warning);
                return;
            }
            bool ok;
            int entityId = parts[2].toInt(&ok);
            if (!ok) {
                LogManager::log("Invalid entity ID", LogManager::Warning);
                return;
            }
            sendLookAtEntityImpl(botName, entityId, false, silent);
            return;
        }
        if (parts.size() < 4) {
            LogManager::log("Usage: lookat <x> <y> <z>", LogManager::Warning);
            return;
        }
        bool okX, okY, okZ;
        double x = parts[1].toDouble(&okX);
        double y = parts[2].toDouble(&okY);
        double z = parts[3].toDouble(&okZ);
        if (!okX || !okY || !okZ) {
            LogManager::log("Invalid coordinates", LogManager::Warning);
            return;
        }
        mankool::mcbot::protocol::Vec3d pos;
        pos.setX(x);
        pos.setY(y);
        pos.setZ(z);
        mankool::mcbot::protocol::LookAtCommand lookAtCmd;
        lookAtCmd.setPosition(pos);
        msg.setLookAt(lookAtCmd);
    }
    else if (cmd == "rotate") {
        if (parts.size() < 3) {
            LogManager::log("Usage: rotate <yaw> <pitch>", LogManager::Warning);
            return;
        }
        bool okYaw, okPitch;
        float yaw = parts[1].toFloat(&okYaw);
        float pitch = parts[2].toFloat(&okPitch);
        if (!okYaw || !okPitch) {
            LogManager::log("Invalid rotation values", LogManager::Warning);
            return;
        }
        sendSetRotationImpl(botName, yaw, pitch, silent);
        return;
    }
    else if (cmd == "hotbar") {
        if (parts.size() < 2) {
            LogManager::log("Usage: hotbar <slot>", LogManager::Warning);
            return;
        }
        bool ok;
        int slot = parts[1].toInt(&ok);
        if (!ok || slot < 0 || slot > 8) {
            LogManager::log("Slot must be 0-8", LogManager::Warning);
            return;
        }
        mankool::mcbot::protocol::SwitchHotbarSlotCommand hotbarCmd;
        hotbarCmd.setSlot(slot);
        msg.setSwitchHotbar(hotbarCmd);
    }
    else if (cmd == "use") {
        bool offhand = parts.size() > 1 && parts[1].toLower() == "offhand";
        sendUseItemImpl(botName, offhand ? mankool::mcbot::protocol::HandGadget::Hand::OFF_HAND
                                         : mankool::mcbot::protocol::HandGadget::Hand::MAIN_HAND, silent);
        return;
    }
    else if (cmd == "drop") {
        sendDropItemImpl(botName, parts.size() > 1 && parts[1].toLower() == "all", silent);
        return;
    }
    else if (cmd == "shutdown") {
        mankool::mcbot::protocol::ShutdownCommand shutdownCmd;
        shutdownCmd.setReason(parts.size() > 1 ? parts.mid(1).join(' ') : "Console command");
        msg.setShutdown(shutdownCmd);
    }
    else if (cmd == "meteor") {
        if (parts.size() < 2) {
            LogManager::log("Usage: meteor list [category] | meteor toggle <module> | meteor set <module> <setting|enabled> <value> | meteor friends [add|remove <player>]", LogManager::Warning);
            return;
        }
        QString subCmd = parts[1].toLower();
        if (subCmd == "list") {
            mankool::mcbot::protocol::GetModulesRequest getModulesReq;
            if (parts.size() > 2) {
                getModulesReq.setCategoryFilter(parts[2]);
            }
            msg.setGetModules(getModulesReq);
        }
        else if (subCmd == "toggle") {
            if (parts.size() < 3) {
                LogManager::log("Usage: meteor toggle <module>", LogManager::Warning);
                return;
            }
            auto it = bot->meteorModules.constFind(parts[2]);
            if (it == bot->meteorModules.constEnd()) {
                LogManager::log(QString("[%1] Unknown Meteor module: %2").arg(bot->name, parts[2]), LogManager::Warning);
                return;
            }
            mankool::mcbot::protocol::SetModuleConfigCommand setModuleCmd;
            setModuleCmd.setModuleName(parts[2]);
            setModuleCmd.setEnabled(!it->enabled);
            msg.setSetModuleConfig(setModuleCmd);
        }
        else if (subCmd == "set") {
            if (parts.size() < 4) {
                LogManager::log("Usage: meteor set <module> <setting|group.setting|enabled> <value>", LogManager::Warning);
                return;
            }
            mankool::mcbot::protocol::SetModuleConfigCommand setModuleCmd;
            setModuleCmd.setModuleName(parts[2]);

            QString settingName = parts[3];

            if (settingName.toLower() == "enabled") {
                if (parts.size() < 5) {
                    LogManager::log("Usage: meteor set <module> enabled <true|false>", LogManager::Warning);
                    return;
                }
                QString value = parts[4].toLower();
                if (value == "true" || value == "1" || value == "on" || value == "yes") {
                    setModuleCmd.setEnabled(true);
                } else if (value == "false" || value == "0" || value == "off" || value == "no") {
                    setModuleCmd.setEnabled(false);
                } else {
                    LogManager::log("Invalid enabled value. Use: true/false, 1/0, on/off, yes/no", LogManager::Warning);
                    return;
                }
            } else {
                if (parts.size() < 5) {
                    LogManager::log("Usage: meteor set <module> <setting|group.setting> <value>", LogManager::Warning);
                    return;
                }
                QHash<QString, mankool::mcbot::protocol::MeteorSettingValue> settings;
                QString settingValue = parts.mid(4).join(' ');

                mankool::mcbot::protocol::MeteorSettingValue protoValue;
                protoValue.setStringValue(settingValue);
                settings.insert(settingName, protoValue);
                setModuleCmd.setSettings(settings);
            }
            msg.setSetModuleConfig(setModuleCmd);
        }
        else if (subCmd == "friends") {
            if (parts.size() < 3) {
                // What the bot last reported; a bare `meteor friends` also asks for it again.
                LogManager::log(QString("[%1] Meteor friends: %2").arg(bot->name,
                                bot->meteorFriends.isEmpty()
                                    ? (bot->meteorFriendsKnown ? QStringLiteral("none")
                                                               : QStringLiteral("not reported yet"))
                                    : bot->meteorFriends.join(", ")),
                                LogManager::Info);
                msg.setGetFriends(mankool::mcbot::protocol::GetFriendsRequest{});
            }
            else {
                QString action = parts[2].toLower();
                if (parts.size() < 4 || (action != "add" && action != "remove")) {
                    LogManager::log("Usage: meteor friends | meteor friends add <player> | meteor friends remove <player>", LogManager::Warning);
                    return;
                }
                mankool::mcbot::protocol::ModifyFriendsCommand modifyCmd;
                if (action == "add") {
                    modifyCmd.setAdd(parts.mid(3));
                } else {
                    modifyCmd.setRemove(parts.mid(3));
                }
                msg.setModifyFriends(modifyCmd);
            }
        }
        else {
            LogManager::log(QString("Unknown meteor subcommand: %1").arg(subCmd), LogManager::Warning);
            return;
        }
    }
    else {
        LogManager::log(QString("Unknown command: %1").arg(cmd), LogManager::Warning);
        return;
    }

    sendOutboundMessage(bot->connectionId, msg, silent);
}

QString BotManager::getSettingPath(const mankool::mcbot::protocol::SettingInfo &setting)
{
    return setting.hasGroupName() && !setting.groupName().isEmpty()
        ? QString("%1.%2").arg(setting.groupName(), setting.name())
        : setting.name();
}

void BotManager::handleHeartbeat(int connectionId, const mankool::mcbot::protocol::HeartbeatMessage &heartbeat)
{
    instance().handleHeartbeatImpl(connectionId, heartbeat);
}

void BotManager::handleHeartbeatImpl(int connectionId, const mankool::mcbot::protocol::HeartbeatMessage &heartbeat)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);

    if (bot) {
        // Update current memory usage (convert bytes to MB)
        if (heartbeat.currentMemory() > 0) {
            int newMemory = heartbeat.currentMemory() / (1024 * 1024);
            if (bot->currentMemory != newMemory) {
                bot->currentMemory = newMemory;
                emit botUpdated(bot->name);
            }
        }

        if (bot->debugLogging) {
            LogManager::log(QString("[%1] Heartbeat received").arg(bot->name), LogManager::Debug);
        }
    }
}

void BotManager::handleBaritoneSettingsResponse(int connectionId, const mankool::mcbot::protocol::GetBaritoneSettingsResponse &response)
{
    instance().handleBaritoneSettingsResponseImpl(connectionId, response);
}

void BotManager::handleBaritoneSettingsResponseImpl(int connectionId, const mankool::mcbot::protocol::GetBaritoneSettingsResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    QMap<QString, BaritoneSettingData> settings;
    for (const auto &protoSetting : response.settings()) {
        BaritoneSettingData settingData;
        settingData.name = protoSetting.name();
        settingData.type = protoSetting.type();
        settingData.currentValue = baritoneProtoToVariant(protoSetting.currentValue(), protoSetting.type());
        if (protoSetting.hasDefaultValue()) {
            settingData.defaultValue = baritoneProtoToVariant(protoSetting.defaultValue(), protoSetting.type());
        }
        settingData.description = protoSetting.hasDescription() ? protoSetting.description() : QString();

        settingData.possibleValues = protoSetting.possibleValues();

        if (protoSetting.hasMapMetadata()) {
            const auto &protoMetadata = protoSetting.mapMetadata();
            settingData.mapMetadata.possibleKeys = protoMetadata.possibleKeys();
            settingData.mapMetadata.possibleValues = protoMetadata.possibleListValues();
        }

        settings.insert(settingData.name, settingData);
    }

    {
        QMutexLocker locker(bot->dataMutex.get());
        bot->baritoneSettings = std::move(settings);
    }

    LogManager::log(QString("[%1] Received %2 Baritone settings").arg(bot->name).arg(response.settings().size()), LogManager::Info);

    emit baritoneSettingsReceived(bot->name);
}

void BotManager::handleBaritoneCommandsResponse(int connectionId, const mankool::mcbot::protocol::GetBaritoneCommandsResponse &response)
{
    instance().handleBaritoneCommandsResponseImpl(connectionId, response);
}

void BotManager::handleBaritoneCommandsResponseImpl(int connectionId, const mankool::mcbot::protocol::GetBaritoneCommandsResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    bot->baritoneCommands.clear();
    for (const auto &protoCommand : response.commands()) {
        BaritoneCommandData commandData;
        commandData.name = protoCommand.name();
        commandData.aliases = QStringList();
        for (const auto &alias : protoCommand.aliases()) {
            commandData.aliases.append(alias);
        }
        commandData.shortDesc = protoCommand.shortDesc();
        commandData.longDesc = QStringList();
        for (const auto &line : protoCommand.longDesc()) {
            commandData.longDesc.append(line);
        }

        bot->baritoneCommands.insert(commandData.name, commandData);
    }

    LogManager::log(QString("[%1] Received %2 Baritone commands").arg(bot->name).arg(response.commands().size()), LogManager::Info);

    emit baritoneCommandsReceived(bot->name);
}

void BotManager::handleBaritoneSettingsSetResponse(int connectionId, const mankool::mcbot::protocol::SetBaritoneSettingsResponse &response)
{
    instance().handleBaritoneSettingsSetResponseImpl(connectionId, response);
}

void BotManager::handleBaritoneSettingsSetResponseImpl(int connectionId, const mankool::mcbot::protocol::SetBaritoneSettingsResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    QString output;
    if (response.success()) {
        QStringList changedSettings;
        for (const auto &updatedSetting : response.updatedSettings()) {
            QVariant value = baritoneProtoToVariant(updatedSetting.currentValue(), updatedSetting.type());
            changedSettings.append(QString("%1 = %2").arg(updatedSetting.name(), variantToDisplayString(value)));
        }

        if (!changedSettings.isEmpty()) {
            output = QString("Baritone settings updated: %1").arg(changedSettings.join(", "));
        } else {
            output = QString("Baritone settings updated: %1").arg(response.result());
        }

        QStringList updatedNames;
        {
            QMutexLocker locker(bot->dataMutex.get());
            for (const auto &protoSetting : response.updatedSettings()) {
                auto settingIt = bot->baritoneSettings.find(protoSetting.name());
                if (settingIt == bot->baritoneSettings.end()) continue;

                BaritoneSettingData &settingData = *settingIt;
                settingData.currentValue = baritoneProtoToVariant(protoSetting.currentValue(), protoSetting.type());
                if (protoSetting.hasDefaultValue()) {
                    settingData.defaultValue = baritoneProtoToVariant(protoSetting.defaultValue(), protoSetting.type());
                }
                settingData.type = protoSetting.type();
                if (protoSetting.hasDescription()) {
                    settingData.description = protoSetting.description();
                }
                settingData.possibleValues = protoSetting.possibleValues();
                if (protoSetting.hasMapMetadata()) {
                    const auto &protoMetadata = protoSetting.mapMetadata();
                    settingData.mapMetadata.possibleKeys = protoMetadata.possibleKeys();
                    settingData.mapMetadata.possibleValues = protoMetadata.possibleListValues();
                }
                updatedNames.append(protoSetting.name());
            }
        }
        for (const QString &settingName : std::as_const(updatedNames)) {
            emit baritoneSingleSettingUpdated(bot->name, settingName);
        }
    } else {
        output = QString("Error: %1").arg(response.result());
    }

    LogManager::log(QString("[%1] %2").arg(bot->name, output),
                    response.success() ? LogManager::Info : LogManager::Warning);
}

void BotManager::handleBaritoneCommandResponse(int connectionId, const mankool::mcbot::protocol::ExecuteBaritoneCommandResponse &response)
{
    instance().handleBaritoneCommandResponseImpl(connectionId, response);
}

void BotManager::handleBaritoneCommandResponseImpl(int connectionId, const mankool::mcbot::protocol::ExecuteBaritoneCommandResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // A success says only "Command executed successfully": what the command did comes back as
    // Baritone's own log lines. A failure says why.
    if (response.success()) {
        return;
    }

    QString output = response.result();

    if (bot->consoleWidget) {
        bot->consoleWidget->appendResponse(response.success(), output);
    }

    LogManager::log(QString("[%1] %2").arg(bot->name, output),
                    response.success() ? LogManager::Info : LogManager::Warning);
}

void BotManager::handleBaritoneSettingUpdate(int connectionId, const mankool::mcbot::protocol::BaritoneSettingUpdate &update)
{
    instance().handleBaritoneSettingUpdateImpl(connectionId, update);
}

void BotManager::handleBaritoneSettingUpdateImpl(int connectionId, const mankool::mcbot::protocol::BaritoneSettingUpdate &update)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    bool found = false;
    {
        QMutexLocker locker(bot->dataMutex.get());
        auto settingIt = bot->baritoneSettings.find(update.settingName());
        if (settingIt != bot->baritoneSettings.end()) {
            settingIt->currentValue = baritoneProtoToVariant(update.newValue(), settingIt->type);
            found = true;
        }
    }

    if (found) {
        emit baritoneSingleSettingUpdated(bot->name, update.settingName());
    }
}

void BotManager::handleBaritoneProcessStatus(int connectionId, const mankool::mcbot::protocol::BaritoneProcessStatusUpdate &status)
{
    instance().handleBaritoneProcessStatusImpl(connectionId, status);
}

void BotManager::handleBaritoneProcessStatusImpl(int connectionId, const mankool::mcbot::protocol::BaritoneProcessStatusUpdate &status)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    BaritoneProcessStatus newStatus;
    newStatus.eventType = status.eventType();
    newStatus.isPathing = status.isPathing();
    newStatus.isCalculating = status.hasIsCalculating() && status.isCalculating();

    if (status.hasGoalDescription()) {
        newStatus.goalDescription = status.goalDescription();
    }

    if (status.hasActiveProcess()) {
        const auto &procInfo = status.activeProcess();
        newStatus.activeProcess.processName = procInfo.processName();
        newStatus.activeProcess.displayName = procInfo.displayName();
        newStatus.activeProcess.priority = procInfo.priority();
        newStatus.activeProcess.isActive = procInfo.isActive();
        newStatus.activeProcess.isTemporary = procInfo.isTemporary();
        newStatus.hasActiveProcess = true;
    }

    if (status.hasEstimatedTicksToGoal()) {
        newStatus.estimatedTicksToGoal = status.estimatedTicksToGoal();
        newStatus.hasEstimatedTicks = true;
    }

    if (status.hasTicksRemainingInSegment()) {
        newStatus.ticksRemainingInSegment = status.ticksRemainingInSegment();
        newStatus.hasTicksRemaining = true;
    }

    {
        QMutexLocker locker(bot->dataMutex.get());
        bot->baritoneProcessStatus = newStatus;
    }

    // Fire script event
    if (bot->scriptEngine) {
        QVariantMap statusData;
        statusData["is_pathing"] = newStatus.isPathing;
        statusData["is_calculating"] = newStatus.isCalculating;
        // Carried as the scripting enum so handlers can compare against baritone.PathEventType.
        statusData["event_type"] = QVariant::fromValue(static_cast<PythonAPI::PathEventType>(newStatus.eventType));
        // Redundant for per-bot scripts, essential for the global-scope copy.
        statusData["bot_name"] = bot->name;

        if (!newStatus.goalDescription.isEmpty()) {
            statusData["goal_description"] = newStatus.goalDescription;
        }

        if (newStatus.hasActiveProcess) {
            QVariantMap procInfo;
            procInfo["process_name"] = newStatus.activeProcess.processName;
            procInfo["display_name"] = newStatus.activeProcess.displayName;
            procInfo["priority"] = newStatus.activeProcess.priority;
            procInfo["is_active"] = newStatus.activeProcess.isActive;
            procInfo["is_temporary"] = newStatus.activeProcess.isTemporary;
            statusData["active_process"] = procInfo;
        }

        if (newStatus.hasEstimatedTicks) {
            statusData["estimated_ticks_to_goal"] = newStatus.estimatedTicksToGoal;
        }

        if (newStatus.hasTicksRemaining) {
            statusData["ticks_remaining_in_segment"] = newStatus.ticksRemainingInSegment;
        }

        QVariantList args;
        args << statusData;
        bot->scriptEngine->fireEvent("baritone_status_update", args);
        // Global scripts need AT_GOAL / CALC_FAILED as they happen too.
        ScriptMessageBus::instance().fireEventForScope(
            QStringLiteral("_global"), QStringLiteral("baritone_status_update"), args);
    }

    emit baritoneProcessStatusUpdated(bot->name);
}

void BotManager::handleBaritoneLog(int connectionId, const mankool::mcbot::protocol::BaritoneLogMessage &log)
{
    instance().handleBaritoneLogImpl(connectionId, log);
}

void BotManager::handleBaritoneLogImpl(int connectionId, const mankool::mcbot::protocol::BaritoneLogMessage &log)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    QString kindStr;
    QString label;
    switch (log.kind()) {
        case mankool::mcbot::protocol::BaritoneLogMessage::Kind::CHAT:
            kindStr = "chat";
            label = "[Baritone]";
            break;
        case mankool::mcbot::protocol::BaritoneLogMessage::Kind::TOAST:
            kindStr = "toast";
            label = "[Baritone Toast]";
            break;
        case mankool::mcbot::protocol::BaritoneLogMessage::Kind::NOTIFICATION:
            kindStr = "notification";
            label = "[Baritone Notify]";
            break;
    }

    QString content = log.content();
    if (log.hasTitle() && !log.title().isEmpty()) {
        content = QString("%1: %2").arg(log.title(), content);
    }

    QString output = QString("%1 %2").arg(label, content);

    if (bot->consoleWidget) {
        bot->consoleWidget->appendBaritoneLog(output, log.isError());
    }

    if (bot->scriptEngine) {
        QVariantMap logData;
        logData["content"] = log.content();
        logData["kind"] = kindStr;
        logData["is_error"] = log.isError();
        logData["timestamp"] = static_cast<long long>(log.timestamp());
        // Redundant for per-bot scripts, essential for the global-scope copy.
        logData["bot_name"] = bot->name;

        if (log.hasTitle()) {
            logData["title"] = log.title();
        }

        QVariantList args;
        args << logData;
        bot->scriptEngine->fireEvent("baritone_log", args);
        // Global scripts need Baritone's chat output too - for some processes
        // it is the only completion signal.
        ScriptMessageBus::instance().fireEventForScope(
            QStringLiteral("_global"), QStringLiteral("baritone_log"), args);
    }

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] BaritoneLog received: %2").arg(bot->name, output), LogManager::Debug);
    }
}

void BotManager::handleHotkeyPressed(int connectionId, const mankool::mcbot::protocol::HotkeyPressed &event)
{
    instance().handleHotkeyPressedImpl(connectionId, event);
}

void BotManager::handleHotkeyPressedImpl(int connectionId, const mankool::mcbot::protocol::HotkeyPressed &event)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot || !bot->scriptEngine) return;

    QVariantMap data;
    data["id"] = event.hotkeyId();
    data["key"] = static_cast<int>(event.keyCode());
    data["modifiers"] = static_cast<int>(event.modifiers());
    // Redundant for per-bot scripts, essential for the global-scope copy.
    data["bot_name"] = bot->name;

    QVariantList args;
    args << data;
    bot->scriptEngine->fireEvent("hotkey_pressed", args);
    ScriptMessageBus::instance().fireEventForScope(
        QStringLiteral("_global"), QStringLiteral("hotkey_pressed"), args);

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Hotkey '%2' pressed (key %3, mods %4)")
                        .arg(bot->name, event.hotkeyId())
                        .arg(static_cast<int>(event.keyCode()))
                        .arg(static_cast<int>(event.modifiers())), LogManager::Debug);
    }
}

// Block Registry Handlers

void BotManager::handleQueryRegistry(int connectionId, const mankool::mcbot::protocol::QueryBlockRegistryMessage &query)
{
    instance().handleQueryRegistryImpl(connectionId, query);
}

void BotManager::handleQueryRegistryImpl(int connectionId, const mankool::mcbot::protocol::QueryBlockRegistryMessage &query)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    int dataVersion = query.dataVersion();
    bot->dataVersion = dataVersion;

    LogManager::log(QString("[%1] Query for block registry data version %2")
                   .arg(bot->name).arg(dataVersion), LogManager::Info);

    // Check if we have this registry cached
    bool haveCached = BlockRegistry::cacheExists(dataVersion);

    // If we have it cached, load it for this bot
    if (haveCached) {
        bot->blockRegistry = std::make_shared<BlockRegistry>();
        if (bot->blockRegistry->loadFromCache(dataVersion)) {
            LogManager::log(QString("[%1] Loaded block registry from cache for data version %2")
                           .arg(bot->name).arg(dataVersion), LogManager::Success);
        } else {
            LogManager::log(QString("[%1] Failed to load cached registry for data version %2")
                           .arg(bot->name).arg(dataVersion), LogManager::Warning);
            haveCached = false;  // Failed to load, need it from client
        }
    } else {
        LogManager::log(QString("[%1] Block registry cache not found for data version %2")
                       .arg(bot->name).arg(dataVersion), LogManager::Info);
    }

    mankool::mcbot::protocol::BlockRegistryResponse response;
    response.setStatus(haveCached ? mankool::mcbot::protocol::RegistryStatusGadget::RegistryStatus::HAVE_IT
                                   : mankool::mcbot::protocol::RegistryStatusGadget::RegistryStatus::NEED_IT);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setRegistryResponse(response);
    sendOutboundMessage(connectionId, msg);

    LogManager::log(QString("[%1] Sent block registry response: %2")
                   .arg(bot->name, haveCached ? "HAVE_IT" : "NEED_IT"), LogManager::Info);

    // Try to initialize WorldAutoSaver now that we have dataVersion
    tryInitializeWorldAutoSaver(bot);
}

void BotManager::handleBlockRegistry(int connectionId, const mankool::mcbot::protocol::BlockRegistryMessage &registry)
{
    instance().handleBlockRegistryImpl(connectionId, registry);
}

void BotManager::handleBlockRegistryImpl(int connectionId, const mankool::mcbot::protocol::BlockRegistryMessage &registry)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    int dataVersion = registry.dataVersion();

    LogManager::log(QString("[%1] Receiving block registry for data version %2 (%3 states)")
                   .arg(bot->name).arg(dataVersion).arg(registry.stateMap().size()),
                   LogManager::Info);

    // Create new registry
    bot->blockRegistry = std::make_shared<BlockRegistry>();
    bot->blockRegistry->loadFromCache(dataVersion);  // Initialize with data version

    // Add all block states
    const auto &stateMap = registry.stateMap();
    for (auto it = stateMap.constBegin(); it != stateMap.constEnd(); ++it) {
        bot->blockRegistry->addBlockState(it.key(), it.value());
    }

    // Add face masks
    const auto &faceMasksMap = registry.faceMasks();
    for (auto it = faceMasksMap.begin(); it != faceMasksMap.end(); ++it) {
        bot->blockRegistry->setFaceMask(static_cast<uint32_t>(it.key()), static_cast<uint8_t>(it.value()));
    }

    // Save to cache
    bot->blockRegistry->saveToCache();

    LogManager::log(QString("[%1] Block registry saved to cache")
                   .arg(bot->name), LogManager::Success);

    // Try to initialize WorldAutoSaver now that we have dataVersion
    tryInitializeWorldAutoSaver(bot);
}

// Item Registry Handlers

void BotManager::handleQueryItemRegistry(int connectionId, const mankool::mcbot::protocol::QueryItemRegistryMessage &query)
{
    instance().handleQueryItemRegistryImpl(connectionId, query);
}

void BotManager::handleQueryItemRegistryImpl(int connectionId, const mankool::mcbot::protocol::QueryItemRegistryMessage &query)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    int dataVersion = query.dataVersion();
    bot->dataVersion = dataVersion;

    LogManager::log(QString("[%1] Query for item registry data version %2")
                   .arg(bot->name).arg(dataVersion), LogManager::Info);

    bool haveCached = ItemRegistry::cacheExists(dataVersion);
    if (haveCached) {
        bot->itemRegistry = std::make_shared<ItemRegistry>();
        if (bot->itemRegistry->loadFromCache(dataVersion)) {
            LogManager::log(QString("[%1] Loaded item registry from cache for data version %2")
                           .arg(bot->name).arg(dataVersion), LogManager::Success);
        } else {
            LogManager::log(QString("[%1] Failed to load cached item registry for data version %2")
                           .arg(bot->name).arg(dataVersion), LogManager::Warning);
            haveCached = false;  // Failed to load, need it from client
        }
    } else {
        LogManager::log(QString("[%1] Item registry cache not found for data version %2")
                       .arg(bot->name).arg(dataVersion), LogManager::Info);
    }

    mankool::mcbot::protocol::ItemRegistryResponse response;
    response.setStatus(haveCached ? mankool::mcbot::protocol::RegistryStatusGadget::RegistryStatus::HAVE_IT
                                   : mankool::mcbot::protocol::RegistryStatusGadget::RegistryStatus::NEED_IT);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setItemRegistryResponse(response);
    sendOutboundMessage(connectionId, msg);

    LogManager::log(QString("[%1] Sent item registry response: %2")
                   .arg(bot->name, haveCached ? "HAVE_IT" : "NEED_IT"), LogManager::Info);
}

void BotManager::handleItemRegistry(int connectionId, const mankool::mcbot::protocol::ItemRegistryMessage &registry)
{
    instance().handleItemRegistryImpl(connectionId, registry);
}

void BotManager::handleItemRegistryImpl(int connectionId, const mankool::mcbot::protocol::ItemRegistryMessage &registry)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    int dataVersion = registry.dataVersion();

    LogManager::log(QString("[%1] Receiving item registry for data version %2 (%3 items)")
                   .arg(bot->name).arg(dataVersion).arg(registry.entries().size()),
                   LogManager::Info);

    bot->itemRegistry = std::make_shared<ItemRegistry>();
    bot->itemRegistry->setDataVersion(dataVersion);

    for (const auto &entry : registry.entries()) {
        bot->itemRegistry->addItem(entry.itemId(), entry.maxStackSize(), entry.maxDamage(), entry.displayName());
    }

    bot->itemRegistry->saveToCache();

    LogManager::log(QString("[%1] Item registry saved to cache")
                   .arg(bot->name), LogManager::Success);
}

void BotManager::requestBaritoneSettings(const QString &botName)
{
    instance().requestBaritoneSettingsImpl(botName);
}

void BotManager::requestBaritoneSettingsImpl(const QString &botName)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot request Baritone settings: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot request Baritone settings: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setGetBaritoneSettings(mankool::mcbot::protocol::GetBaritoneSettingsRequest{});
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::requestBaritoneCommands(const QString &botName)
{
    instance().requestBaritoneCommandsImpl(botName);
}

void BotManager::requestBaritoneCommandsImpl(const QString &botName)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot request Baritone commands: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot request Baritone commands: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setGetBaritoneCommands(mankool::mcbot::protocol::GetBaritoneCommandsRequest{});
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::sendBaritoneCommand(const QString &botName, const QString &commandText)
{
    instance().sendBaritoneCommandImpl(botName, commandText);
}

void BotManager::sendBaritoneCommandImpl(const QString &botName, const QString &commandText)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot send Baritone command: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot send Baritone command: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::ExecuteBaritoneCommand execCmd;
    execCmd.setCommand(commandText);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setExecuteBaritoneCommand(execCmd);
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::sendBaritoneSettingChange(const QString &botName, const QString &settingName, const QVariant &value)
{
    instance().sendBaritoneSettingChangeImpl(botName, settingName, value);
}

void BotManager::sendBaritoneSettingChangeImpl(const QString &botName, const QString &settingName, const QVariant &value)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot change Baritone setting: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot change Baritone setting: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    // Scripts call this from their thread while replies rebuild the map on the main one.
    QMutexLocker locker(bot->dataMutex.get());
    auto settingIt = bot->baritoneSettings.constFind(settingName);
    if (settingIt == bot->baritoneSettings.constEnd()) {
        locker.unlock();
        LogManager::log(QString("Unknown Baritone setting '%1' for bot '%2'").arg(settingName, botName), LogManager::Warning);
        return;
    }

    BaritoneSettingType type = settingIt->type;
    locker.unlock();

    mankool::mcbot::protocol::SetBaritoneSettingsCommand setCmd;
    QHash<QString, mankool::mcbot::protocol::BaritoneSettingValue> settings;
    settings.insert(settingName, variantToBaritoneProto(value, type));
    setCmd.setSettings(settings);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSetBaritoneSettings(setCmd);
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::sendMeteorSettingChange(const QString &botName, const QString &moduleName, const QString &settingPath, const QVariant &value)
{
    instance().sendMeteorSettingChangeImpl(botName, moduleName, settingPath, value);
}

void BotManager::sendMeteorSettingChangeImpl(const QString &botName, const QString &moduleName, const QString &settingPath, const QVariant &value)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot change Meteor setting: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot change Meteor setting: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    // Scripts call this from their thread while replies rebuild the map on the main one.
    QMutexLocker locker(bot->dataMutex.get());
    auto moduleIt = bot->meteorModules.constFind(moduleName);
    if (moduleIt == bot->meteorModules.constEnd()) {
        locker.unlock();
        LogManager::log(QString("Unknown Meteor module '%1' for bot '%2'").arg(moduleName, botName), LogManager::Warning);
        return;
    }

    auto settingIt = moduleIt->settings.constFind(settingPath);
    if (settingIt == moduleIt->settings.constEnd()) {
        locker.unlock();
        LogManager::log(QString("Unknown setting '%1' in module '%2' for bot '%3'").arg(settingPath, moduleName, botName), LogManager::Warning);
        return;
    }

    SettingType type = settingIt->type;
    locker.unlock();

    mankool::mcbot::protocol::SetModuleConfigCommand setModuleCmd;
    setModuleCmd.setModuleName(moduleName);

    QHash<QString, mankool::mcbot::protocol::MeteorSettingValue> settings;
    settings.insert(settingPath, variantToMeteorProto(value, type));
    setModuleCmd.setSettings(settings);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSetModuleConfig(setModuleCmd);
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::sendMeteorFriendChange(const QString &botName, const QStringList &add, const QStringList &remove)
{
    instance().sendMeteorFriendChangeImpl(botName, add, remove);
}

void BotManager::sendMeteorFriendChangeImpl(const QString &botName, const QStringList &add, const QStringList &remove)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot change Meteor friends: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot change Meteor friends: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::ModifyFriendsCommand modifyCmd;
    modifyCmd.setAdd(add);
    modifyCmd.setRemove(remove);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setModifyFriends(modifyCmd);
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::setMeteorModuleEnabled(const QString &botName, const QString &moduleName, bool enabled)
{
    BotInstance *bot = instance().getBotByNameImpl(botName);
    if (!bot) return;
    if (bot->connectionId <= 0) return;

    mankool::mcbot::protocol::SetModuleConfigCommand setModuleCmd;
    setModuleCmd.setModuleName(moduleName);
    setModuleCmd.setEnabled(enabled);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSetModuleConfig(setModuleCmd);
    instance().sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::setHotkeys(const QString &botName, const QList<mankool::mcbot::protocol::HotkeyWatch> &hotkeys)
{
    BotInstance *bot = instance().getBotByNameImpl(botName);
    if (!bot) return;

    {
        QMutexLocker locker(bot->dataMutex.get());
        bot->hotkeys = hotkeys;
    }
    sendHotkeys(botName);
}

QList<mankool::mcbot::protocol::HotkeyWatch> BotManager::getHotkeys(const QString &botName)
{
    BotInstance *bot = instance().getBotByNameImpl(botName);
    if (!bot) return {};

    QMutexLocker locker(bot->dataMutex.get());
    return bot->hotkeys;
}

void BotManager::sendHotkeys(const QString &botName)
{
    BotInstance *bot = instance().getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0) return;

    mankool::mcbot::protocol::SetHotkeysCommand cmd;
    {
        QMutexLocker locker(bot->dataMutex.get());
        cmd.setHotkeys(bot->hotkeys);
    }

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSetHotkeys(cmd);
    instance().sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::sendProxyConfig(const QString &botName)
{
    BotInstance *bot = instance().getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0) return;

    mankool::mcbot::protocol::ProxyConfig pc;
    pc.setEnabled(bot->proxySettings.enabled);
    pc.setHost(bot->proxySettings.host);
    pc.setPort(bot->proxySettings.port);
    pc.setUsername(bot->proxySettings.username);
    pc.setPassword(bot->proxySettings.password);
    pc.setSocksVersion(bot->proxySettings.type == "SOCKS4"
        ? mankool::mcbot::protocol::SocksVersionGadget::SocksVersion::SOCKS_VERSION_4
        : mankool::mcbot::protocol::SocksVersionGadget::SocksVersion::SOCKS_VERSION_5);

    mankool::mcbot::protocol::SetProxyConfigCommand proxyCmd;
    proxyCmd.setConfig(pc);

    mankool::mcbot::protocol::ManagerToClientMessage proxyMsg;
    proxyMsg.setSetProxyConfig(proxyCmd);
    instance().sendOutboundMessage(bot->connectionId, proxyMsg, true);
}


// ============================================================================
// World Data Handlers
// ============================================================================

void BotManager::markWorldDirty(BotInstance *bot, WorldChange kind, const QVector<SectionKey> &sections)
{
    if (sections.isEmpty()) {
        return;
    }

    // Block entity NBT is excluded from the section encoding, so it never invalidates a digest.
    if (kind == WorldChange::Blocks || kind == WorldChange::ChunkLoad) {
        bot->sectionDirty->markAll(sections);
    }

    // A block change alone leaves the extras as they were: where it adds or removes a block
    // entity, the handler reports that as a BlockEntity change of its own.
    if (kind != WorldChange::Blocks) {
        QVector<SectionKey> columns;
        QSet<SectionColumnKey> seen;
        for (const SectionKey &key : sections) {
            if (!seen.contains({key.chunkX, key.chunkZ})) {
                seen.insert({key.chunkX, key.chunkZ});
                columns.append({key.chunkX, key.chunkZ, 0});
            }
        }
        bot->extrasDirty->markAll(columns);
    }

    // A chunk load hands the saver the full column directly (saveChunkAsync), so routing it
    // through the deferred dirty set as well would only save the same data twice.
    if (kind != WorldChange::ChunkLoad && kind != WorldChange::Contents && bot->saveWorldToDisk
        && bot->worldAutoSaver) {
        for (const SectionKey &key : sections) {
            bot->worldAutoSaver->markBlockChunkDirty(key.chunkX, key.chunkZ, bot->dimension);
        }
    }
}

void BotManager::unloadColumn(BotInstance *bot, qint32 chunkX, qint32 chunkZ)
{
    // The saver's dirty entry is only a coordinate; it reads the blocks back out of worldData at
    // flush time. Anything still pending has to be written while the column is here, otherwise the
    // flush finds no chunk and drops the edits silently.
    if (bot->saveWorldToDisk && bot->worldAutoSaver) {
        bot->worldAutoSaver->flushBlockChunk(chunkX, chunkZ, bot->dimension);
    }

    // The tracker drop happens under the same write lock as the unload, so a poll (which reads
    // the tracker under the read lock) never sees the tracker and the world disagree about
    // whether the column is there.
    QWriteLocker locker(bot->worldDataLock.get());
    const ChunkData *chunk = bot->worldData.getChunk(chunkX, chunkZ);
    const QByteArray dimension = chunk ? chunk->dimension.toUtf8() : QByteArray();
    if (chunk) {
        const qint64 now = RetainedSections::nowMs();
        for (const auto &[sectionY, seq] : bot->sectionDirty->marked(chunkX, chunkZ)) {
            auto it = chunk->sections.constFind(sectionY);
            if (it != chunk->sections.constEnd()) {
                bot->retainedSections->retain({chunkX, chunkZ, sectionY}, seq, dimension, *it, now);
            }
        }
    }
    ColumnExtrasObservation::retainOnUnload(*bot->extrasDirty, bot->worldData, *bot->retainedExtras, chunkX, chunkZ,
                                            RetainedSections::nowMs());
    bot->sectionDirty->dropColumn(chunkX, chunkZ, dimension);
    bot->extrasDirty->dropColumn(chunkX, chunkZ, dimension);
    bot->worldData.unloadChunk(chunkX, chunkZ);
}

void BotManager::handleChunkData(int connectionId, const mankool::mcbot::protocol::ChunkDataMessage &chunkData)
{
    instance().handleChunkDataImpl(connectionId, chunkData);
}

void BotManager::handleChunkDataImpl(int connectionId, const mankool::mcbot::protocol::ChunkDataMessage &chunkData)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // Check if we have the block registry
    if (!bot->blockRegistry || !bot->blockRegistry->isLoaded()) {
        LogManager::log(QString("[%1] Received chunk data but block registry not loaded yet!")
                       .arg(bot->name), LogManager::Warning);
        return;
    }

    // Convert protobuf message to ChunkData
    ChunkData chunk;
    chunk.chunkX = chunkData.chunkX();
    chunk.chunkZ = chunkData.chunkZ();
    chunk.dimension = chunkData.dimension();
    chunk.minY = chunkData.minY();
    // The mod sends getMaxY(), the highest block y (inclusive since 1.21.2); ChunkData's maxY is one past it
    chunk.maxY = chunkData.maxY() + 1;

    // Convert sections
    for (const auto &sectionProto : chunkData.sections()) {
        ChunkSection section;
        section.sectionY = sectionProto.sectionY();
        section.uniform = sectionProto.uniform();

        // Convert palette from IDs to strings using block registry
        for (uint32_t stateId : sectionProto.palette()) {
            auto blockState = bot->blockRegistry->getBlockState(stateId);
            if (!blockState) {
                LogManager::log(QString("[%1] Unknown block state ID %2 in chunk palette, defaulting to air")
                               .arg(bot->name).arg(stateId), LogManager::Warning);
                section.palette.append("minecraft:air");
            } else {
                section.palette.append(*blockState);
            }
        }

        // Indices, biomes and light are the message's own lists, shared rather than copied
        // element by element (only if not uniform)
        if (!section.uniform) {
            section.blockIndices = sectionProto.blockIndices();
        }

        section.biomeUniform = sectionProto.biomeUniform();
        section.biomePalette = sectionProto.biomePalette();
        if (!section.biomeUniform) {
            section.biomeIndices = sectionProto.biomeIndices();
        }

        section.blockLight = sectionProto.blockLight();
        section.skyLight = sectionProto.skyLight();

        chunk.sections[section.sectionY] = std::move(section);
    }

    // Load chunk into world data (with write lock), also parse and store block entities
    QVector<BlockEntityData> chunkBlockEntities;
    {
        QWriteLocker locker(bot->worldDataLock.get());
        bot->worldData.loadChunk(chunk);

        // Snapshot existing block entities for this chunk before modifying worldData:
        // used to preserve item data for containers opened earlier this session,
        // and to detect broken blocks (zombie cleanup).
        auto existingBEs = bot->worldData.getBlockEntitiesInChunk(chunk.chunkX, chunk.chunkZ, chunk.dimension);
        QHash<BlockEntityPos, BlockEntityData> existingMap;
        for (const auto& e : std::as_const(existingBEs)) {
            existingMap[{e.dimension, e.x, e.y, e.z}] = e;
        }

        // Parse all block entity NBT from chunk and update worldData.
        QSet<BlockEntityPos> rawNbtPositions;
        for (const QByteArray& beBytes : chunkData.blockEntityNbt()) {
            if (beBytes.isEmpty()) continue;
            try {
                std::istringstream ss(std::string(beBytes.constData(), beBytes.size()), std::ios::binary);
                nbt::io::stream_reader reader(ss);
                auto tagPtr = reader.read_payload(nbt::tag_type::Compound);
                auto& compound = static_cast<nbt::tag_compound&>(*tagPtr);

                BlockEntityData be;
                be.x = compound.has_key("x") ? static_cast<nbt::tag_int&>(compound.at("x").get()).get() : 0;
                be.y = compound.has_key("y") ? static_cast<nbt::tag_int&>(compound.at("y").get()).get() : 0;
                be.z = compound.has_key("z") ? static_cast<nbt::tag_int&>(compound.at("z").get()).get() : 0;
                if (compound.has_key("id")) {
                    be.type = QString::fromStdString(static_cast<nbt::tag_string&>(compound.at("id").get()).get());
                }
                be.dimension = chunkData.dimension();

                BlockEntityPos posKey{be.dimension, be.x, be.y, be.z};
                rawNbtPositions.insert(posKey);

                // If we already have items for this block entity (container opened earlier this
                // session), preserve them. The server never sends container contents in chunk data.
                // Serialization patches them into this fresh rawNbt; with none known,
                // processChunk checks disk.
                auto existingIt = existingMap.find(posKey);
                if (existingIt != existingMap.end() && (existingIt->contentsSeen || !existingIt->items.isEmpty())) {
                    be.items = existingIt->items;
                    be.contentsSeen = existingIt->contentsSeen;
                }
                be.rawNbt = beBytes;

                bot->worldData.updateBlockEntity(be);
            } catch (...) {}
        }

        // Zombie cleanup: remove worldData entries for this chunk that the server no longer
        // reports (the block was broken since the last chunk load).
        for (const auto &existing : std::as_const(existingBEs)) {
            if (!rawNbtPositions.contains({existing.dimension, existing.x, existing.y, existing.z})) {
                bot->worldData.removeBlockEntity(existing.x, existing.y, existing.z, existing.dimension);
            }
        }

        // Collect block entities for this chunk to pass to the saver
        if (bot->saveWorldToDisk) {
            chunkBlockEntities = bot->worldData.getBlockEntitiesInChunk(chunk.chunkX, chunk.chunkZ, chunk.dimension);
        }
    }

    // Every section of a (re)loaded chunk counts as changed; the consumer's
    // hash cache is what keeps an unchanged reload from re-uploading.
    {
        QVector<SectionKey> keys;
        keys.reserve(chunk.sections.size());
        for (auto it = chunk.sections.cbegin(); it != chunk.sections.cend(); ++it) {
            keys.append({chunk.chunkX, chunk.chunkZ, it.key()});
        }
        markWorldDirty(bot, WorldChange::ChunkLoad, keys);
    }

    // Save the chunk to disk or queue it if the saver isn't ready (only if saving is enabled)
    if (bot->saveWorldToDisk) {
        if (bot->worldAutoSaver) {
            bot->worldAutoSaver->saveChunkAsync(chunk, chunkBlockEntities);
        } else {
            bot->earlyChunkQueue.append(chunk);
        }
    }

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Loaded chunk (%2, %3) with %4 sections")
                       .arg(bot->name)
                       .arg(chunk.chunkX)
                       .arg(chunk.chunkZ)
                       .arg(chunk.sections.size()),
                       LogManager::Debug);
    }

    // Fire script event
    if (bot->scriptEngine) {
        QVariantList args;
        args << chunk.chunkX << chunk.chunkZ << chunk.dimension;
        bot->scriptEngine->fireEvent("chunk_loaded", args);
    }
}

static bool isAirState(const QString &blockState)
{
    return blockState == QLatin1String("minecraft:air")
        || blockState == QLatin1String("minecraft:cave_air")
        || blockState == QLatin1String("minecraft:void_air");
}

static QStringView blockName(const QString &blockState)
{
    const qsizetype bracket = blockState.indexOf(QLatin1Char('['));
    return bracket >= 0 ? QStringView(blockState).left(bracket) : QStringView(blockState);
}

// Under the world write lock, after setBlock: a block entity outlives a change of state (a
// chest becoming a double chest, a furnace lighting) but not a change of block. Air removes
// it; so does another block, which the client follows with a block entity update of its own
// if the new block has one. True when one was removed.
static bool dropReplacedBlockEntity(BotInstance *bot, int x, int y, int z, const std::optional<QString> &before,
                                    const QString &after)
{
    const bool gone = isAirState(after) || (before && blockName(*before) != blockName(after));
    if (!gone || !bot->worldData.getBlockEntity(x, y, z, bot->dimension)) {
        return false;
    }
    bot->worldData.removeBlockEntity(x, y, z, bot->dimension);
    return true;
}

void BotManager::handleBlockUpdate(int connectionId, const mankool::mcbot::protocol::BlockUpdateMessage &blockUpdate)
{
    instance().handleBlockUpdateImpl(connectionId, blockUpdate);
}

void BotManager::handleBlockUpdateImpl(int connectionId, const mankool::mcbot::protocol::BlockUpdateMessage &blockUpdate)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // Check if we have the block registry
    if (!bot->blockRegistry || !bot->blockRegistry->isLoaded()) {
        // Silently ignore - registry not ready yet
        // TODO: Queue updates?
        return;
    }

    int x = blockUpdate.position().x();
    int y = blockUpdate.position().y();
    int z = blockUpdate.position().z();
    uint32_t stateId = blockUpdate.stateId();
    bool blockEntityGone = false;
    auto blockState = bot->blockRegistry->getBlockState(stateId);

    QString blockStr = blockState.value_or("minecraft:air");
    if (!blockState) {
        LogManager::log(QString("[%1] Unknown block state ID %2 in block update, defaulting to air")
                       .arg(bot->name).arg(stateId), LogManager::Warning);
    }

    bool chunkLoaded = false;
    {
        QWriteLocker locker(bot->worldDataLock.get());
        // Without a loaded column there is nothing to update: setBlock would invent a chunk that
        // is one real block over 4095 air, which then reads back as terrain and, if saving is on,
        // overwrites the real chunk on disk.
        chunkLoaded = bot->worldData.isChunkLoaded(x >> 4, z >> 4);
        if (chunkLoaded) {
            const std::optional<QString> before = bot->worldData.getBlock(x, y, z);
            bot->worldData.setBlock(x, y, z, blockStr);
            blockEntityGone = dropReplacedBlockEntity(bot, x, y, z, before, blockStr);
        }
    }

    if (!chunkLoaded) {
        if (bot->debugLogging) {
            LogManager::log(QString("[%1] Ignoring block update at (%2, %3, %4): chunk not loaded")
                           .arg(bot->name).arg(x).arg(y).arg(z), LogManager::Debug);
        }
        return;
    }

    markWorldDirty(bot, WorldChange::Blocks, {{x >> 4, z >> 4, y >> 4}});
    if (blockEntityGone) {
        markWorldDirty(bot, WorldChange::BlockEntity, {{x >> 4, z >> 4, y >> 4}});
    }

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Block update at (%2, %3, %4): %5")
                       .arg(bot->name)
                       .arg(x).arg(y).arg(z)
                       .arg(blockStr),
                       LogManager::Debug);
    }

    // Fire script event
    if (bot->scriptEngine) {
        QVariantList args;
        args << x << y << z << blockStr;
        bot->scriptEngine->fireEvent("block_update", args);
    }
}

void BotManager::handleBlockEntityUpdate(int connectionId, const mankool::mcbot::protocol::BlockEntityUpdateMessage &update)
{
    instance().handleBlockEntityUpdateImpl(connectionId, update);
}

void BotManager::handleBlockEntityUpdateImpl(int connectionId, const mankool::mcbot::protocol::BlockEntityUpdateMessage &update)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    const QByteArray beBytes = update.nbt();
    if (beBytes.isEmpty()) return;

    BlockEntityData be;
    be.x = update.position().x();
    be.y = update.position().y();
    be.z = update.position().z();
    be.dimension = update.dimension().isEmpty() ? bot->dimension : update.dimension();
    be.rawNbt = beBytes;

    try {
        std::istringstream ss(std::string(beBytes.constData(), beBytes.size()), std::ios::binary);
        nbt::io::stream_reader reader(ss);
        auto tagPtr = reader.read_payload(nbt::tag_type::Compound);
        auto& compound = static_cast<nbt::tag_compound&>(*tagPtr);
        if (compound.has_key("id")) {
            be.type = QString::fromStdString(static_cast<nbt::tag_string&>(compound.at("id").get()).get());
        }
    } catch (...) {
        return;  // unreadable payload: keep whatever is stored rather than replacing it with nothing
    }

    {
        QWriteLocker locker(bot->worldDataLock.get());
        // Items known from a container open stay: they come from the container packet and are
        // fresher than anything in this snapshot.
        auto existing = bot->worldData.getBlockEntity(be.x, be.y, be.z, be.dimension);
        if (existing.has_value() && (existing->contentsSeen || !existing->items.isEmpty())) {
            be.items = existing->items;
            be.contentsSeen = existing->contentsSeen;
        }
        bot->worldData.updateBlockEntity(be);
    }

    markWorldDirty(bot, WorldChange::BlockEntity, {{be.x >> 4, be.z >> 4, be.y >> 4}});

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Block entity update at (%2, %3, %4): %5")
                       .arg(bot->name)
                       .arg(be.x).arg(be.y).arg(be.z)
                       .arg(be.type.isEmpty() ? QStringLiteral("?") : be.type),
                       LogManager::Debug);
    }
}

void BotManager::handleMultiBlockUpdate(int connectionId, const mankool::mcbot::protocol::MultiBlockUpdateMessage &multiBlockUpdate)
{
    instance().handleMultiBlockUpdateImpl(connectionId, multiBlockUpdate);
}

void BotManager::handleMultiBlockUpdateImpl(int connectionId, const mankool::mcbot::protocol::MultiBlockUpdateMessage &multiBlockUpdate)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // Check if we have the block registry
    if (!bot->blockRegistry || !bot->blockRegistry->isLoaded()) {
        // Silently ignore - registry not ready yet
        // TODO: Queue updates?
        return;
    }

    int updateCount = qMin(multiBlockUpdate.positions().size(), multiBlockUpdate.stateIds().size());

    QVector<SectionKey> changed;
    changed.reserve(updateCount);
    QVector<SectionKey> blockEntitiesGone;
    {
        QWriteLocker locker(bot->worldDataLock.get());
        for (int i = 0; i < updateCount; ++i) {
            const auto &pos = multiBlockUpdate.positions()[i];
            // See handleBlockUpdateImpl: an update outside a loaded column would fabricate terrain.
            if (!bot->worldData.isChunkLoaded(pos.x() >> 4, pos.z() >> 4)) {
                continue;
            }
            uint32_t stateId = multiBlockUpdate.stateIds()[i];
            auto blockState = bot->blockRegistry->getBlockState(stateId);

            if (!blockState) {
                LogManager::log(QString("[%1] Unknown block state ID %2 in multi-block update, defaulting to air")
                               .arg(bot->name).arg(stateId), LogManager::Warning);
            }
            const QString blockStr = blockState.value_or(QStringLiteral("minecraft:air"));
            const std::optional<QString> before = bot->worldData.getBlock(pos.x(), pos.y(), pos.z());
            bot->worldData.setBlock(pos.x(), pos.y(), pos.z(), blockStr);
            if (dropReplacedBlockEntity(bot, pos.x(), pos.y(), pos.z(), before, blockStr)) {
                blockEntitiesGone.append({pos.x() >> 4, pos.z() >> 4, pos.y() >> 4});
            }
            changed.append({pos.x() >> 4, pos.z() >> 4, pos.y() >> 4});
        }
    }

    markWorldDirty(bot, WorldChange::Blocks, changed);
    markWorldDirty(bot, WorldChange::BlockEntity, blockEntitiesGone);

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Multi-block update: %2 blocks")
                       .arg(bot->name)
                       .arg(updateCount),
                       LogManager::Debug);
    }

    // Fire script event
    if (bot->scriptEngine) {
        QVariantList args;
        args << updateCount;
        bot->scriptEngine->fireEvent("multi_block_update", args);
    }
}

void BotManager::handleChunkUnload(int connectionId, const mankool::mcbot::protocol::ChunkUnloadMessage &chunkUnload)
{
    instance().handleChunkUnloadImpl(connectionId, chunkUnload);
}

void BotManager::handleChunkUnloadImpl(int connectionId, const mankool::mcbot::protocol::ChunkUnloadMessage &chunkUnload)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    int chunkX = chunkUnload.chunkX();
    int chunkZ = chunkUnload.chunkZ();

    unloadColumn(bot, chunkX, chunkZ);

    if (bot->debugLogging) {
        LogManager::log(QString("[%1] Unloaded chunk (%2, %3)")
                       .arg(bot->name)
                       .arg(chunkX)
                       .arg(chunkZ),
                       LogManager::Debug);
    }

    // Fire script event
    if (bot->scriptEngine) {
        QVariantList args;
        args << chunkX << chunkZ;
        bot->scriptEngine->fireEvent("chunk_unloaded", args);
    }
}

void BotManager::handleContainerUpdate(int connectionId, const mankool::mcbot::protocol::ContainerUpdate &containerUpdate)
{
    instance().handleContainerUpdateImpl(connectionId, containerUpdate);
}

void BotManager::handleContainerUpdateImpl(int connectionId, const mankool::mcbot::protocol::ContainerUpdate &containerUpdate)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    using CT = mankool::mcbot::protocol::ContainerUpdate::ContainerType;

    bool isOpen = containerUpdate.isOpen();
    int containerId = containerUpdate.containerId();
    // Before its contents land a container reads empty: never record that as what it holds.
    const bool contentsIn = !containerUpdate.hasContentsLoaded() || containerUpdate.contentsLoaded();

    // Update container state
    {
        QMutexLocker locker(bot->dataMutex.get());
        if (isOpen) {
            bot->containerState.isOpen = true;
            bot->containerState.containerId = containerId;
            bot->containerState.containerType = containerUpdate.type();
            if (containerUpdate.hasPosition()) {
                bot->containerState.position = containerUpdate.position();
            } else {
                bot->containerState.position.reset();
            }

            bot->containerState.items.clear();
            for (const auto &item : containerUpdate.items()) {
                bot->containerState.items.append(item);
            }
            if (containerUpdate.hasContentsLoaded()) {
                bot->containerState.contentsLoaded = containerUpdate.contentsLoaded();
            } else {
                bot->containerState.contentsLoaded.reset();
            }
            if (containerUpdate.hasContainerSize()) {
                bot->containerState.containerSize = static_cast<int>(containerUpdate.containerSize());
            } else {
                bot->containerState.containerSize.reset();
            }
        } else {
            bot->containerState.clear();
        }
    }

    // An open container's contents: into its block entity in world data, where
    // world.changed_extras reads them, and to disk when the world is being saved. The ender
    // chest is the bot's own, so it only goes to disk.
    const bool savingWorld = bot->saveWorldToDisk && bot->worldAutoSaver;
    if (isOpen && contentsIn) {
        CT type = containerUpdate.type();

        // Handle ender chest separately (stored in player data)
        if (savingWorld && type == CT::ENDER_CHEST && bot->worldSaveSettings.savePlayerData) {
            QVector<mankool::mcbot::protocol::ItemStack> items;
            for (const auto& item : containerUpdate.items()) {
                if (item.slot() < 27) {
                    items.append(item);
                }
            }
            bot->enderChestItems = items;
            bot->enderChestLoaded = true;
            // handlePlayerStateImpl (fires every tick) will pick these up in the next setPlayerData call
        }

        // Handle block entities (containers with a world position)
        if (containerUpdate.hasPosition()) {
            const bool saveToDisk = savingWorld && bot->worldSaveSettings.saveBlockEntities;
            // Map container type to block entity id and slot count
            struct ContainerInfo { QString id; int maxSlots; };
            static const QHash<int, ContainerInfo> containerMap = {
                {static_cast<int>(CT::CHEST),        {"minecraft:chest",        27}},
                {static_cast<int>(CT::SHULKER_BOX),  {"minecraft:shulker_box",  27}},
                {static_cast<int>(CT::FURNACE),       {"minecraft:furnace",       3}},
                {static_cast<int>(CT::BLAST_FURNACE), {"minecraft:blast_furnace", 3}},
                {static_cast<int>(CT::SMOKER),        {"minecraft:smoker",        3}},
                {static_cast<int>(CT::HOPPER),        {"minecraft:hopper",        5}},
                {static_cast<int>(CT::DISPENSER),     {"minecraft:dispenser",     9}},
                {static_cast<int>(CT::DROPPER),       {"minecraft:dropper",       9}},
                {static_cast<int>(CT::BREWING_STAND), {"minecraft:brewing_stand", 5}},
                {static_cast<int>(CT::BEACON),        {"minecraft:beacon",        1}},
            };

            // Helper: update a block entity and re-save its chunk. The items are everything in it:
            // the client sends every non-empty stack, so none means empty.
            auto saveBlockEntity = [&](BlockEntityData be) {
                be.contentsSeen = true;
                int chunkX = be.x >> 4;
                int chunkZ = be.z >> 4;
                {
                    QWriteLocker locker(bot->worldDataLock.get());
                    bot->worldData.updateBlockEntity(be);
                }
                if (saveToDisk) {
                    QReadLocker locker(bot->worldDataLock.get());
                    const ChunkData* chunk = bot->worldData.getChunk(chunkX, chunkZ);
                    if (chunk) {
                        auto bes = bot->worldData.getBlockEntitiesInChunk(chunkX, chunkZ, be.dimension);
                        bot->worldAutoSaver->saveChunkAsync(*chunk, bes);
                    }
                }
                markWorldDirty(bot, WorldChange::Contents, {{chunkX, chunkZ, be.y >> 4}});
            };

            auto it = containerMap.find(static_cast<int>(type));
            if (it != containerMap.end()) {
                int posX = containerUpdate.position().x();
                int posY = containerUpdate.position().y();
                int posZ = containerUpdate.position().z();

                // For chests: check block state to detect double chests and handle both halves
                if (type == CT::CHEST) {
                    std::optional<QString> blockState;
                    {
                        QReadLocker locker(bot->worldDataLock.get());
                        blockState = bot->worldData.getBlock(posX, posY, posZ);
                    }

                    // Extract block name from state string (e.g. "minecraft:barrel" from
                    // "minecraft:barrel[facing=up,open=false]")
                    QString blockName = "minecraft:chest";
                    if (blockState) {
                        int bracket = blockState->indexOf('[');
                        blockName = bracket >= 0 ? blockState->left(bracket) : *blockState;
                    }

                    bool clickedIsRight = blockState && blockState->contains("type=right");
                    bool clickedIsLeft  = blockState && blockState->contains("type=left");

                    if (clickedIsRight || clickedIsLeft) {
                        // Double chest. Slot assignment:
                        //   Container slots 0-26  -> RIGHT chest block entity (slots 0-26 in its NBT)
                        //   Container slots 27-53 -> LEFT  chest block entity (remapped to slots 0-26)
                        // Connected position: RIGHT -> counterClockWise(facing), LEFT -> clockWise(facing)
                        int dx = 0, dz = 0;
                        if (clickedIsRight) {
                            // counterClockWise: N->W, S->E, E->N, W->S
                            if      (blockState->contains("facing=north")) dx = -1;
                            else if (blockState->contains("facing=south")) dx = +1;
                            else if (blockState->contains("facing=east"))  dz = -1;
                            else                                            dz = +1; // west
                        } else {
                            // clockWise: N->E, S->W, E->S, W->N
                            if      (blockState->contains("facing=north")) dx = +1;
                            else if (blockState->contains("facing=south")) dx = -1;
                            else if (blockState->contains("facing=east"))  dz = +1;
                            else                                            dz = -1; // west
                        }

                        int connX = posX + dx;
                        int connZ = posZ + dz;

                        // Determine which position is RIGHT and which is LEFT
                        int rightX = clickedIsRight ? posX : connX;
                        int rightZ = clickedIsRight ? posZ : connZ;
                        int leftX  = clickedIsRight ? connX : posX;
                        int leftZ  = clickedIsRight ? connZ : posZ;

                        BlockEntityData beRight, beLeft;
                        beRight.x = rightX; beRight.y = posY; beRight.z = rightZ;
                        beRight.dimension = bot->dimension; beRight.type = blockName;
                        beLeft.x = leftX;   beLeft.y = posY;  beLeft.z = leftZ;
                        beLeft.dimension = bot->dimension;  beLeft.type = blockName;

                        for (const auto& item : containerUpdate.items()) {
                            int slot = item.slot();
                            if (slot >= 0 && slot < 27) {
                                beRight.items.append(item);
                            } else if (slot >= 27 && slot < 54) {
                                mankool::mcbot::protocol::ItemStack remapped = item;
                                remapped.setSlot(slot - 27);
                                beLeft.items.append(remapped);
                            }
                        }

                        saveBlockEntity(beRight);
                        saveBlockEntity(beLeft);

                    } else {
                        // Single chest / barrel / trapped chest / etc.
                        BlockEntityData be;
                        be.x = posX; be.y = posY; be.z = posZ;
                        be.dimension = bot->dimension; be.type = blockName;
                        for (const auto& item : containerUpdate.items()) {
                            if (item.slot() < 27) be.items.append(item);
                        }
                        saveBlockEntity(be);
                    }
                } else {
                    // Non-chest containers: straightforward single block entity
                    BlockEntityData be;
                    be.x = posX; be.y = posY; be.z = posZ;
                    be.dimension = bot->dimension;
                    be.type = it->id;

                    for (const auto& item : containerUpdate.items()) {
                        if (item.slot() < it->maxSlots) {
                            be.items.append(item);
                        }
                    }

                    saveBlockEntity(be);
                }
            }
        }
    }

    if (bot->debugLogging) {
        if (isOpen) {
            LogManager::log(QString("[%1] Container update: ID=%2, Type=%3, Items=%4")
                           .arg(bot->name)
                           .arg(containerId)
                           .arg(static_cast<int>(containerUpdate.type()))
                           .arg(containerUpdate.items().size()),
                           LogManager::Debug);
        } else {
            LogManager::log(QString("[%1] Container closed: ID=%2")
                           .arg(bot->name)
                           .arg(containerId),
                           LogManager::Debug);
        }
    }

    // Fire script events
    if (bot->scriptEngine) {
        if (isOpen) {
            // Build item list
            QVariantList itemsList;
            for (const auto &item : containerUpdate.items()) {
                QVariantMap itemMap;
                itemMap["slot"] = static_cast<int>(item.slot());
                itemMap["item_id"] = item.itemId();
                itemMap["count"] = static_cast<int>(item.count());
                itemMap["damage"] = static_cast<int>(item.damage());
                itemMap["max_damage"] = static_cast<int>(item.maxDamage());
                itemMap["display_name"] = item.displayName();
                QVariantMap enchMap;
                for (const auto &[k, v] : item.enchantments().asKeyValueRange())
                    enchMap[k] = static_cast<int>(v);
                itemMap["enchantments"] = enchMap;
                itemsList.append(itemMap);
            }

            // Build container info map
            QVariantMap containerInfo;
            containerInfo["id"] = containerId;
            containerInfo["type"] = static_cast<int>(containerUpdate.type());
            containerInfo["items"] = itemsList;

            if (containerUpdate.hasPosition()) {
                containerInfo["x"] = static_cast<int>(containerUpdate.position().x());
                containerInfo["y"] = static_cast<int>(containerUpdate.position().y());
                containerInfo["z"] = static_cast<int>(containerUpdate.position().z());
            }

            if (!containerUpdate.properties().empty()) {
                QVariantMap properties;
                for (auto it = containerUpdate.properties().constBegin(); it != containerUpdate.properties().constEnd(); ++it) {
                    properties[it.key()] = static_cast<int>(it.value());
                }
                containerInfo["properties"] = properties;
            }

            QVariantList args;
            args << containerInfo;
            bot->scriptEngine->fireEvent("container_update", args);
        }
    }
}

void BotManager::handleScreenUpdate(int connectionId, const mankool::mcbot::protocol::ScreenDump &screen)
{
    instance().handleScreenUpdateImpl(connectionId, screen);
}

void BotManager::handleEntityUpdate(int connectionId, const mankool::mcbot::protocol::EntityUpdate &batch)
{
    instance().handleEntityUpdateImpl(connectionId, batch);
}

void BotManager::handleEntityUpdateImpl(int connectionId, const mankool::mcbot::protocol::EntityUpdate &batch)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) {
        return;
    }

    QVector<EntityData> upserted;
    upserted.reserve(batch.upserted().size());
    for (const auto &proto : batch.upserted()) {
        EntityData e;
        e.entityId  = proto.entityId();
        e.uuid       = proto.uuid();
        e.type       = proto.type();
        e.x          = proto.x();
        e.y          = proto.y();
        e.z          = proto.z();
        e.yaw        = proto.yaw();
        e.pitch      = proto.pitch();
        e.velX       = proto.velX();
        e.velY       = proto.velY();
        e.velZ       = proto.velZ();
        e.isLiving   = proto.isLiving();
        e.health     = proto.health();
        e.maxHealth  = proto.maxHealth();
        e.isItem     = proto.isItem();
        if (proto.isItem()) {
            e.itemStack = proto.itemStack();
        }
        e.isPlayer   = proto.isPlayer();
        e.playerName = proto.playerName();
        e.ownerEntityId = proto.ownerEntityId();
        e.ownerUuid = proto.ownerUuid();
        e.shortLived = proto.shortLived();
        e.customName = proto.customName();
        e.rawNbt = proto.nbt();
        upserted.append(e);
    }

    QVector<int> goneFromView(batch.goneFromViewIds().cbegin(), batch.goneFromViewIds().cend());
    QVector<int> died(batch.diedIds().cbegin(), batch.diedIds().cend());

    // The batch names the level the client observed these in; the bot's own dimension
    // is a separate report that can lag a step behind during a dimension change.
    QString dimension = batch.dimension();
    if (dimension.isEmpty()) {
        dimension = bot->dimension;
    }

    {
        QWriteLocker locker(bot->worldDataLock.get());
        bot->worldData.updateEntities(upserted, goneFromView + died, dimension, died);
    }

    if (bot->saveWorldToDisk && bot->worldAutoSaver && bot->worldSaveSettings.saveEntities) {
        bot->worldAutoSaver->onEntitiesUpdated(upserted, goneFromView, died, dimension);
    }
}

void BotManager::handleScreenUpdateImpl(int connectionId, const mankool::mcbot::protocol::ScreenDump &screen)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) {
        return;
    }

    QMutexLocker locker(bot->dataMutex.get());

    QString screenClass = screen.screenClass();

    // Fallback for closes the client never reports (a disconnect mid-container, a screen
    // dismissed by a mixin-less path); the normal path is the is_open=false ContainerUpdate.
    if (bot->containerState.isOpen && screenClass.isEmpty()) {
        bot->containerState.clear();
    }

    // Update screen state
    bot->screenState.screenId = screen.screenId();
    bot->screenState.screenClass = screenClass;
    bot->screenState.title = screen.title();
    bot->screenState.width = screen.width();
    bot->screenState.height = screen.height();

    bot->screenState.widgets.clear();
    for (const auto &w : screen.widgets()) {
        BotInstance::GuiWidgetData wd;
        wd.index = w.index();
        wd.widgetType = w.widgetType();
        wd.className = w.className();
        wd.x = w.x();
        wd.y = w.y();
        wd.width = w.width();
        wd.height = w.height();
        wd.active = w.active();
        wd.visible = w.visible();
        wd.text = w.text();
        wd.editValue = w.editValue();
        wd.editEditable = w.editEditable();
        wd.selected = w.selected();
        bot->screenState.widgets.append(wd);
    }

    bot->screenState.guiSlots.clear();
    for (const auto &s : screen.guiSlots()) {
        BotInstance::GuiSlotData sd;
        sd.index = s.index();
        sd.x = s.x();
        sd.y = s.y();
        sd.active = s.active();
        sd.item = s.item();
        bot->screenState.guiSlots.append(sd);
    }

    locker.unlock();

    emit botUpdated(bot->name);

    if (bot->scriptEngine) {
        std::string botNameStr = bot->name.toStdString();
        bot->scriptEngine->fireEvent("screen_updated", [botNameStr](void* listPtr) {
            auto& pyArgs = *reinterpret_cast<py::list*>(listPtr);
            py::module_::import("bot");
            pyArgs.append(PythonAPI::getScreen(botNameStr));
        });
    }
}

// ============================================================================
// World Interaction Commands
// ============================================================================

// Expresses one reach query on the wire.
static mankool::mcbot::protocol::CanReachBlockCommand buildCanReachBlockCommand(const BotManager::ReachQuery &q)
{
    mankool::mcbot::protocol::BlockPos pos;
    pos.setX(q.x);
    pos.setY(q.y);
    pos.setZ(q.z);

    mankool::mcbot::protocol::CanReachBlockCommand cmd;
    cmd.setPosition(pos);
    cmd.setSneak(q.sneak);
    if (q.face != 0)
        cmd.setFace(static_cast<mankool::mcbot::protocol::BlockFaceGadget::BlockFace>(q.face));
    if (q.hasFrom) {
        mankool::mcbot::protocol::BlockPos fromPos;
        fromPos.setX(q.fromX);
        fromPos.setY(q.fromY);
        fromPos.setZ(q.fromZ);
        cmd.setFromPosition(fromPos);
    }
    return cmd;
}

// Must match PipeConnection.MAX_MESSAGE_BYTES on the mod side.
static constexpr int kMaxReachMessageBytes = 16 * 1024 * 1024;

// Upper bound on one query's wire size, so anything that passes the check below always fits and
// can never drop the connection. Two BlockPos of three int32, where a negative int32 is a 10-byte
// varint in proto3, plus sneak, face and framing.
static constexpr int kReachQueryMaxBytes = 80;
static constexpr int kReachEnvelopeMaxBytes = 128;

int BotManager::maxReachQueriesPerCall()
{
    return (kMaxReachMessageBytes - kReachEnvelopeMaxBytes) / kReachQueryMaxBytes;
}

BotManager::ReachBatchResult BotManager::sendCanReachBlocks(const QString &botName, const QList<ReachQuery> &queries, int timeoutMs)
{
    return instance().sendCanReachBlocksImpl(botName, queries, timeoutMs);
}

BotManager::ReachBatchResult BotManager::sendCanReachBlocksImpl(const QString &botName, const QList<ReachQuery> &queries, int timeoutMs)
{
    ReachBatchResult out;
    if (queries.isEmpty())
        return out;

    const int total = queries.size();
    if (total > maxReachQueriesPerCall()) {
        out.status = ReachBatchResult::Status::TooLarge;
        out.maxQueries = maxReachQueriesPerCall();
        return out;
    }

    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0) {
        out.status = ReachBatchResult::Status::NotConnected;
        return out;
    }

    QList<mankool::mcbot::protocol::CanReachBlockCommand> protoQueries;
    protoQueries.reserve(total);
    for (const ReachQuery &q : queries)
        protoQueries.append(buildCanReachBlockCommand(q));

    mankool::mcbot::protocol::CanReachBlocksCommand cmd;
    cmd.setQueries(protoQueries);

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<QList<bool>>::Request pending(m_pendingCanReachBlocks, msgId);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setCanReachBlocks(cmd);
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId)) {
        out.status = ReachBatchResult::Status::SendFailed;
        return out;
    }

    if (!pending.wait(timeoutMs)) {
        out.status = ReachBatchResult::Status::TimedOut;
        return out;
    }

    // Never let the reply grow results past what was asked for: callers zip the result against
    // their own query list, so a length mismatch would silently misalign every entry.
    const QList<bool> &reply = pending.value();
    const int usable = qMin(static_cast<int>(reply.size()), total);
    out.results.reserve(usable);
    for (int i = 0; i < usable; ++i)
        out.results.append(reply.at(i));

    // A short reply means the client stopped part way. Report the shortfall instead of padding,
    // so the caller cannot read an unevaluated query as "not reachable".
    if (usable < total) {
        out.status = ReachBatchResult::Status::Partial;
        out.evaluated = usable;
    }
    return out;
}

void BotManager::handleCanReachBlocksResponse(int connectionId, const mankool::mcbot::protocol::CanReachBlocksResponse &response)
{
    instance().handleCanReachBlocksResponseImpl(connectionId, response);
}

void BotManager::handleCanReachBlocksResponseImpl(int connectionId, const mankool::mcbot::protocol::CanReachBlocksResponse &response)
{
    Q_UNUSED(connectionId);
    m_pendingCanReachBlocks.complete(response.requestId(), [&](QList<bool> &out) {
        out = response.reachable();
    });
}

void BotManager::sendHoldAttack(const QString &botName, bool enabled, int durationTicks,
                                const std::optional<mankool::mcbot::protocol::BlockPos> &target)
{
    instance().sendHoldAttackImpl(botName, enabled, durationTicks, target);
}

void BotManager::sendHoldAttackImpl(const QString &botName, bool enabled, int durationTicks,
                                    const std::optional<mankool::mcbot::protocol::BlockPos> &target)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0) {
        LogManager::log(QString("Cannot send hold attack: bot '%1' not found or not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::HoldAttackCommand cmd;
    cmd.setEnabled(enabled);
    cmd.setDurationTicks(durationTicks);
    if (target)
        cmd.setTarget(*target);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setHoldAttack(cmd);
    sendOutboundMessage(bot->connectionId, msg);
}

bool BotManager::getHoldAttackStatus(const QString &botName, int timeoutMs)
{
    return instance().getHoldAttackStatusImpl(botName, timeoutMs);
}

bool BotManager::getHoldAttackStatusImpl(const QString &botName, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return false;

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<bool>::Request pending(m_pendingHoldAttackStatus, msgId);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setGetHoldAttackStatus(mankool::mcbot::protocol::GetHoldAttackStatusCommand{});
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId))
        return false;

    return pending.wait(timeoutMs) && pending.value();
}

void BotManager::handleHoldAttackStatusResponse(int connectionId, const mankool::mcbot::protocol::HoldAttackStatusResponse &response)
{
    instance().handleHoldAttackStatusResponseImpl(connectionId, response);
}

void BotManager::handleHoldAttackStatusResponseImpl(int connectionId, const mankool::mcbot::protocol::HoldAttackStatusResponse &response)
{
    Q_UNUSED(connectionId);
    m_pendingHoldAttackStatus.complete(response.requestId(), [&](bool &enabled) {
        enabled = response.enabled();
    });
}

void BotManager::sendHoldUse(const QString &botName, bool enabled, int durationTicks)
{
    instance().sendHoldUseImpl(botName, enabled, durationTicks);
}

void BotManager::sendHoldUseImpl(const QString &botName, bool enabled, int durationTicks)
{
    BotInstance *bot = connectedBotForCommand(botName, "hold_use");
    if (!bot) return;

    mankool::mcbot::protocol::HoldUseCommand cmd;
    cmd.setEnabled(enabled);
    cmd.setDurationTicks(durationTicks);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setHoldUse(cmd);
    sendOutboundMessage(bot->connectionId, msg);
}

bool BotManager::getHoldUseStatus(const QString &botName, int timeoutMs)
{
    return instance().getHoldUseStatusImpl(botName, timeoutMs);
}

bool BotManager::getHoldUseStatusImpl(const QString &botName, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return false;

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<bool>::Request pending(m_pendingHoldUseStatus, msgId);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setGetHoldUseStatus(mankool::mcbot::protocol::GetHoldUseStatusCommand{});
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId))
        return false;

    return pending.wait(timeoutMs) && pending.value();
}

void BotManager::handleHoldUseStatusResponse(int connectionId, const mankool::mcbot::protocol::HoldUseStatusResponse &response)
{
    instance().handleHoldUseStatusResponseImpl(connectionId, response);
}

void BotManager::handleHoldUseStatusResponseImpl(int connectionId, const mankool::mcbot::protocol::HoldUseStatusResponse &response)
{
    Q_UNUSED(connectionId);
    m_pendingHoldUseStatus.complete(response.requestId(), [&](bool &enabled) {
        enabled = response.enabled();
    });
}

void BotManager::sendHoldKey(const QString &botName, mankool::mcbot::protocol::HeldKeyGadget::HeldKey key,
                             bool enabled, int durationTicks)
{
    instance().sendHoldKeyImpl(botName, key, enabled, durationTicks);
}

void BotManager::sendHoldKeyImpl(const QString &botName, mankool::mcbot::protocol::HeldKeyGadget::HeldKey key,
                                 bool enabled, int durationTicks)
{
    BotInstance *bot = connectedBotForCommand(botName, "hold_key");
    if (!bot) return;

    mankool::mcbot::protocol::HoldKeyCommand cmd;
    cmd.setKey(key);
    cmd.setEnabled(enabled);
    cmd.setDurationTicks(durationTicks);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setHoldKey(cmd);
    sendOutboundMessage(bot->connectionId, msg);
}

std::optional<QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey>> BotManager::getHeldKeys(const QString &botName, int timeoutMs)
{
    return instance().getHeldKeysImpl(botName, timeoutMs);
}

std::optional<QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey>> BotManager::getHeldKeysImpl(const QString &botName, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return std::nullopt;

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey>>::Request pending(m_pendingHeldKeys, msgId);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setGetHeldKeys(mankool::mcbot::protocol::GetHeldKeysCommand{});
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId))
        return std::nullopt;

    if (!pending.wait(timeoutMs))
        return std::nullopt;
    return pending.value();
}

void BotManager::handleHeldKeysResponse(int connectionId, const mankool::mcbot::protocol::HeldKeysResponse &response)
{
    instance().handleHeldKeysResponseImpl(connectionId, response);
}

void BotManager::handleHeldKeysResponseImpl(int connectionId, const mankool::mcbot::protocol::HeldKeysResponse &response)
{
    Q_UNUSED(connectionId);
    m_pendingHeldKeys.complete(response.requestId(), [&](QList<mankool::mcbot::protocol::HeldKeyGadget::HeldKey> &keys) {
        keys = response.keys();
    });
}

std::optional<mankool::mcbot::protocol::PluginLoadResult> BotManager::loadPlugin(const QString &botName, const QString &name,
    const QList<mankool::mcbot::protocol::PluginSource> &sources, const QString &mainClass, int timeoutMs)
{
    return instance().loadPluginImpl(botName, name, sources, mainClass, timeoutMs);
}

std::optional<mankool::mcbot::protocol::PluginLoadResult> BotManager::loadPluginImpl(const QString &botName, const QString &name,
    const QList<mankool::mcbot::protocol::PluginSource> &sources, const QString &mainClass, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return std::nullopt;

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<mankool::mcbot::protocol::PluginLoadResult>::Request pending(m_pendingPluginLoad, msgId);

    mankool::mcbot::protocol::LoadPluginCommand cmd;
    cmd.setName(name);
    cmd.setSources(sources);
    cmd.setMainClass(mainClass);
    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setLoadPlugin(cmd);
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId))
        return std::nullopt;

    if (!pending.wait(timeoutMs))
        return std::nullopt;
    return pending.value();
}

void BotManager::unloadPlugin(const QString &botName, const QString &name)
{
    instance().unloadPluginImpl(botName, name);
}

void BotManager::unloadPluginImpl(const QString &botName, const QString &name)
{
    BotInstance *bot = connectedBotForCommand(botName, "unload_plugin");
    if (!bot) return;

    mankool::mcbot::protocol::UnloadPluginCommand cmd;
    cmd.setName(name);
    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setUnloadPlugin(cmd);
    sendOutboundMessage(bot->connectionId, msg);
}

std::optional<mankool::mcbot::protocol::PluginListResponse> BotManager::listPlugins(const QString &botName, int timeoutMs)
{
    return instance().listPluginsImpl(botName, timeoutMs);
}

std::optional<mankool::mcbot::protocol::PluginListResponse> BotManager::listPluginsImpl(const QString &botName, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return std::nullopt;

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<mankool::mcbot::protocol::PluginListResponse>::Request pending(m_pendingPluginList, msgId);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setListPlugins(mankool::mcbot::protocol::ListPluginsCommand{});
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId))
        return std::nullopt;

    if (!pending.wait(timeoutMs))
        return std::nullopt;
    return pending.value();
}

void BotManager::sendPluginMessage(const QString &botName, const QString &plugin, const QString &channel, const QString &payload)
{
    instance().sendPluginMessageImpl(botName, plugin, channel, payload);
}

void BotManager::sendPluginMessageImpl(const QString &botName, const QString &plugin, const QString &channel, const QString &payload)
{
    BotInstance *bot = connectedBotForCommand(botName, "plugin_send");
    if (!bot) return;

    mankool::mcbot::protocol::PluginMessage pm;
    pm.setPlugin(plugin);
    pm.setChannel(channel);
    pm.setPayload(payload);
    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setPluginMessage(pm);
    sendOutboundMessage(bot->connectionId, msg);
}

std::optional<QString> BotManager::requestPluginMessage(const QString &botName, const QString &plugin, const QString &channel,
                                                        const QString &payload, int timeoutMs)
{
    return instance().requestPluginMessageImpl(botName, plugin, channel, payload, timeoutMs);
}

std::optional<QString> BotManager::requestPluginMessageImpl(const QString &botName, const QString &plugin, const QString &channel,
                                                            const QString &payload, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return std::nullopt;

    QString requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<QString>::Request pending(m_pendingPluginReply, requestId);

    mankool::mcbot::protocol::PluginMessage pm;
    pm.setPlugin(plugin);
    pm.setChannel(channel);
    pm.setPayload(payload);
    pm.setRequestId(requestId);
    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setPluginMessage(pm);
    if (!sendOutboundMessage(bot->connectionId, msg))
        return std::nullopt;

    if (!pending.wait(timeoutMs))
        return std::nullopt;
    return pending.value();
}

void BotManager::handlePluginLoadResult(int connectionId, const mankool::mcbot::protocol::PluginLoadResult &result)
{
    instance().handlePluginLoadResultImpl(connectionId, result);
}

void BotManager::handlePluginLoadResultImpl(int connectionId, const mankool::mcbot::protocol::PluginLoadResult &result)
{
    Q_UNUSED(connectionId);
    m_pendingPluginLoad.complete(result.requestId(), [&](mankool::mcbot::protocol::PluginLoadResult &value) {
        value = result;
    });
}

void BotManager::handlePluginListResponse(int connectionId, const mankool::mcbot::protocol::PluginListResponse &response)
{
    instance().handlePluginListResponseImpl(connectionId, response);
}

void BotManager::handlePluginListResponseImpl(int connectionId, const mankool::mcbot::protocol::PluginListResponse &response)
{
    Q_UNUSED(connectionId);
    m_pendingPluginList.complete(response.requestId(), [&](mankool::mcbot::protocol::PluginListResponse &value) {
        value = response;
    });
}

void BotManager::handlePluginMessage(int connectionId, const mankool::mcbot::protocol::PluginMessage &message)
{
    instance().handlePluginMessageImpl(connectionId, message);
}

void BotManager::handlePluginMessageImpl(int connectionId, const mankool::mcbot::protocol::PluginMessage &message)
{
    if (!message.replyTo().isEmpty()) {
        m_pendingPluginReply.complete(message.replyTo(), [&](QString &value) {
            value = message.payload();
        });
        return;
    }
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot)
        return;

    // Wrapped in an array: QJsonDocument parses an object or an array, not a bare value.
    QJsonDocument doc = QJsonDocument::fromJson("[" + message.payload().toUtf8() + "]");
    QVariantMap data;
    data["bot_name"] = bot->name;
    data["plugin"] = message.plugin();
    data["channel"] = message.channel();
    data["payload"] = message.payload();
    data["data"] = doc.isArray() && !doc.array().isEmpty() ? doc.array().at(0).toVariant() : QVariant();
    QVariantList args;
    args << data;
    if (bot->scriptEngine)
        bot->scriptEngine->fireEvent("plugin_message", args);
    ScriptMessageBus::instance().fireEventForScope(QStringLiteral("_global"), QStringLiteral("plugin_message"), args);
}

void BotManager::handleMojangMappingsRequest(int connectionId, const mankool::mcbot::protocol::MojangMappingsRequest &request)
{
    instance().handleMojangMappingsRequestImpl(connectionId, request);
}

void BotManager::handleMojangMappingsRequestImpl(int connectionId, const mankool::mcbot::protocol::MojangMappingsRequest &request)
{
    const QString requestId = request.requestId();
    MojangMappings::fetch(request.version(), this, [this, connectionId, requestId](const QByteArray &mappings, const QString &error) {
        mankool::mcbot::protocol::MojangMappingsResponse response;
        response.setRequestId(requestId);
        // Compressed: about 2 MB of the 10 the text takes, well under the client's message cap.
        if (error.isEmpty())
            response.setMappings(qCompress(mappings));
        response.setError(error);
        mankool::mcbot::protocol::ManagerToClientMessage msg;
        msg.setMojangMappings(response);
        sendOutboundMessage(connectionId, msg);
    });
}

std::optional<QMap<QString, QMap<QString, qint64>>> BotManager::getStatistics(const QString &botName, int timeoutMs)
{
    return instance().getStatisticsImpl(botName, timeoutMs);
}

std::optional<QMap<QString, QMap<QString, qint64>>> BotManager::getStatisticsImpl(const QString &botName, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return std::nullopt;

    QString name = bot->name;
    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    PendingRequestMap<bool>::Request pending(m_pendingStatistics, msgId);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setRequestStatistics(mankool::mcbot::protocol::RequestStatisticsCommand{});
    if (!sendOutboundMessage(bot->connectionId, msg, false, msgId))
        return std::nullopt;

    // The client replies with a delta that the response handler merges into m_statsCache
    // before releasing this waiter. On timeout, fall back to the last cached snapshot;
    // either way we read m_statsCache below, so the wait result is intentionally ignored.
    (void)pending.wait(timeoutMs);

    QMutexLocker cacheLock(&m_statsCacheMutex);
    auto it = m_statsCache.constFind(name);
    if (it == m_statsCache.constEnd())
        return std::nullopt;
    return *it;
}

void BotManager::handlePlayerStatisticsResponse(int connectionId, const mankool::mcbot::protocol::PlayerStatisticsResponse &response)
{
    instance().handlePlayerStatisticsResponseImpl(connectionId, response);
}

void BotManager::handlePlayerStatisticsResponseImpl(int connectionId, const mankool::mcbot::protocol::PlayerStatisticsResponse &response)
{
    // Merge the delta (or replace on a full snapshot) into the per-bot cache before waking
    // any waiter, so getStatistics reads an up-to-date snapshot.
    if (BotInstance *bot = getBotByConnectionIdImpl(connectionId)) {
        QMutexLocker cacheLock(&m_statsCacheMutex);
        QMap<QString, QMap<QString, qint64>> &cache = m_statsCache[bot->name];
        if (response.full())
            cache.clear();
        const auto entries = response.entries();
        for (const auto &e : entries) {
            cache[e.category()][e.key()] = e.value();
        }
    }

    m_pendingStatistics.complete(response.requestId());
}

std::optional<mankool::mcbot::protocol::WindowStateResponse> BotManager::getWindowState(const QString &botName, int timeoutMs)
{
    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setGetWindowState(mankool::mcbot::protocol::GetWindowStateCommand{});
    return instance().requestWindowStateImpl(botName, msg, timeoutMs);
}

std::optional<mankool::mcbot::protocol::WindowStateResponse> BotManager::setWindow(const QString &botName, const mankool::mcbot::protocol::SetWindowCommand &cmd, int timeoutMs)
{
    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSetWindow(cmd);
    return instance().requestWindowStateImpl(botName, msg, timeoutMs);
}

std::optional<mankool::mcbot::protocol::WindowStateResponse> BotManager::requestWindowStateImpl(const QString &botName, mankool::mcbot::protocol::ManagerToClientMessage &msg, int timeoutMs)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot || bot->connectionId <= 0)
        return std::nullopt;

    QString msgId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    PendingRequestMap<mankool::mcbot::protocol::WindowStateResponse>::Request pending(m_pendingWindowState, msgId);

    if (!sendOutboundMessage(bot->connectionId, msg, true, msgId))
        return std::nullopt;
    if (!pending.wait(timeoutMs))
        return std::nullopt;
    return pending.value();
}

void BotManager::handleWindowState(int connectionId, const mankool::mcbot::protocol::WindowStateResponse &response)
{
    instance().handleWindowStateImpl(connectionId, response);
}

void BotManager::handleWindowStateImpl(int connectionId, const mankool::mcbot::protocol::WindowStateResponse &response)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (bot) {
        QMutexLocker locker(bot->dataMutex.get());
        bot->windowState = response;
        bot->windowStateKnown = true;
    }

    m_pendingWindowState.complete(response.requestId(), [&](mankool::mcbot::protocol::WindowStateResponse &value) {
        value = response;
    });

    // The unsolicited post-handshake report is the cue to tile the new window.
    if (bot && response.requestId().isEmpty())
        applyWindowLayoutImpl(bot);
}

void BotManager::applyWindowLayoutImpl(BotInstance *bot)
{
    if (!bot || bot->connectionId <= 0 || !bot->windowStateKnown)
        return;

    const int listIndex = botInstances.indexOf(bot);
    if (listIndex < 0)
        return;
    int cell = -1;
    if (m_windowLayoutSettings.enabled) {
        const int cellCount = m_windowLayoutSettings.columns * m_windowLayoutSettings.rows;
        // Offline bots hold nothing: their remembered cell is only a preference for when they return.
        QSet<int> taken;
        for (BotInstance *other : std::as_const(botInstances)) {
            if (other != bot && other->connectionId > 0 && other->windowCell >= 0)
                taken.insert(other->windowCell);
        }
        cell = WindowLayout::pickCell(cellCount, bot->windowCell, listIndex, taken);
        bot->windowCell = cell;
        if (taken.contains(cell)) {
            LogManager::log(QString("[%1] All %2 window cells are in use, sharing cell %3")
                                .arg(bot->name).arg(cellCount).arg(cell), LogManager::Warning);
        }
    }
    std::optional<mankool::mcbot::protocol::SetWindowCommand> cmd;
    bool hidden = false;
    bool canMove = false;
    QString platform;
    {
        QMutexLocker locker(bot->dataMutex.get());
        hidden = !bot->windowState.visible();
        canMove = bot->windowState.canMove();
        platform = bot->windowState.platform();
        if (m_windowLayoutSettings.enabled)
            cmd = WindowLayout::commandForCell(m_windowLayoutSettings, bot->windowState, cell);
    }
    if (m_windowLayoutSettings.enabled && !cmd) {
        LogManager::log(QString("[%1] No monitors reported, cannot place the window").arg(bot->name), LogManager::Warning);
    }

    // The mod keeps a new window unmapped until it has been told where it goes, so that it
    // appears in its cell rather than wherever the window manager drops it. With no placement
    // to give there is nothing to wait for: show it where it is.
    if (!cmd) {
        if (!hidden)
            return;
        cmd.emplace();
        cmd->setVisible(true);
        if (bot->debugLogging)
            LogManager::log(QString("[%1] Window shown").arg(bot->name), LogManager::Debug);
    } else {
        if (!canMove) {
            LogManager::log(QString("[%1] Window placement unavailable on %2 (native Wayland); only resizing")
                                .arg(bot->name, platform), LogManager::Warning);
        }
        if (hidden)
            cmd->setVisible(true);
        if (bot->debugLogging)
            LogManager::log(QString("[%1] Window -> cell %2 on '%3'").arg(bot->name).arg(cell).arg(cmd->monitor()), LogManager::Debug);
    }

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSetWindow(*cmd);
    sendOutboundMessage(bot->connectionId, msg, true);
}

void BotManager::reloadWindowLayout()
{
    // Queued when called off the main thread; the layout state lives there.
    QMetaObject::invokeMethod(&instance(), []() { instance().reloadWindowLayoutImpl(); }, Qt::AutoConnection);
}

void BotManager::reloadWindowLayoutImpl()
{
    m_windowLayoutSettings = WindowLayoutSettings::load();
    if (!m_windowLayoutSettings.enabled)
        return;

    // A smaller grid, or bots that were sharing a cell, leave some bots without a valid cell of
    // their own. Only those pick again (earlier in the list keeps a shared cell); the rest stay put.
    const int cellCount = m_windowLayoutSettings.columns * m_windowLayoutSettings.rows;
    QSet<int> kept;
    for (BotInstance *bot : std::as_const(botInstances)) {
        if (bot->connectionId <= 0 || bot->windowCell < 0)
            continue;
        if (bot->windowCell >= cellCount || kept.contains(bot->windowCell))
            bot->windowCell = -1;
        else
            kept.insert(bot->windowCell);
    }

    for (BotInstance *bot : std::as_const(botInstances)) {
        if (bot->status == BotStatus::Online)
            applyWindowLayoutImpl(bot);
    }
}

void BotManager::clearWindowState(const QString &botName)
{
    if (BotInstance *bot = instance().getBotByNameImpl(botName)) {
        QMutexLocker locker(bot->dataMutex.get());
        bot->windowStateKnown = false;
        bot->windowState = {};
    }
}

QStringList BotManager::knownMonitorNames()
{
    QStringList names;
    for (BotInstance *bot : std::as_const(instance().botInstances)) {
        if (bot->status != BotStatus::Online)
            continue;
        QMutexLocker locker(bot->dataMutex.get());
        if (!bot->windowStateKnown)
            continue;
        const auto monitors = bot->windowState.monitors();
        for (const auto &m : monitors) {
            if (!names.contains(m.name()))
                names.append(m.name());
        }
    }
    return names;
}

void BotManager::sendInteractWithBlock(const QString &botName, int x, int y, int z,
                                        mankool::mcbot::protocol::HandGadget::Hand hand, bool sneak, bool lookAtBlock,
                                        mankool::mcbot::protocol::BlockFaceGadget::BlockFace face)
{
    instance().sendInteractWithBlockImpl(botName, x, y, z, hand, sneak, lookAtBlock, face);
}

void BotManager::sendInteractWithBlockImpl(const QString &botName, int x, int y, int z,
                                            mankool::mcbot::protocol::HandGadget::Hand hand, bool sneak, bool lookAtBlock,
                                            mankool::mcbot::protocol::BlockFaceGadget::BlockFace face)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot interact with block: bot '%1' not found").arg(botName), LogManager::Warning);
        return;
    }

    if (bot->connectionId <= 0) {
        LogManager::log(QString("Cannot interact with block: bot '%1' not connected").arg(botName), LogManager::Warning);
        return;
    }

    mankool::mcbot::protocol::BlockPos pos;
    pos.setX(x);
    pos.setY(y);
    pos.setZ(z);

    mankool::mcbot::protocol::InteractWithBlockCommand cmd;
    cmd.setPosition(pos);
    cmd.setHand(hand);
    cmd.setSneak(sneak);
    cmd.setLookAtBlock(lookAtBlock);
    cmd.setFace(face);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setInteractWithBlock(cmd);
    sendOutboundMessage(bot->connectionId, msg);
}

void BotManager::sendClickContainerSlot(const QString &botName, int slotIndex, int button, int clickType, bool silent)
{
    instance().sendClickContainerSlotImpl(botName, slotIndex, button, clickType, silent);
}

void BotManager::sendClickContainerSlotImpl(const QString &botName, int slotIndex, int button, int clickType, bool silent)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot click container slot: bot '%1' not found").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }


    mankool::mcbot::protocol::ClickContainerSlotCommand command;
    command.setSlotIndex(slotIndex);
    command.setButton(button);
    command.setClickType(static_cast<mankool::mcbot::protocol::ClickContainerSlotCommand::ClickType>(clickType));

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setClickContainerSlot(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendCloseContainer(const QString &botName)
{
    instance().sendCloseContainerImpl(botName);
}

void BotManager::sendCloseContainerImpl(const QString &botName)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot close container: bot '%1' not found").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setCloseContainer(mankool::mcbot::protocol::CloseContainerCommand{});
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendOpenInventory(const QString &botName)
{
    instance().sendOpenInventoryImpl(botName);
}

void BotManager::sendOpenInventoryImpl(const QString &botName)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("[%1] Bot not found for open inventory").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setOpenInventory(mankool::mcbot::protocol::OpenInventoryCommand{});
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendRequestInventoryResync(const QString &botName)
{
    instance().sendRequestInventoryResyncImpl(botName);
}

void BotManager::setConsoleLogging(bool moduleChanges, bool actionSuccess)
{
    instance().m_logModuleChanges = moduleChanges;
    instance().m_logActionSuccess = actionSuccess;
}

void BotManager::sendRequestInventoryResyncImpl(const QString &botName)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("[%1] Bot not found for inventory resync").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setRequestInventoryResync(mankool::mcbot::protocol::RequestInventoryResyncCommand{});
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendClickScreenWidget(const QString &botName, const QString &screenId, int widgetIndex, int button)
{
    instance().sendClickScreenWidgetImpl(botName, screenId, widgetIndex, button);
}

void BotManager::sendClickScreenWidgetImpl(const QString &botName, const QString &screenId, int widgetIndex, int button)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot click screen widget: bot '%1' not found").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::ClickScreenWidgetCommand command;
    command.setScreenId(screenId);
    command.setWidgetIndex(widgetIndex);
    command.setButton(button);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setClickScreenWidget(command);
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendClickScreenPosition(const QString &botName, const QString &screenId, double x, double y, int button)
{
    instance().sendClickScreenPositionImpl(botName, screenId, x, y, button);
}

void BotManager::sendClickScreenPositionImpl(const QString &botName, const QString &screenId, double x, double y, int button)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot click screen position: bot '%1' not found").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::ClickScreenPositionCommand command;
    command.setScreenId(screenId);
    command.setX(x);
    command.setY(y);
    command.setButton(button);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setClickScreenPosition(command);
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendTypeText(const QString &botName, const QString &screenId, const QString &text)
{
    instance().sendTypeTextImpl(botName, screenId, text);
}

void BotManager::sendTypeTextImpl(const QString &botName, const QString &screenId, const QString &text)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot type text: bot '%1' not found").arg(botName), LogManager::Error);
        return;
    }
    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName), LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::TypeTextCommand command;
    command.setScreenId(screenId);
    command.setText(text);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setTypeText(command);
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendPressKey(const QString &botName, const QString &screenId, int keyCode, int modifiers)
{
    instance().sendPressKeyImpl(botName, screenId, keyCode, modifiers);
}

void BotManager::sendPressKeyImpl(const QString &botName, const QString &screenId, int keyCode, int modifiers)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot press key: bot '%1' not found").arg(botName), LogManager::Error);
        return;
    }
    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName), LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::PressKeyCommand command;
    command.setScreenId(screenId);
    command.setKeyCode(keyCode);
    command.setModifiers(modifiers);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setPressKey(command);
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendOpenGameMenu(const QString &botName)
{
    instance().sendOpenGameMenuImpl(botName);
}

void BotManager::sendOpenGameMenuImpl(const QString &botName)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("Cannot open game menu: bot '%1' not found").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setOpenGameMenu(mankool::mcbot::protocol::OpenGameMenuCommand{});
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendSwitchHotbarSlot(const QString &botName, int slot)
{
    instance().sendSwitchHotbarSlotImpl(botName, slot);
}

void BotManager::sendSwitchHotbarSlotImpl(const QString &botName, int slot)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("[%1] Bot not found for switch hotbar slot").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::SwitchHotbarSlotCommand command;
    command.setSlot(slot);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setSwitchHotbar(command);
    sendOutboundMessage(bot->connectionId, message);
}

void BotManager::sendLookAt(const QString &botName, double x, double y, double z,
                             mankool::mcbot::protocol::BlockFaceGadget::BlockFace face, bool sneak)
{
    instance().sendLookAtImpl(botName, x, y, z, face, sneak);
}

void BotManager::sendLookAtImpl(const QString &botName, double x, double y, double z,
                                 mankool::mcbot::protocol::BlockFaceGadget::BlockFace face, bool sneak)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("[%1] Bot not found for look_at").arg(botName),
                       LogManager::Error);
        return;
    }

    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName),
                       LogManager::Error);
        return;
    }

    mankool::mcbot::protocol::Vec3d pos;
    pos.setX(x);
    pos.setY(y);
    pos.setZ(z);

    mankool::mcbot::protocol::LookAtCommand command;
    command.setPosition(pos);
    command.setFace(face);
    command.setSneak(sneak);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setLookAt(command);
    sendOutboundMessage(bot->connectionId, message);
}

BotInstance *BotManager::connectedBotForCommand(const QString &botName, const QString &action)
{
    BotInstance *bot = getBotByNameImpl(botName);
    if (!bot) {
        LogManager::log(QString("[%1] Bot not found for %2").arg(botName, action), LogManager::Error);
        return nullptr;
    }
    if (bot->connectionId < 0) {
        LogManager::log(QString("[%1] Bot not connected").arg(botName), LogManager::Error);
        return nullptr;
    }
    return bot;
}

void BotManager::sendLookAtEntity(const QString &botName, int entityId, bool sneak, bool silent)
{
    instance().sendLookAtEntityImpl(botName, entityId, sneak, silent);
}

void BotManager::sendLookAtEntityImpl(const QString &botName, int entityId, bool sneak, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "look_at_entity");
    if (!bot) return;

    mankool::mcbot::protocol::LookAtCommand command;
    command.setEntityId(entityId);
    command.setSneak(sneak);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setLookAt(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendSetRotation(const QString &botName, float yaw, float pitch, bool silent)
{
    instance().sendSetRotationImpl(botName, yaw, pitch, silent);
}

void BotManager::sendSetRotationImpl(const QString &botName, float yaw, float pitch, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "rotate");
    if (!bot) return;

    mankool::mcbot::protocol::SetRotationCommand command;
    command.setYaw(yaw);
    command.setPitch(pitch);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setSetRotation(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendSetCameraType(const QString &botName, mankool::mcbot::protocol::CameraTypeGadget::CameraType cameraType, bool silent)
{
    instance().sendSetCameraTypeImpl(botName, cameraType, silent);
}

void BotManager::sendSetCameraTypeImpl(const QString &botName, mankool::mcbot::protocol::CameraTypeGadget::CameraType cameraType, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "set_perspective");
    if (!bot) return;

    mankool::mcbot::protocol::SetCameraTypeCommand command;
    command.setCameraType(cameraType);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setSetCameraType(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendUseItem(const QString &botName, mankool::mcbot::protocol::HandGadget::Hand hand, bool silent)
{
    instance().sendUseItemImpl(botName, hand, silent);
}

void BotManager::sendUseItemImpl(const QString &botName, mankool::mcbot::protocol::HandGadget::Hand hand, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "use_item");
    if (!bot) return;

    mankool::mcbot::protocol::UseItemCommand command;
    command.setHand(hand);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setUseItem(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendDropItem(const QString &botName, bool dropAll, bool silent)
{
    instance().sendDropItemImpl(botName, dropAll, silent);
}

void BotManager::sendDropItemImpl(const QString &botName, bool dropAll, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "drop_item");
    if (!bot) return;

    mankool::mcbot::protocol::DropItemCommand command;
    command.setDropAll(dropAll);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setDropItem(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

bool BotManager::sendConnectToServer(const QString &botName, const QString &address, bool silent)
{
    return instance().sendConnectToServerImpl(botName, address, silent);
}

bool BotManager::sendConnectToServerImpl(const QString &botName, const QString &address, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "connect");
    if (!bot) return false;

    if (bot->proxySettings.enabled && bot->proxyHealth == BotInstance::ProxyHealth::Dead) {
        LogManager::log(QString("Cannot connect bot '%1': proxy is unreachable").arg(botName), LogManager::Error);
        return false;
    }

    mankool::mcbot::protocol::ConnectToServerCommand command;
    command.setServerAddress(address);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setConnectServer(command);
    return sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendDisconnect(const QString &botName, const QString &reason, bool silent)
{
    instance().sendDisconnectImpl(botName, reason, silent);
}

void BotManager::sendDisconnectImpl(const QString &botName, const QString &reason, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "disconnect");
    if (!bot) return;

    mankool::mcbot::protocol::DisconnectCommand command;
    command.setReason(reason);

    mankool::mcbot::protocol::ManagerToClientMessage message;
    message.setDisconnect(command);
    sendOutboundMessage(bot->connectionId, message, silent);
}

void BotManager::sendChat(const QString &botName, const QString &message, bool silent)
{
    instance().sendChatImpl(botName, message, silent);
}

void BotManager::sendChatImpl(const QString &botName, const QString &message, bool silent)
{
    BotInstance *bot = connectedBotForCommand(botName, "chat");
    if (!bot) return;

    mankool::mcbot::protocol::SendChatCommand command;
    command.setMessage(message);

    mankool::mcbot::protocol::ManagerToClientMessage msg;
    msg.setSendChat(command);
    sendOutboundMessage(bot->connectionId, msg, silent);
}

void BotManager::handleWeatherUpdate(int connectionId, const mankool::mcbot::protocol::WeatherUpdate &weather)
{
    instance().handleWeatherUpdateImpl(connectionId, weather);
}

void BotManager::handleWeatherUpdateImpl(int connectionId, const mankool::mcbot::protocol::WeatherUpdate &weather)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) {
        return;
    }

    QMutexLocker locker(bot->dataMutex.get());
    bot->isRaining = weather.isRaining();
    bot->isThundering = weather.isThundering();
    bot->rainLevel = weather.rainLevel();
    bot->thunderLevel = weather.thunderLevel();
}

void BotManager::handleLightUpdate(int connectionId, const mankool::mcbot::protocol::LightUpdateMessage &lightUpdate)
{
    instance().handleLightUpdateImpl(connectionId, lightUpdate);
}

void BotManager::handleTabListUpdate(int connectionId, const mankool::mcbot::protocol::TabListPlayerUpdate &update)
{
    instance().handleTabListUpdateImpl(connectionId, update);
}

void BotManager::handleTabListUpdateImpl(int connectionId, const mankool::mcbot::protocol::TabListPlayerUpdate &update)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;
    QMutexLocker locker(bot->dataMutex.get());
    for (const auto &p : update.players()) {
        TabListPlayerData entry;
        entry.name = p.name();
        entry.uuid = p.uuid();
        entry.ping = p.ping();
        entry.gamemode = static_cast<int>(p.gamemode());
        entry.displayName = p.displayName();
        bot->tabList.insert(p.uuid(), entry);
    }
}

void BotManager::handleTabListRemove(int connectionId, const mankool::mcbot::protocol::TabListPlayerRemove &remove)
{
    instance().handleTabListRemoveImpl(connectionId, remove);
}

void BotManager::handleTabListRemoveImpl(int connectionId, const mankool::mcbot::protocol::TabListPlayerRemove &remove)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;
    QMutexLocker locker(bot->dataMutex.get());
    for (const auto &uuid : remove.uuids()) {
        bot->tabList.remove(uuid);
    }
}

void BotManager::handleLightUpdateImpl(int connectionId, const mankool::mcbot::protocol::LightUpdateMessage &lightUpdate)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    int chunkX = lightUpdate.chunkX();
    int chunkZ = lightUpdate.chunkZ();

    QWriteLocker locker(bot->worldDataLock.get());

    for (const auto &sec : lightUpdate.skySections()) {
        const auto &d = sec.data();
        bot->worldData.updateSectionSkyLight(chunkX, chunkZ, sec.sectionY(),
                                             d.isEmpty() ? QByteArray() : QByteArray(d.data(), d.size()));
    }
    for (const auto &sec : lightUpdate.blockSections()) {
        const auto &d = sec.data();
        bot->worldData.updateSectionBlockLight(chunkX, chunkZ, sec.sectionY(),
                                               d.isEmpty() ? QByteArray() : QByteArray(d.data(), d.size()));
    }
}

void BotManager::handleMapData(int connectionId, const mankool::mcbot::protocol::MapDataMessage &mapData)
{
    instance().handleMapDataImpl(connectionId, mapData);
}

void BotManager::handleMapDataImpl(int connectionId, const mankool::mcbot::protocol::MapDataMessage &mapData)
{
    BotInstance *bot = getBotByConnectionIdImpl(connectionId);
    if (!bot) return;

    // In world data whether or not the world is being saved: world.maps() reads it there.
    {
        QVector<MapDecorationData> decorations;
        for (const auto &d : mapData.decorations()) {
            decorations.append({d.type(), d.x(), d.z()});
        }
        std::optional<WorldPos> holder;
        if (bot->positionKnown) {
            holder = bot->position;
        }
        QWriteLocker locker(bot->worldDataLock.get());
        bot->worldData.updateMap(mapData.mapId(), mapData.scale(), mapData.locked(), mapData.dimension(),
                                 mapData.patchX(), mapData.patchZ(), mapData.patchWidth(), mapData.patchHeight(),
                                 mapData.hasPatch() ? mapData.patchColors() : QByteArray(),
                                 mapData.hasDecorations() ? &decorations : nullptr, holder);
    }

    if (!bot->worldAutoSaver) return;

    bot->worldAutoSaver->updateMapData(
        mapData.mapId(),
        mapData.scale(),
        mapData.locked(),
        mapData.dimension(),
        mapData.hasPatch(),
        mapData.patchX(), mapData.patchZ(),
        mapData.patchWidth(), mapData.patchHeight(),
        mapData.patchColors()
    );
}

