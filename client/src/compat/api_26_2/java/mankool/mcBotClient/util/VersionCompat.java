package mankool.mcBotClient.util;

import net.minecraft.client.gui.components.AbstractWidget;
import net.minecraft.network.protocol.game.ClientboundLightUpdatePacketData;
import net.minecraft.network.protocol.game.ClientboundLightUpdatePacket;
import net.minecraft.network.protocol.game.ClientboundLevelChunkWithLightPacket;
import net.minecraft.data.registries.VanillaRegistries;
import net.minecraft.core.HolderLookup;
import net.minecraft.client.Minecraft;
import net.minecraft.world.level.storage.TagValueOutput;
import net.minecraft.util.ProblemReporter;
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
import net.minecraft.network.HashedStack;
import net.minecraft.network.protocol.game.ServerboundContainerClickPacket;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.gui.screens.worldselection.WorldSelectionList;
import net.minecraft.client.input.CharacterEvent;
import net.minecraft.client.input.KeyEvent;
import net.minecraft.client.input.MouseButtonEvent;
import net.minecraft.client.input.MouseButtonInfo;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.multiplayer.MultiPlayerGameMode;
import net.minecraft.network.chat.Component;
import net.minecraft.core.Registry;
import net.minecraft.network.protocol.game.ClientboundContainerSetContentPacket;
import net.minecraft.resources.Identifier;
import net.minecraft.resources.ResourceKey;
import net.minecraft.world.entity.player.Inventory;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.inventory.ContainerInput;
import net.minecraft.world.item.Item;
import net.minecraft.world.level.ChunkPos;
import net.minecraft.world.level.storage.LevelSummary;

public class VersionCompat {

    public static double getBlockReachDistance(LocalPlayer player) {
        return player.blockInteractionRange();
    }

    public static String keyId(ResourceKey<?> key) {
        return key.identifier().toString();
    }

    public static <T> T registryGet(Registry<T> registry, String id) {
        Identifier parsed = Identifier.tryParse(id);
        if (parsed == null) return null;
        return registry.getValue(parsed);
    }

    public static <T> String registryGetKeyId(Registry<T> registry, T value) {
        var key = registry.getKey(value);
        return key != null ? key.toString() : null;
    }

    public static <T> ResourceKey<T> parseResourceKey(ResourceKey<? extends Registry<T>> registry, String id) {
        return ResourceKey.create(registry, Identifier.parse(id));
    }

    public static int getDataVersion() {
        return SharedConstants.getCurrentVersion().dataVersion().version();
    }

    public static String getVersionName() {
        return SharedConstants.getCurrentVersion().name();
    }

    public static String getVersionSeries() {
        return SharedConstants.getCurrentVersion().dataVersion().series();
    }

    public static boolean isVersionSnapshot() {
        return !SharedConstants.getCurrentVersion().stable();
    }

    public static void screenMouseClicked(Screen screen, double x, double y, int button) {
        screen.mouseClicked(new MouseButtonEvent(x, y, new MouseButtonInfo(button, 0)), false);
    }

    public static void screenCharTyped(Screen screen, int codePoint) {
        screen.charTyped(new CharacterEvent(codePoint));
    }

    public static void screenKeyPressed(Screen screen, int key, int modifiers) {
        screen.keyPressed(new KeyEvent(key, 0, modifiers));
    }

    public static void screenKeyReleased(Screen screen, int key, int modifiers) {
        screen.keyReleased(new KeyEvent(key, 0, modifiers));
    }

    public static void disconnectLevel(ClientLevel level) {
        level.disconnect(Component.empty());
    }

    public static UUID profileId(GameProfile profile) {
        return profile.id();
    }

    public static String profileName(GameProfile profile) {
        return profile.name();
    }

    public static int getSelectedSlot(Inventory inventory) {
        return inventory.getSelectedSlot();
    }

    public static void setSelectedSlot(Inventory inventory, int slot) {
        inventory.setSelectedSlot(slot);
    }

    public static int getContainerId(ClientboundContainerSetContentPacket packet) {
        return packet.containerId();
    }

    public static LevelSummary getLevelSummary(WorldSelectionList.WorldListEntry entry) {
        return entry.getLevelSummary();
    }

    public static int chunkPosX(ChunkPos pos) {
        return pos.x();
    }

    public static int chunkPosZ(ChunkPos pos) {
        return pos.z();
    }

    public static boolean isItemComponentsBound(Item item) {
        return item.builtInRegistryHolder().areComponentsBound();
    }

    public static void clickContainerSlot(MultiPlayerGameMode gameMode, int containerId, int slotIndex, int button, ClickContainerSlotCommand.ClickType protoClickType, Player player) {
        ContainerInput containerInput;
        switch (protoClickType) {
            case PICKUP: containerInput = ContainerInput.PICKUP; break;
            case QUICK_MOVE: containerInput = ContainerInput.QUICK_MOVE; break;
            case SWAP: containerInput = ContainerInput.SWAP; break;
            case CLONE: containerInput = ContainerInput.CLONE; break;
            case THROW: containerInput = ContainerInput.THROW; break;
            case QUICK_CRAFT: containerInput = ContainerInput.QUICK_CRAFT; break;
            case PICKUP_ALL: containerInput = ContainerInput.PICKUP_ALL; break;
            default: throw new IllegalArgumentException("Unknown click type: " + protoClickType);
        }
        gameMode.handleContainerInput(containerId, slotIndex, button, containerInput, player);
    }

    public static void requestInventoryResync(LocalPlayer player) {
        player.connection.send(new ServerboundContainerClickPacket(
            0,
            player.containerMenu.getStateId() - 1,
            (short) -999,
            (byte) 0,
            ContainerInput.THROW,
            new Int2ObjectArrayMap<>(),
            HashedStack.EMPTY
        ));
    }

    /** Native GLFW handle of the game window. */
    public static long windowHandle(Window window) {
        return window.handle();
    }

    public static boolean isKeyDown(Window window, int keyCode) {
        return InputConstants.isKeyDown(window, keyCode);
    }

    /** The entity's NBT as the client holds it, without its "id", like a save of a passenger. */
    public static CompoundTag saveEntity(Entity entity) {
        TagValueOutput out = TagValueOutput.createWithContext(ProblemReporter.DISCARDING, entity.level().registryAccess());
        entity.saveWithoutId(out);
        return out.buildResult();
    }

    public static Screen currentScreen(Minecraft client) {
        return client.gui.screen();
    }

    public static void setScreen(Minecraft client, Screen screen) {
        client.gui.setScreen(screen);
    }

    public static boolean widgetVisible(AbstractWidget widget) {
        return widget.visible;
    }

    /** 26.2 dropped destroy(): stop() ends the game loop, after which Main closes the game and exits. */
    public static void quitGame(Minecraft client) {
        client.stop();
    }

    /** The toggle-perspective key stopped invalidating the level renderer in 26.2. */
    public static void afterCameraTypeChange(Minecraft client) {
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
