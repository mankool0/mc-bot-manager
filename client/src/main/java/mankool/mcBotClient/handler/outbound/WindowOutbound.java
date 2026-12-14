package mankool.mcBotClient.handler.outbound;

import mankool.mcBotClient.connection.PipeConnection;
import mankool.mcBotClient.util.BotWindow;
import mankool.mcBotClient.util.NativeWindow;
import mankool.mcBotClient.util.VersionCompat;
import mankool.mcBotClient.util.WindowGeometry;
import mankool.mcBotClient.util.WindowGeometry.Monitor;
import mankool.mcbot.protocol.Protocol;
import mankool.mcbot.protocol.WindowProto;
import net.minecraft.client.Minecraft;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/**
 * Reports and changes the game window's placement on behalf of the manager.
 *
 * <p>Rectangles on the wire are the window's outer frame relative to a monitor's work area (see
 * {@code window.proto}); GLFW and SDL report the content area in screen coordinates, so this adds
 * the frame insets. Both also position the <em>content</em> area on every platform (GLFW gives its
 * X11 windows {@code StaticGravity}, so the window manager moves a mapped window's content, not its
 * frame), so the frame's top-left inset is added to the target. Everything here runs on the render
 * thread, which owns the window: inbound commands are dispatched from the client tick and reports
 * are scheduled onto it.
 *
 * <p>A report that follows a change is delayed a few ticks. On X11 a move is a ConfigureRequest
 * the window manager handles on its own schedule (and it owns {@code _NET_FRAME_EXTENTS} too), so
 * geometry read right after a move is still the old rect. Win32 applies moves
 * synchronously and Wayland refuses them, but the delay is unconditional, and it also covers
 * (un)minimize and the post-handshake report. It is a fixed wait, not a confirmation: a slow window
 * manager can still be reported mid-move. A bare {@code GetWindowStateCommand} replies immediately.
 *
 * <p>The window starts out hidden (see {@link BotWindow}) and is mapped by the first
 * {@code SetWindowCommand} carrying {@code visible}, which the manager sends in reply to the
 * post-handshake report together with the placement. Should that never arrive, the window is shown
 * where it is after {@link #SHOW_FALLBACK_TICKS}. X11 reports frame extents only for a mapped and
 * decorated window, so a placement applied while hidden sizes the client area as if the frame had
 * none and cannot inset the position either (the window manager frames such a window at the
 * requested point when it maps it). Every placement that shows the window is therefore applied once
 * more afterwards, which trims the size to the cell and takes the decorations off the position.
 */
public class WindowOutbound extends BaseOutbound {
    private static final Logger LOGGER = LoggerFactory.getLogger(WindowOutbound.class);

    /** Ticks between applying a change (or connecting) and reporting the resulting state. */
    private static final int REPORT_DELAY_TICKS = 5;
    /** Ticks after connecting before a still-hidden window is shown without a placement. */
    private static final int SHOW_FALLBACK_TICKS = 10 * 20;

    private final List<String> pendingRequestIds = new ArrayList<>();
    private int reportCountdown = -1;
    private int showFallbackCountdown = -1;
    /** Placement to redo once the window manager has decorated a freshly shown window. */
    private WindowProto.SetWindowCommand pendingGeometry;

    public WindowOutbound(Minecraft client, PipeConnection connection) {
        super(client, connection);
    }

    @Override
    protected void onClientTick(Minecraft client) {
        if (showFallbackCountdown >= 0 && showFallbackCountdown-- == 0) {
            long handle = handle();
            if (handle != 0L && !NativeWindow.isVisible(handle)) {
                LOGGER.warn("No window placement from the manager within {}s, showing the window where it is",
                    SHOW_FALLBACK_TICKS / 20);
                NativeWindow.setVisible(handle, true);
            }
        }

        if (reportCountdown < 0) return;
        if (reportCountdown-- > 0) return;
        if (pendingGeometry != null) {
            WindowProto.SetWindowCommand cmd = pendingGeometry;
            pendingGeometry = null;
            long handle = handle();
            if (handle != 0L) {
                applyGeometry(handle, cmd, NativeWindow.canMove());
            }
            reportCountdown = REPORT_DELAY_TICKS;
            return;
        }
        List<String> ids = new ArrayList<>(pendingRequestIds);
        pendingRequestIds.clear();
        for (String id : ids) {
            sendState(id);
        }
    }

    /** Queues a state report answering requestId (empty for an unsolicited report). */
    public void scheduleReport(String requestId) {
        // One reply per outstanding request, all taken once the window has settled.
        if (!pendingRequestIds.contains(requestId)) {
            pendingRequestIds.add(requestId);
        }
        reportCountdown = REPORT_DELAY_TICKS;
    }

    /** Starts the clock on showing a window the manager never places. Called once connected. */
    public void armShowFallback() {
        long handle = handle();
        if (handle != 0L && !NativeWindow.isVisible(handle)) {
            showFallbackCountdown = SHOW_FALLBACK_TICKS;
        }
    }

    /** Manager -> Client: report without changing anything. */
    public void handleGetWindowState(String messageId) {
        sendState(messageId);
    }

    /** Manager -> Client: hide / move / resize / show / (un)minimize, in that order, then report. */
    public void handleSetWindow(String messageId, WindowProto.SetWindowCommand cmd) {
        long handle = handle();
        if (handle == 0L) {
            sendState(messageId);
            return;
        }
        boolean canMove = NativeWindow.canMove();
        boolean fullscreen = NativeWindow.isFullscreen(handle);

        if (cmd.hasVisible()) {
            // The manager has decided; the fallback must not overrule a deliberate hide later on.
            showFallbackCountdown = -1;
            if (!cmd.getVisible() && NativeWindow.isVisible(handle)) {
                NativeWindow.setVisible(handle, false);
            }
        }

        if (cmd.hasMinimized() && !cmd.getMinimized() && NativeWindow.isMinimized(handle)) {
            NativeWindow.setMinimized(handle, false);
        }

        boolean wantsGeometry = cmd.hasX() || cmd.hasY() || cmd.hasWidth() || cmd.hasHeight() || !cmd.getMonitor().isEmpty();
        if (wantsGeometry && fullscreen) {
            LOGGER.warn("Ignoring window placement while fullscreen");
        } else if (wantsGeometry) {
            applyGeometry(handle, cmd, canMove);
        }

        if (cmd.hasVisible() && cmd.getVisible() && !NativeWindow.isVisible(handle)) {
            NativeWindow.setVisible(handle, true);
            if (wantsGeometry && !fullscreen) {
                pendingGeometry = cmd;
            }
        }

        if (cmd.hasMinimized() && cmd.getMinimized()) {
            NativeWindow.setMinimized(handle, true);
        }
        scheduleReport(messageId);
    }

    /** Applies the placement. Frame extents read as zero while the window is unmapped on X11. */
    private void applyGeometry(long handle, WindowProto.SetWindowCommand cmd, boolean canMove) {
        List<Monitor> monitors = NativeWindow.monitors();
        Frame current = currentFrame(handle);
        Monitor target = null;
        if (!cmd.getMonitor().isEmpty()) {
            target = findMonitor(monitors, cmd.getMonitor());
            if (target == null) {
                LOGGER.warn("Unknown monitor '{}', keeping the current one", cmd.getMonitor());
            }
        }
        if (target == null) {
            target = monitorOf(monitors, current);
        }

        WindowGeometry.Insets insets = NativeWindow.frameInsets(handle);

        // Frame rect relative to the target work area. Unset position keeps the window's offset
        // within its current monitor's work area, so a bare monitor change carries it across.
        Monitor currentMonitor = monitorOf(monitors, current);
        int relX = cmd.hasX() ? cmd.getX() : current.x - (currentMonitor != null ? currentMonitor.workX() : 0);
        int relY = cmd.hasY() ? cmd.getY() : current.y - (currentMonitor != null ? currentMonitor.workY() : 0);
        int frameW = cmd.hasWidth() ? cmd.getWidth() : current.width;
        int frameH = cmd.hasHeight() ? cmd.getHeight() : current.height;

        if (cmd.hasWidth() || cmd.hasHeight()) {
            int clientW = Math.max(1, frameW - insets.left() - insets.right());
            int clientH = Math.max(1, frameH - insets.top() - insets.bottom());
            NativeWindow.setContentSize(handle, clientW, clientH);
        }
        boolean moves = cmd.hasX() || cmd.hasY() || !cmd.getMonitor().isEmpty();
        if (moves) {
            if (!canMove) {
                LOGGER.warn("Window positioning is not available on this platform ({})", NativeWindow.platformName());
                return;
            }
            // The position is a content-area corner, so the target frame corner moves in by the
            // frame's top-left inset. While unmapped on X11 the inset reads as zero and the window
            // manager frames the window at the requested point; the redo after the show then
            // applies the real inset.
            int absX = (target != null ? target.workX() : 0) + relX + insets.left();
            int absY = (target != null ? target.workY() : 0) + relY + insets.top();
            NativeWindow.setContentPosition(handle, absX, absY);
        }
    }

    /** Sends the current state. Runs on the render thread. */
    public void sendState(String requestId) {
        WindowProto.WindowStateResponse.Builder state = WindowProto.WindowStateResponse.newBuilder()
            .setRequestId(requestId)
            .setPlatform(NativeWindow.platformName())
            .setCanMove(NativeWindow.canMove());

        long handle = handle();
        List<Monitor> monitors = NativeWindow.monitors();
        for (Monitor m : monitors) {
            state.addMonitors(WindowProto.MonitorInfo.newBuilder()
                .setName(m.name())
                .setPrimary(m.primary())
                .setX(m.x()).setY(m.y()).setWidth(m.width()).setHeight(m.height())
                .setWorkX(m.workX()).setWorkY(m.workY()).setWorkWidth(m.workWidth()).setWorkHeight(m.workHeight()));
        }

        if (handle != 0L) {
            Frame frame = currentFrame(handle);
            Monitor on = monitorOf(monitors, frame);
            state.setMonitor(on != null ? on.name() : "")
                .setX(frame.x - (on != null ? on.workX() : 0))
                .setY(frame.y - (on != null ? on.workY() : 0))
                .setWidth(frame.width)
                .setHeight(frame.height)
                .setMinimized(NativeWindow.isMinimized(handle))
                .setFocused(NativeWindow.isFocused(handle))
                .setVisible(NativeWindow.isVisible(handle));
        }

        Protocol.ClientToManagerMessage msg = Protocol.ClientToManagerMessage.newBuilder()
            .setMessageId(UUID.randomUUID().toString())
            .setTimestamp(System.currentTimeMillis())
            .setWindowState(state)
            .build();
        connection.sendMessage(msg);
    }

    private long handle() {
        var window = client.getWindow();
        return window != null ? VersionCompat.windowHandle(window) : 0L;
    }

    private record Frame(int x, int y, int width, int height) {}

    private static Monitor findMonitor(List<Monitor> monitors, String name) {
        for (Monitor m : monitors) {
            if (m.name().equals(name)) return m;
        }
        return null;
    }

    /** The monitor containing the frame's centre, else the one containing its origin, else primary. */
    private static Monitor monitorOf(List<Monitor> monitors, Frame frame) {
        int cx = frame.x + frame.width / 2, cy = frame.y + frame.height / 2;
        for (Monitor m : monitors) {
            if (m.contains(cx, cy)) return m;
        }
        for (Monitor m : monitors) {
            if (m.contains(frame.x, frame.y)) return m;
        }
        for (Monitor m : monitors) {
            if (m.primary()) return m;
        }
        return monitors.isEmpty() ? null : monitors.get(0);
    }

    /** Outer frame rect in screen coordinates. Position is unavailable on Wayland and read as 0,0. */
    private static Frame currentFrame(long handle) {
        WindowGeometry.Rect content = NativeWindow.contentRect(handle);
        WindowGeometry.Insets insets = NativeWindow.frameInsets(handle);
        return new Frame(content.x() - insets.left(), content.y() - insets.top(),
            content.width() + insets.left() + insets.right(), content.height() + insets.top() + insets.bottom());
    }
}
