package mankool.mcBotClient.util;

import net.minecraft.client.Minecraft;
import net.minecraft.client.User;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.util.Locale;

/**
 * Makes the bot's game window identifiable and keeps it from grabbing focus.
 *
 * <p>Every bot window carries a window class of {@code mcbot-<account>} ({@code app_id} on Wayland,
 * {@code WM_CLASS} on X11) and the account name in its title, so compositor rules and the manager can
 * tell bots apart. The window is also created without taking focus, which works on Windows and X11;
 * Wayland compositors decide focus themselves, so there a window rule keyed on the class is needed as
 * well. {@link NativeWindow} applies all of this to GLFW (up to 26.2) or SDL (26.3+).
 *
 * <p>The window is created hidden and stays unmapped until the manager has said where it goes (see
 * {@code WindowOutbound}), so it appears straight in its cell on the bot monitor instead of being
 * dropped on the main screen first and moved a moment later. Positions set while the window is
 * hidden are honoured when it is mapped.
 *
 * <p>The window is set up from {@code Minecraft}'s constructor before the mod's entrypoint runs, so
 * this may only read state that exists by then: {@code Minecraft.instance} and its user.
 */
public final class BotWindow {
    private static final Logger LOGGER = LoggerFactory.getLogger(BotWindow.class);

    /** Set {@code -Dmcbot.window.focus=true} to let the window take focus when it is created. */
    public static final String FOCUS_PROPERTY = "mcbot.window.focus";
    /** Set {@code -Dmcbot.window.nativeWayland=true} to let the game pick Wayland over X11 on Linux. */
    public static final String NATIVE_WAYLAND_PROPERTY = "mcbot.window.nativeWayland";
    /** Set {@code -Dmcbot.window.deferShow=false} to map the window as soon as the game creates it. */
    public static final String DEFER_SHOW_PROPERTY = "mcbot.window.deferShow";
    private static final String APP_ID_PREFIX = "mcbot-";
    private static final String FALLBACK_NAME = "bot";

    private BotWindow() {}

    /** The account name the window is labelled with, or {@value FALLBACK_NAME} if unavailable. */
    public static String accountName() {
        Minecraft minecraft = Minecraft.getInstance();
        User user = minecraft != null ? minecraft.getUser() : null;
        String name = user != null ? user.getName() : null;
        return name == null || name.isBlank() ? FALLBACK_NAME : name;
    }

    /** Window class / Wayland app id: {@code mcbot-<account>}, lower-cased. */
    public static String appId() {
        return APP_ID_PREFIX + accountName().toLowerCase(Locale.ROOT);
    }

    public static boolean keepFocus() {
        return Boolean.getBoolean(FOCUS_PROPERTY);
    }

    public static boolean allowNativeWayland() {
        return Boolean.getBoolean(NATIVE_WAYLAND_PROPERTY);
    }

    /** Whether the window is created hidden and shown on the manager's first placement. */
    public static boolean deferShow() {
        return !"false".equalsIgnoreCase(System.getProperty(DEFER_SHOW_PROPERTY));
    }

    public static void logIdentity(String appId) {
        LOGGER.info("Bot window class '{}', focus on create {}, shown {}", appId,
            keepFocus() ? "kept (" + FOCUS_PROPERTY + ")" : "disabled",
            deferShow() ? "once the manager has placed it" : "immediately (" + DEFER_SHOW_PROPERTY + ")");
    }

    /** Appends the account name to the game's window title. */
    public static String decorateTitle(String title) {
        return title + " [" + accountName() + "]";
    }
}
