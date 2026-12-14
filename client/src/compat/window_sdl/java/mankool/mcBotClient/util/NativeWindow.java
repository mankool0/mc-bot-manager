package mankool.mcBotClient.util;

import net.minecraft.client.Minecraft;
import org.lwjgl.sdl.SDL_Rect;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.system.windows.MONITORINFOEX;
import org.lwjgl.system.windows.User32;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.nio.IntBuffer;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Pattern;

import static org.lwjgl.sdl.SDLHints.*;
import static org.lwjgl.sdl.SDLInit.*;
import static org.lwjgl.sdl.SDLProperties.SDL_GetPointerProperty;
import static org.lwjgl.sdl.SDLStdinc.SDL_free;
import static org.lwjgl.sdl.SDLVideo.*;

/**
 * The game window through SDL, which replaced GLFW in 26.3. Everything except the two hooks runs on
 * the render thread, the one SDL's video subsystem was initialised on.
 */
public final class NativeWindow {
    private static final Logger LOGGER = LoggerFactory.getLogger(NativeWindow.class);
    /** SDL's X11 display name is the RandR output name plus the diagonal: {@code DP-2 27"}. */
    private static final Pattern X11_DIAGONAL_SUFFIX = Pattern.compile(" \\d+\"$");

    private NativeWindow() {}

    /**
     * Prefers X11 (XWayland) over native Wayland, which SDL picks on its own when both are there and
     * on which the manager cannot place windows, and sets the bot's identity and focus hints. Runs
     * after the game has set its app metadata and before {@code SDL_Init}: the app id is read when a
     * window is created, the driver when video starts. A {@code SDL_VIDEO_DRIVER} environment
     * variable still wins over the hint.
     */
    public static void beforeWindowSystemInit() {
        if (!BotWindow.allowNativeWayland() && System.getenv("WAYLAND_DISPLAY") != null
                && System.getenv("DISPLAY") != null && hasVideoDriver("x11")) {
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11,wayland");
            LOGGER.info("Preferring X11 over Wayland for the game window (opt out with -D{}=true)",
                BotWindow.NATIVE_WAYLAND_PROPERTY);
        }
        // Replaces the identifier the game has just set. SDL takes the app id from the hint first
        // and the metadata second, so both carry the bot's.
        String appId = BotWindow.appId();
        SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_IDENTIFIER_STRING, appId);
        SDL_SetHint(SDL_HINT_APP_ID, appId);
        if (!BotWindow.keepFocus()) {
            SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
            SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
        }
    }

    /** Called right before the game creates its window; the creation flags are adjusted by the caller. */
    public static void beforeWindowCreate() {
        BotWindow.logIdentity(BotWindow.appId());
    }

    private static boolean hasVideoDriver(String name) {
        for (int i = 0, n = SDL_GetNumVideoDrivers(); i < n; i++) {
            if (name.equals(SDL_GetVideoDriver(i))) return true;
        }
        return false;
    }

    /** The platform as GLFW named it, which is what the manager and older clients report. */
    public static String platformName() {
        String driver = SDL_GetCurrentVideoDriver();
        if (driver == null) return "null";
        return "windows".equals(driver) ? "win32" : driver;
    }

    public static boolean canMove() {
        return !"wayland".equals(SDL_GetCurrentVideoDriver());
    }

    public static List<WindowGeometry.Monitor> monitors() {
        List<WindowGeometry.Monitor> result = new ArrayList<>();
        IntBuffer displays = SDL_GetDisplays();
        if (displays == null) return result;
        try (MemoryStack stack = MemoryStack.stackPush()) {
            int primary = SDL_GetPrimaryDisplay();
            String driver = SDL_GetCurrentVideoDriver();
            SDL_Rect bounds = SDL_Rect.calloc(stack);
            SDL_Rect work = SDL_Rect.calloc(stack);
            for (int i = 0; i < displays.limit(); i++) {
                int display = displays.get(i);
                if (!SDL_GetDisplayBounds(display, bounds)) continue;
                if (!SDL_GetDisplayUsableBounds(display, work)) {
                    work.set(bounds);
                }
                result.add(new WindowGeometry.Monitor(monitorName(display, driver), display == primary,
                    bounds.x(), bounds.y(), bounds.w(), bounds.h(), work.x(), work.y(), work.w(), work.h()));
            }
        } finally {
            SDL_free(displays);
        }
        return result;
    }

    /**
     * Monitor names stay what GLFW reported, so a layout saved against an older client still finds
     * its monitor: the RandR output name on X11 and the adapter name on Windows, where SDL gives the
     * model string that repeats for identical monitors.
     */
    private static String monitorName(int display, String driver) {
        if ("windows".equals(driver)) {
            String adapter = windowsAdapterName(display);
            if (adapter != null) return adapter;
        }
        String name = SDL_GetDisplayName(display);
        if (name == null) return "";
        return "x11".equals(driver) ? X11_DIAGONAL_SUFFIX.matcher(name).replaceFirst("") : name;
    }

    private static String windowsAdapterName(int display) {
        long monitor = SDL_GetPointerProperty(SDL_GetDisplayProperties(display),
            SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, 0L);
        if (monitor == 0L) return null;
        try (MemoryStack stack = MemoryStack.stackPush()) {
            MONITORINFOEX info = MONITORINFOEX.calloc(stack).cbSize(MONITORINFOEX.SIZEOF);
            if (!User32.GetMonitorInfo(monitor, info)) return null;
            String device = info.szDeviceString();
            return device.isEmpty() ? null : device;
        }
    }

    public static WindowGeometry.Rect contentRect(long handle) {
        try (MemoryStack stack = MemoryStack.stackPush()) {
            IntBuffer a = stack.callocInt(1), b = stack.callocInt(1);
            int x = 0, y = 0;
            if (canMove() && SDL_GetWindowPosition(handle, a, b)) {
                x = a.get(0);
                y = b.get(0);
            }
            SDL_GetWindowSize(handle, a, b);
            return new WindowGeometry.Rect(x, y, a.get(0), b.get(0));
        }
    }

    /** Zero where SDL cannot tell, which is an unmapped X11 window and always on Wayland. */
    public static WindowGeometry.Insets frameInsets(long handle) {
        try (MemoryStack stack = MemoryStack.stackPush()) {
            IntBuffer top = stack.callocInt(1), left = stack.callocInt(1);
            IntBuffer bottom = stack.callocInt(1), right = stack.callocInt(1);
            if (!SDL_GetWindowBordersSize(handle, top, left, bottom, right)) {
                return new WindowGeometry.Insets(0, 0, 0, 0);
            }
            return new WindowGeometry.Insets(left.get(0), top.get(0), right.get(0), bottom.get(0));
        }
    }

    public static void setContentSize(long handle, int width, int height) {
        SDL_SetWindowSize(handle, width, height);
    }

    /** Takes a content-area corner, like GLFW. */
    public static void setContentPosition(long handle, int x, int y) {
        SDL_SetWindowPosition(handle, x, y);
    }

    /** Whether the window is mapped. A hidden window is not minimized; the game keeps rendering into it. */
    public static boolean isVisible(long handle) {
        return (SDL_GetWindowFlags(handle) & SDL_WINDOW_HIDDEN) == 0;
    }

    public static void setVisible(long handle, boolean visible) {
        if (visible) {
            SDL_ShowWindow(handle);
        } else {
            SDL_HideWindow(handle);
        }
    }

    public static boolean isMinimized(long handle) {
        return (SDL_GetWindowFlags(handle) & SDL_WINDOW_MINIMIZED) != 0;
    }

    public static void setMinimized(long handle, boolean minimized) {
        if (minimized) {
            SDL_MinimizeWindow(handle);
        } else {
            SDL_RestoreWindow(handle);
        }
    }

    public static boolean isFocused(long handle) {
        return (SDL_GetWindowFlags(handle) & SDL_WINDOW_INPUT_FOCUS) != 0;
    }

    /** Borderless fullscreen on Windows is a plain borderless window, so the game's option decides there. */
    public static boolean isFullscreen(long handle) {
        if ((SDL_GetWindowFlags(handle) & SDL_WINDOW_FULLSCREEN) != 0) return true;
        Minecraft minecraft = Minecraft.getInstance();
        return minecraft != null && minecraft.options.fullscreen().get();
    }
}
