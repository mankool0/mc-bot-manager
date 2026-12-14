#ifndef NBTSERIALIZER_H
#define NBTSERIALIZER_H

#include <QString>
#include <QVector>
#include "../bot/WorldData.h"
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_array.h>
#include <tag_primitive.h>
#include <tag_string.h>
#include <cstdint>
#include <vector>

// Converts Minecraft world data to NBT format for MCA files and dat files.
class NBTSerializer {
public:
    // Chunk NBT (block data + block entities)
    static nbt::tag_compound chunkToNBT(const ChunkData& chunk, int dataVersion,
                                        const QVector<BlockEntityData>& blockEntities = {});
    static nbt::tag_compound sectionToNBT(const ChunkSection& section, int dataVersion);
    static nbt::tag_compound createHeightmaps(const ChunkData& chunk);

    static int blockStateBitsPerEntry(int paletteSize);

    // Deserializers - read from NBT back into data structures
    static ChunkSection nbtToChunkSection(const nbt::tag_compound& section);
    static ChunkData nbtToChunk(const nbt::tag_compound& root);
    static QVector<BlockEntityData> nbtToBlockEntities(const nbt::tag_compound& root, const QString& dimension);

    // Example: "minecraft:chest[facing=north,type=single]" -> {Name: "minecraft:chest", Properties: {facing: "north", type: "single"}},
    // spelled {id, properties} from DATA_VERSION_BLOCK_STATE_ID_KEYS
    static nbt::tag_compound blockStateToNBT(const QString& blockState, int dataVersion);

    // Block entity NBT
    static nbt::tag_compound blockEntityToNBT(const BlockEntityData& be);
    static nbt::tag_compound itemStackToNBT(const mankool::mcbot::protocol::ItemStack& item);

    // Entity region NBT (entities/ subdirectory); `kept` are entries already on disk, written first.
    static nbt::tag_compound entitiesToNBT(int chunkX, int chunkZ, const QVector<EntityData>& entities,
                                           int dataVersion,
                                           nbt::tag_list kept = nbt::tag_list(nbt::tag_type::Compound));
    static nbt::tag_compound entityToNBT(const EntityData& e, int dataVersion);

    // Player data NBT ({worldPath}/playerdata/{uuid}.dat)
    static nbt::tag_compound playerToNBT(const PlayerSaveData& data, int dataVersion);

    // Data version thresholds
    static constexpr int DATA_VERSION_1_21_5 = 4325;  // equipment field added for players
    static constexpr int DATA_VERSION_26_1 = 4786;    // 26.1 release; new world layout (dimensions/ subdir, players/data/, split level.dat)
    static constexpr int DATA_VERSION_BLOCK_STATE_ID_KEYS = 5006; // 26.3 snapshot; block state Name/Properties -> id/properties
    static constexpr int DATA_VERSION_CHUNK_STATUS_KEY = 5116; // 26.4 snapshot; chunk Status -> status, read as EMPTY if missing

private:
    // Builds {id, count, components} without a Slot field. Used for equipment compound and as base for itemStackToNBT.
    static nbt::tag_compound buildItemNBT(const mankool::mcbot::protocol::ItemStack& item);

    static void setPackedValue(std::vector<int64_t>& data, int index, int value, int bitsPerEntry);
    static std::vector<nbt::tag_compound> convertPalette(const QVector<QString>& palette, int dataVersion);
};

#endif // NBTSERIALIZER_H
