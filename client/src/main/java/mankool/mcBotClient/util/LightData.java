package mankool.mcBotClient.util;

import java.util.BitSet;
import java.util.List;

/**
 * A chunk's light update as the server sent it, read through {@link VersionCompat#lightData} because
 * 26.3 turned the light packets into records with different accessor names. Bit {@code i} of a mask
 * is light section {@code minLightSection + i}; the update lists hold one 2048-byte layer per set
 * bit of the matching mask, in order.
 */
public record LightData(int chunkX, int chunkZ,
                        BitSet skyYMask, BitSet blockYMask, BitSet emptySkyYMask, BitSet emptyBlockYMask,
                        List<byte[]> skyUpdates, List<byte[]> blockUpdates) {
}
