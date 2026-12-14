package mankool.mcBotClient.util;

/** Screen-coordinate rectangles shared by the windowing backends behind {@link NativeWindow}. */
public final class WindowGeometry {
    private WindowGeometry() {}

    public record Monitor(String name, boolean primary, int x, int y, int width, int height,
                          int workX, int workY, int workWidth, int workHeight) {
        public boolean contains(int px, int py) {
            return px >= x && py >= y && px < x + width && py < y + height;
        }
    }

    /** The window's content area. The position reads as 0,0 where windows cannot be moved. */
    public record Rect(int x, int y, int width, int height) {}

    /** Decorations around the content area. All zero for an unmapped X11 window and on Wayland. */
    public record Insets(int left, int top, int right, int bottom) {}
}
