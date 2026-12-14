package mankool.mcBotClient.mixin.client;

import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.mojang.blaze3d.systems.RenderSystem;
import mankool.mcBotClient.util.NativeWindow;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * Runs {@link NativeWindow#beforeWindowSystemInit()} right before the game calls {@code SDL_Init}:
 * after its own app metadata, which the bot's identifier has to replace, and before the video driver
 * is chosen for the process.
 */
@Mixin(RenderSystem.class)
public class WindowSystemInitMixin {

    @WrapOperation(
        method = "initBackendSystem",
        at = @At(value = "INVOKE", target = "Lorg/lwjgl/sdl/SDLInit;SDL_Init(I)Z")
    )
    private static boolean mcbot$beforeSdlInit(int flags, Operation<Boolean> original) {
        NativeWindow.beforeWindowSystemInit();
        return original.call(flags);
    }
}
