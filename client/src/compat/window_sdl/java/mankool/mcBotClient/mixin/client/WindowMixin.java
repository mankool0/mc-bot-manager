package mankool.mcBotClient.mixin.client;

import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.mojang.blaze3d.platform.Window;
import com.mojang.renderpearl.api.device.GpuBackend;
import mankool.mcBotClient.util.BotWindow;
import mankool.mcBotClient.util.NativeWindow;
import org.lwjgl.sdl.SDLVideo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * Keeps the game window unmapped until the manager places it (see {@link BotWindow#deferShow()}).
 *
 * <p>26.3 creates the window visible, so the hidden flag is added at creation. 26.4 creates it
 * hidden itself and maps it from {@code Window.show()} once the game has loaded; that call is
 * skipped instead. {@code show} does not exist on 26.3, hence {@code require = 0}.
 */
@Mixin(Window.class)
public class WindowMixin {

    @WrapOperation(
        method = "createWindow",
        at = @At(value = "INVOKE", target = "Lcom/mojang/renderpearl/api/device/GpuBackend;createWindow(Ljava/lang/String;IIJ)J")
    )
    private long mcbot$createWindow(GpuBackend backend, String title, int width, int height, long flags,
                                    Operation<Long> original) {
        NativeWindow.beforeWindowCreate();
        long adjusted = BotWindow.deferShow() ? flags | SDLVideo.SDL_WINDOW_HIDDEN : flags;
        return original.call(backend, title, width, height, adjusted);
    }

    @WrapOperation(
        method = "show",
        at = @At(value = "INVOKE", target = "Lorg/lwjgl/sdl/SDLVideo;SDL_ShowWindow(J)Z"),
        require = 0,
        expect = 0
    )
    private boolean mcbot$show(long handle, Operation<Boolean> original) {
        return BotWindow.deferShow() || original.call(handle);
    }
}
