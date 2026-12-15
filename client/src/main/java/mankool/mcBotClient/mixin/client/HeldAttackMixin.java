package mankool.mcBotClient.mixin.client;

import mankool.mcBotClient.handler.inbound.WorldInteractionHandler;
import net.minecraft.client.Minecraft;
import net.minecraft.world.phys.HitResult;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.ModifyVariable;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Reports a held attack from the manager as the attack button being down, so vanilla digs it.
 *
 * <p>Driving {@code continueDestroyBlock} from the handler instead does not work: the same tick's
 * {@code continueAttack(false)} aborts the dig, restarting the break every tick.
 */
@Mixin(Minecraft.class)
public abstract class HeldAttackMixin {

    @Unique
    private HitResult mcbot$crosshairHit;
    @Unique
    private boolean mcbot$swapped;

    // Points a targeted hold at its block for this one call, whatever the crosshair is on: a
    // freecam camera picks from its own position, so the crosshair rarely lands on the target.
    @Inject(method = "continueAttack(Z)V", at = @At("HEAD"))
    private void mcbot$aimAtTarget(boolean down, CallbackInfo ci) {
        HitResult override = WorldInteractionHandler.attackHitOverride();
        if (override == null) return;
        Minecraft self = (Minecraft) (Object) this;
        mcbot$crosshairHit = self.hitResult;
        mcbot$swapped = true;
        self.hitResult = override;
    }

    @Inject(method = "continueAttack(Z)V", at = @At("RETURN"))
    private void mcbot$restoreCrosshair(boolean down, CallbackInfo ci) {
        if (!mcbot$swapped) return;
        ((Minecraft) (Object) this).hitResult = mcbot$crosshairHit;
        mcbot$crosshairHit = null;
        mcbot$swapped = false;
    }

    @ModifyVariable(method = "continueAttack(Z)V", at = @At("HEAD"), argsOnly = true, ordinal = 0)
    private boolean mcbot$holdAttack(boolean down) {
        return down || WorldInteractionHandler.isHoldingAttack();
    }
}
