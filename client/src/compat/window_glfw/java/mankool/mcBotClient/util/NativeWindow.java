package mankool.mcBotClient.util;

import org.lwjgl.PointerBuffer;
import org.lwjgl.glfw.GLFW;
import org.lwjgl.glfw.GLFWNativeWin32;
import org.lwjgl.glfw.GLFWVidMode;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.util.ArrayList;
import java.util.List;

/**
 * The game window through GLFW, which Minecraft uses up to 26.2. Everything except the two hooks
 * runs on the render thread, which owns GLFW.
 */
public final class NativeWindow {
    private static final Logger LOGGER = LoggerFactory.getLogger(NativeWindow.class);

    private NativeWindow() {}

    /**
     * Prefers X11 (XWayland) over native Wayland when both are available. Wayland clients cannot
     * position their own windows, so the manager's window placement would be a no-op there; under
     * XWayland it works like on any X11 desktop. Minecraft 26.1+ makes the same choice on its own,
     * this extends it to 1.21.x. Must run before {@code glfwInit}.
     */
    public static void beforeWindowSystemInit() {
        if (BotWindow.allowNativeWayland()) return;
        if (System.getenv("WAYLAND_DISPLAY") == null || System.getenv("DISPLAY") == null) return;
        if (!GLFW.glfwPlatformSupported(GLFW.GLFW_PLATFORM_WAYLAND) || !GLFW.glfwPlatformSupported(GLFW.GLFW_PLATFORM_X11)) return;
        GLFW.glfwInitHint(GLFW.GLFW_PLATFORM, GLFW.GLFW_PLATFORM_X11);
        LOGGER.info("Preferring X11 over Wayland for the game window (opt out with -D{}=true)",
            BotWindow.NATIVE_WAYLAND_PROPERTY);
    }

    /**
     * Sets the per-bot window hints. Must run after the game's own hints (they start with
     * {@code glfwDefaultWindowHints}) and before {@code glfwCreateWindow}. Platform-specific hints
     * are ignored by GLFW on other platforms.
     */
    public static void beforeWindowCreate() {
        String appId = BotWindow.appId();
        GLFW.glfwWindowHintString(GLFW.GLFW_WAYLAND_APP_ID, appId);
        GLFW.glfwWindowHintString(GLFW.GLFW_X11_CLASS_NAME, appId);
        GLFW.glfwWindowHintString(GLFW.GLFW_X11_INSTANCE_NAME, appId);

        if (!BotWindow.keepFocus()) {
            GLFW.glfwWindowHint(GLFW.GLFW_FOCUSED, GLFW.GLFW_FALSE);
            GLFW.glfwWindowHint(GLFW.GLFW_FOCUS_ON_SHOW, GLFW.GLFW_FALSE);
        }
        if (BotWindow.deferShow()) {
            GLFW.glfwWindowHint(GLFW.GLFW_VISIBLE, GLFW.GLFW_FALSE);
        }
        BotWindow.logIdentity(appId);
    }

    public static String platformName() {
        return switch (GLFW.glfwGetPlatform()) {
            case GLFW.GLFW_PLATFORM_WIN32 -> "win32";
            case GLFW.GLFW_PLATFORM_COCOA -> "cocoa";
            case GLFW.GLFW_PLATFORM_WAYLAND -> "wayland";
            case GLFW.GLFW_PLATFORM_X11 -> "x11";
            default -> "null";
        };
    }

    public static boolean canMove() {
        return GLFW.glfwGetPlatform() != GLFW.GLFW_PLATFORM_WAYLAND;
    }

    public static List<WindowGeometry.Monitor> monitors() {
        List<WindowGeometry.Monitor> result = new ArrayList<>();
        PointerBuffer handles = GLFW.glfwGetMonitors();
        if (handles == null) return result;
        long primary = GLFW.glfwGetPrimaryMonitor();
        int platform = GLFW.glfwGetPlatform();
        int[] x = new int[1], y = new int[1], w = new int[1], h = new int[1];
        for (int i = 0; i < handles.limit(); i++) {
            long m = handles.get(i);
            GLFW.glfwGetMonitorPos(m, x, y);
            int px = x[0], py = y[0];
            GLFWVidMode mode = GLFW.glfwGetVideoMode(m);
            int width = mode != null ? mode.width() : 0;
            int height = mode != null ? mode.height() : 0;
            GLFW.glfwGetMonitorWorkarea(m, x, y, w, h);
            result.add(new WindowGeometry.Monitor(monitorName(m, platform), m == primary, px, py, width, height,
                x[0], y[0], w[0], h[0]));
        }
        return result;
    }

    /**
     * GLFW's monitor name is the output name on Linux ("DP-1") but only the model string on
     * Windows, which repeats for identical monitors; the adapter name is the unique one there.
     */
    private static String monitorName(long monitor, int platform) {
        if (platform == GLFW.GLFW_PLATFORM_WIN32) {
            String adapter = GLFWNativeWin32.glfwGetWin32Adapter(monitor);
            if (adapter != null && !adapter.isEmpty()) return adapter;
        }
        String name = GLFW.glfwGetMonitorName(monitor);
        return name != null ? name : "";
    }

    public static WindowGeometry.Rect contentRect(long handle) {
        int[] a = new int[1], b = new int[1];
        int x = 0, y = 0;
        if (canMove()) {
            GLFW.glfwGetWindowPos(handle, a, b);
            x = a[0];
            y = b[0];
        }
        GLFW.glfwGetWindowSize(handle, a, b);
        return new WindowGeometry.Rect(x, y, a[0], b[0]);
    }

    public static WindowGeometry.Insets frameInsets(long handle) {
        int[] left = new int[1], top = new int[1], right = new int[1], bottom = new int[1];
        GLFW.glfwGetWindowFrameSize(handle, left, top, right, bottom);
        return new WindowGeometry.Insets(left[0], top[0], right[0], bottom[0]);
    }

    public static void setContentSize(long handle, int width, int height) {
        GLFW.glfwSetWindowSize(handle, width, height);
    }

    /**
     * Takes a content-area corner on every platform: GLFW gives its X11 windows
     * {@code StaticGravity}, so the window manager moves a mapped window's content, not its frame.
     */
    public static void setContentPosition(long handle, int x, int y) {
        GLFW.glfwSetWindowPos(handle, x, y);
    }

    /** Whether the window is mapped. A hidden window is not iconified; the game keeps rendering into it. */
    public static boolean isVisible(long handle) {
        return GLFW.glfwGetWindowAttrib(handle, GLFW.GLFW_VISIBLE) == GLFW.GLFW_TRUE;
    }

    public static void setVisible(long handle, boolean visible) {
        if (visible) {
            GLFW.glfwShowWindow(handle);
        } else {
            GLFW.glfwHideWindow(handle);
        }
    }

    public static boolean isMinimized(long handle) {
        return GLFW.glfwGetWindowAttrib(handle, GLFW.GLFW_ICONIFIED) == GLFW.GLFW_TRUE;
    }

    public static void setMinimized(long handle, boolean minimized) {
        if (minimized) {
            GLFW.glfwIconifyWindow(handle);
        } else {
            GLFW.glfwRestoreWindow(handle);
        }
    }

    public static boolean isFocused(long handle) {
        return GLFW.glfwGetWindowAttrib(handle, GLFW.GLFW_FOCUSED) == GLFW.GLFW_TRUE;
    }

    public static boolean isFullscreen(long handle) {
        return GLFW.glfwGetWindowMonitor(handle) != 0L;
    }
}
