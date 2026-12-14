package mankool.mcBotClient.util;

import net.minecraft.client.gui.components.AbstractWidget;
import net.minecraft.network.protocol.game.ClientboundLightUpdatePacketData;
import net.minecraft.network.protocol.game.ClientboundLightUpdatePacket;
import net.minecraft.network.protocol.game.ClientboundLevelChunkWithLightPacket;
import net.minecraft.data.registries.VanillaRegistries;
import net.minecraft.core.HolderLookup;
import net.minecraft.client.Minecraft;
import net.minecraft.world.entity.Entity;
import net.minecraft.nbt.CompoundTag;
import com.mojang.blaze3d.platform.InputConstants;
import com.mojang.blaze3d.platform.Window;
import com.mojang.authlib.GameProfile;
import java.util.UUID;
import it.unimi.dsi.fastutil.ints.Int2ObjectArrayMap;
import mankool.mcbot.protocol.Commands.ClickContainerSlotCommand;
import net.minecraft.SharedConstants;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.network.protocol.game.ServerboundContainerClickPacket;
import net.minecraft.world.item.ItemStack;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.gui.screens.worldselection.WorldSelectionList;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.multiplayer.MultiPlayerGameMode;
import net.minecraft.core.Registry;
import net.minecraft.network.protocol.game.ClientboundContainerSetContentPacket;
import net.minecraft.resources.ResourceKey;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.world.entity.player.Inventory;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.inventory.ClickType;
import net.minecraft.world.item.Item;
import net.minecraft.world.level.ChunkPos;
import net.minecraft.world.level.storage.LevelSummary;

public class VersionCompat {

    public static double getBlockReachDistance(LocalPlayer player) {
        return player.blockInteractionRange();
    }

    public static String keyId(ResourceKey<?> key) {
        return key.location().toString();
    }

    public static <T> T registryGet(Registry<T> registry, String id) {
        ResourceLocation parsed = ResourceLocation.tryParse(id);
        if (parsed == null) return null;
        return registry.getValue(parsed);
    }

    public static <T> String registryGetKeyId(Registry<T> registry, T value) {
        var key = registry.getKey(value);
        return key != null ? key.toString() : null;
    }

    public static <T> ResourceKey<T> parseResourceKey(ResourceKey<? extends Registry<T>> registry, String id) {
        return ResourceKey.create(registry, ResourceLocation.parse(id));
    }

    public static int getDataVersion() {
        return SharedConstants.getCurrentVersion().getDataVersion().getVersion();
    }

    public static String getVersionName() {
        return SharedConstants.getCurrentVersion().getName();
    }

    public static String getVersionSeries() {
        // 1.21.4 is in the main release series
        return "main";
    }

    public static boolean isVersionSnapshot() {
        return !SharedConstants.getCurrentVersion().isStable();
    }

    public static void screenMouseClicked(Screen screen, double x, double y, int button) {
        screen.mouseClicked(x, y, button);
    }

    public static void screenCharTyped(Screen screen, int codePoint) {
        screen.charTyped((char) codePoint, 0);
    }

    public static void screenKeyPressed(Screen screen, int key, int modifiers) {
        screen.keyPressed(key, 0, modifiers);
    }

    public static void screenKeyReleased(Screen screen, int key, int modifiers) {
        screen.keyReleased(key, 0, modifiers);
    }

    public static void disconnectLevel(ClientLevel level) {
        level.disconnect();
    }

    public static UUID profileId(GameProfile profile) {
        return profile.getId();
    }

    public static String profileName(GameProfile profile) {
        return profile.getName();
    }

    public static int getSelectedSlot(Inventory inventory) {
        return inventory.selected;
    }

    public static void setSelectedSlot(Inventory inventory, int slot) {
        inventory.selected = slot;
    }

    public static int getContainerId(ClientboundContainerSetContentPacket packet) {
        return packet.getContainerId();
    }

    public static LevelSummary getLevelSummary(WorldSelectionList.WorldListEntry entry) {
        try {
            var field = entry.getClass().getDeclaredField("summary");
            field.setAccessible(true);
            return (LevelSummary) field.get(entry);
        } catch (Exception e) {
            return null;
        }
    }

    public static int chunkPosX(ChunkPos pos) {
        return pos.x;
    }

    public static int chunkPosZ(ChunkPos pos) {
        return pos.z;
    }

    public static boolean isItemComponentsBound(Item item) {
        return true;
    }

    public static void clickContainerSlot(MultiPlayerGameMode gameMode, int containerId, int slotIndex, int button, ClickContainerSlotCommand.ClickType protoClickType, Player player) {
        ClickType clickType;
        switch (protoClickType) {
            case PICKUP: clickType = ClickType.PICKUP; break;
            case QUICK_MOVE: clickType = ClickType.QUICK_MOVE; break;
            case SWAP: clickType = ClickType.SWAP; break;
            case CLONE: clickType = ClickType.CLONE; break;
            case THROW: clickType = ClickType.THROW; break;
            case QUICK_CRAFT: clickType = ClickType.QUICK_CRAFT; break;
            case PICKUP_ALL: clickType = ClickType.PICKUP_ALL; break;
            default: throw new IllegalArgumentException("Unknown click type: " + protoClickType);
        }
        gameMode.handleInventoryMouseClick(containerId, slotIndex, button, clickType, player);
    }

    public static void requestInventoryResync(LocalPlayer player) {
        player.connection.send(new ServerboundContainerClickPacket(
            0,
            player.containerMenu.getStateId() - 1,
            -999,
            0,
            ClickType.THROW,
            ItemStack.EMPTY,
            new Int2ObjectArrayMap<>()
        ));
    }

    /** Native GLFW handle of the game window. */
    public static long windowHandle(Window window) {
        return window.getWindow();
    }

    public static boolean isKeyDown(Window window, int keyCode) {
        return InputConstants.isKeyDown(window.getWindow(), keyCode);
    }

    /** The entity's NBT as the client holds it, without its "id", like a save of a passenger. */
    public static CompoundTag saveEntity(Entity entity) {
        return entity.saveWithoutId(new CompoundTag());
    }

    public static Screen currentScreen(Minecraft client) {
        return client.screen;
    }

    public static void setScreen(Minecraft client, Screen screen) {
        client.setScreen(screen);
    }

    public static boolean widgetVisible(AbstractWidget widget) {
        return widget.visible;
    }

    public static void quitGame(Minecraft client) {
        client.destroy();
    }

    /** The rest of what the toggle-perspective key does once the camera type has changed. */
    public static void afterCameraTypeChange(Minecraft client) {
        client.levelRenderer.needsUpdate();
    }

    public static LightData lightData(ClientboundLevelChunkWithLightPacket packet) {
        return lightData(packet.getX(), packet.getZ(), packet.getLightData());
    }

    public static LightData lightData(ClientboundLightUpdatePacket packet) {
        return lightData(packet.getX(), packet.getZ(), packet.getLightData());
    }

    private static LightData lightData(int chunkX, int chunkZ, ClientboundLightUpdatePacketData data) {
        return new LightData(chunkX, chunkZ, data.getSkyYMask(), data.getBlockYMask(), data.getEmptySkyYMask(),
            data.getEmptyBlockYMask(), data.getSkyUpdates(), data.getBlockUpdates());
    }

    /** Drops the selected stack (or one item of it); false if the slot was empty. */
    public static boolean dropSelected(Minecraft client, LocalPlayer player, boolean all) {
        return player.drop(all);
    }

    /** The key name ("key.keyboard.r") for a keyboard key value as the game stores it. */
    public static String keyboardKeyName(int value) {
        return InputConstants.Type.KEYSYM.getOrCreate(value).getName();
    }

    public static HolderLookup.Provider vanillaRegistries() {
        return VanillaRegistries.createLookup();
    }
}
