package mankool.mcBotClient.util;

import net.minecraft.client.gui.components.AbstractWidget;
import org.lwjgl.sdl.SDLKeyboard;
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

import static org.lwjgl.sdl.SDLScancode.*;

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
        screen.mouseClicked(new MouseButtonEvent(x, y, new MouseButtonInfo(sdlMouseButton(button), 0)), false);
    }

    public static void screenCharTyped(Screen screen, int codePoint) {
        screen.charTyped(new CharacterEvent(codePoint));
    }

    public static void screenKeyPressed(Screen screen, int key, int modifiers) {
        screen.keyPressed(sdlKeyEvent(key, modifiers));
    }

    public static void screenKeyReleased(Screen screen, int key, int modifiers) {
        screen.keyReleased(sdlKeyEvent(key, modifiers));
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

    /** Native SDL handle of the game window. */
    public static long windowHandle(Window window) {
        return window.handle();
    }

    public static boolean isKeyDown(Window window, int keyCode) {
        int scancode = sdlScancode(keyCode);
        return scancode != SDL_SCANCODE_UNKNOWN && InputConstants.isKeyDown(scancode);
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
        return widget.isVisible();
    }

    /** 26.2 dropped destroy(): stop() ends the game loop, after which Main closes the game and exits. */
    public static void quitGame(Minecraft client) {
        client.stop();
    }

    /** The toggle-perspective key stopped invalidating the level renderer in 26.2. */
    public static void afterCameraTypeChange(Minecraft client) {
    }

    public static LightData lightData(ClientboundLevelChunkWithLightPacket packet) {
        return lightData(packet.x(), packet.z(), packet.lightData());
    }

    public static LightData lightData(ClientboundLightUpdatePacket packet) {
        return lightData(packet.x(), packet.z(), packet.lightData());
    }

    private static LightData lightData(int chunkX, int chunkZ, ClientboundLightUpdatePacketData data) {
        return new LightData(chunkX, chunkZ, data.skyYMask(), data.blockYMask(), data.emptySkyYMask(),
            data.emptyBlockYMask(), data.skyUpdates(), data.blockUpdates());
    }

    /** Drops the selected stack (or one item of it); false if the slot was empty. */
    public static boolean dropSelected(Minecraft client, LocalPlayer player, boolean all) {
        // 26.3 moved dropping onto the game mode, which no longer reports whether anything went.
        boolean hadItem = !player.getInventory().getSelectedItem().isEmpty();
        client.gameMode.dropItem(player, all);
        return hadItem;
    }

    /** The key name ("key.keyboard.r") for a keyboard key value as the game stores it. */
    public static String keyboardKeyName(int value) {
        return InputConstants.Type.KEYBOARD.getOrCreate(value).getName();
    }

    public static HolderLookup.Provider vanillaRegistries() {
        return VanillaRegistries.createWorldLookup();
    }

    // The protocol speaks GLFW key codes, modifier bits and mouse buttons on every version. 26.3
    // replaced GLFW with SDL, whose input events carry scancodes, SDL keymods and 1-based buttons.

    private static KeyEvent sdlKeyEvent(int glfwKey, int glfwModifiers) {
        int scancode = sdlScancode(glfwKey);
        int mods = sdlModifiers(glfwModifiers);
        return new KeyEvent(scancode, SDLKeyboard.SDL_GetKeyFromScancode(scancode, (short) mods, true), mods, false);
    }

    private static int sdlMouseButton(int glfwButton) {
        return switch (glfwButton) {
            case 1 -> InputConstants.MOUSE_BUTTON_RIGHT;
            case 2 -> InputConstants.MOUSE_BUTTON_MIDDLE;
            // Left, then the extra buttons, keep their order.
            default -> glfwButton + 1;
        };
    }

    private static int sdlModifiers(int glfwModifiers) {
        int mods = 0;
        if ((glfwModifiers & 0x01) != 0) mods |= InputConstants.MOD_SHIFT;
        if ((glfwModifiers & 0x02) != 0) mods |= InputConstants.MOD_CONTROL;
        if ((glfwModifiers & 0x04) != 0) mods |= InputConstants.MOD_ALT;
        if ((glfwModifiers & 0x08) != 0) mods |= InputConstants.MOD_SUPER;
        if ((glfwModifiers & 0x10) != 0) mods |= InputConstants.MOD_CAPS_LOCK;
        if ((glfwModifiers & 0x20) != 0) mods |= InputConstants.MOD_NUM_LOCK;
        return mods;
    }

    /** The SDL scancode at a GLFW key's position on a US layout, or SDL_SCANCODE_UNKNOWN. */
    private static int sdlScancode(int glfwKey) {
        if (glfwKey >= 65 && glfwKey <= 90) return SDL_SCANCODE_A + (glfwKey - 65);
        if (glfwKey >= 49 && glfwKey <= 57) return SDL_SCANCODE_1 + (glfwKey - 49);
        if (glfwKey >= 290 && glfwKey <= 301) return SDL_SCANCODE_F1 + (glfwKey - 290);
        if (glfwKey >= 302 && glfwKey <= 313) return SDL_SCANCODE_F13 + (glfwKey - 302);
        if (glfwKey >= 321 && glfwKey <= 329) return SDL_SCANCODE_KP_1 + (glfwKey - 321);
        return switch (glfwKey) {
            case 32 -> SDL_SCANCODE_SPACE;
            case 39 -> SDL_SCANCODE_APOSTROPHE;
            case 44 -> SDL_SCANCODE_COMMA;
            case 45 -> SDL_SCANCODE_MINUS;
            case 46 -> SDL_SCANCODE_PERIOD;
            case 47 -> SDL_SCANCODE_SLASH;
            case 48 -> SDL_SCANCODE_0;
            case 59 -> SDL_SCANCODE_SEMICOLON;
            case 61 -> SDL_SCANCODE_EQUALS;
            case 91 -> SDL_SCANCODE_LEFTBRACKET;
            case 92 -> SDL_SCANCODE_BACKSLASH;
            case 93 -> SDL_SCANCODE_RIGHTBRACKET;
            case 96 -> SDL_SCANCODE_GRAVE;
            case 161 -> SDL_SCANCODE_NONUSBACKSLASH;
            case 162 -> SDL_SCANCODE_NONUSHASH;
            case 256 -> SDL_SCANCODE_ESCAPE;
            case 257 -> SDL_SCANCODE_RETURN;
            case 258 -> SDL_SCANCODE_TAB;
            case 259 -> SDL_SCANCODE_BACKSPACE;
            case 260 -> SDL_SCANCODE_INSERT;
            case 261 -> SDL_SCANCODE_DELETE;
            case 262 -> SDL_SCANCODE_RIGHT;
            case 263 -> SDL_SCANCODE_LEFT;
            case 264 -> SDL_SCANCODE_DOWN;
            case 265 -> SDL_SCANCODE_UP;
            case 266 -> SDL_SCANCODE_PAGEUP;
            case 267 -> SDL_SCANCODE_PAGEDOWN;
            case 268 -> SDL_SCANCODE_HOME;
            case 269 -> SDL_SCANCODE_END;
            case 280 -> SDL_SCANCODE_CAPSLOCK;
            case 281 -> SDL_SCANCODE_SCROLLLOCK;
            case 282 -> SDL_SCANCODE_NUMLOCKCLEAR;
            case 283 -> SDL_SCANCODE_PRINTSCREEN;
            case 284 -> SDL_SCANCODE_PAUSE;
            case 320 -> SDL_SCANCODE_KP_0;
            case 330 -> SDL_SCANCODE_KP_PERIOD;
            case 331 -> SDL_SCANCODE_KP_DIVIDE;
            case 332 -> SDL_SCANCODE_KP_MULTIPLY;
            case 333 -> SDL_SCANCODE_KP_MINUS;
            case 334 -> SDL_SCANCODE_KP_PLUS;
            case 335 -> SDL_SCANCODE_KP_ENTER;
            case 336 -> SDL_SCANCODE_KP_EQUALS;
            case 340 -> SDL_SCANCODE_LSHIFT;
            case 341 -> SDL_SCANCODE_LCTRL;
            case 342 -> SDL_SCANCODE_LALT;
            case 343 -> SDL_SCANCODE_LGUI;
            case 344 -> SDL_SCANCODE_RSHIFT;
            case 345 -> SDL_SCANCODE_RCTRL;
            case 346 -> SDL_SCANCODE_RALT;
            case 347 -> SDL_SCANCODE_RGUI;
            case 348 -> SDL_SCANCODE_APPLICATION;
            default -> SDL_SCANCODE_UNKNOWN;
        };
    }
}
