package mankool.mcBotClient.mixin.client;

import net.minecraft.client.Minecraft;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;
import org.spongepowered.asm.mixin.gen.Invoker;

@Mixin(Minecraft.class)
public interface MinecraftInputInvoker {
    @Invoker("continueAttack")
    void mcbot$continueAttack(boolean down);

    @Invoker("startUseItem")
    void mcbot$startUseItem();

    @Accessor("rightClickDelay")
    int mcbot$getRightClickDelay();
}
