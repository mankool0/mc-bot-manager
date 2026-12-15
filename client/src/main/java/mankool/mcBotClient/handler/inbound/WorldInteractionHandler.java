package mankool.mcBotClient.handler.inbound;

import mankool.mcBotClient.connection.PipeConnection;
import mankool.mcbot.protocol.Common;
import mankool.mcbot.protocol.Protocol;
import mankool.mcbot.protocol.World;
import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.core.BlockPos;
import net.minecraft.core.Direction;
import net.minecraft.world.InteractionHand;
import net.minecraft.world.entity.Pose;
import net.minecraft.world.level.ClipContext;
import net.minecraft.world.phys.AABB;
import net.minecraft.world.phys.shapes.VoxelShape;
import net.minecraft.world.phys.BlockHitResult;
import net.minecraft.world.phys.HitResult;
import net.minecraft.world.phys.Vec3;
import mankool.mcBotClient.mixin.client.MinecraftInputInvoker;
import mankool.mcBotClient.util.VersionCompat;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.util.EnumMap;
import java.util.Iterator;
import java.util.List;
import java.util.Map;
import java.util.Optional;
import java.util.UUID;

public class WorldInteractionHandler extends BaseInboundHandler {

    private static final Logger LOGGER = LoggerFactory.getLogger(WorldInteractionHandler.class);

    private static WorldInteractionHandler instance;

    private boolean holdingAttack = false;
    private int holdAttackTicksRemaining = 0;  // 0 = indefinite
    private BlockPos attackTarget = null;  // null = whatever the crosshair is on
    private BlockHitResult attackHit = null;
    private boolean holdingUse = false;
    private int holdUseTicksRemaining = 0;  // 0 = indefinite
    // Key bindings held for the manager, each with its ticks remaining (0 = indefinite).
    private final Map<World.HeldKey, Integer> heldKeys = new EnumMap<>(World.HeldKey.class);

    public static boolean isHoldingAttack() {
        return instance != null && instance.holdingAttack;
    }

    // What HeldAttackMixin gives vanilla to dig in place of the crosshair, so a targeted hold
    // digs its block whether or not the crosshair is on it. Null leaves the crosshair alone.
    public static HitResult attackHitOverride() {
        return instance != null ? instance.targetHit() : null;
    }

    private BlockHitResult targetHit() {
        if (!holdingAttack || attackTarget == null) return null;
        LocalPlayer player = client.player;
        ClientLevel level = client.level;
        if (player == null || level == null) return null;
        if (attackHit == null || !attackHit.getBlockPos().equals(attackTarget)) {
            Vec3 eye = player.getEyePosition();
            attackHit = rayTraceBlock(level, player, eye, attackTarget, VersionCompat.getBlockReachDistance(player))
                .orElseGet(() -> {
                    // Out of sight: the server only checks distance, any face does
                    Vec3 center = Vec3.atCenterOf(attackTarget);
                    return new BlockHitResult(center, faceToward(eye.subtract(center)), attackTarget, false);
                });
        }
        return attackHit;
    }

    private static Direction faceToward(Vec3 v) {
        double ax = Math.abs(v.x), ay = Math.abs(v.y), az = Math.abs(v.z);
        if (ay >= ax && ay >= az) return v.y > 0 ? Direction.UP : Direction.DOWN;
        if (ax >= az) return v.x > 0 ? Direction.EAST : Direction.WEST;
        return v.z > 0 ? Direction.SOUTH : Direction.NORTH;
    }

    public WorldInteractionHandler(Minecraft client, PipeConnection connection) {
        super(client, connection);
        instance = this;
    }

    public void handleGetHoldAttackStatus(String messageId) {
        World.HoldAttackStatusResponse response = World.HoldAttackStatusResponse.newBuilder()
            .setRequestId(messageId)
            .setEnabled(holdingAttack)
            .build();
        Protocol.ClientToManagerMessage msg = Protocol.ClientToManagerMessage.newBuilder()
            .setMessageId(UUID.randomUUID().toString())
            .setTimestamp(System.currentTimeMillis())
            .setHoldAttackStatusResponse(response)
            .build();
        connection.sendMessage(msg);
    }

    public void handleHoldAttack(World.HoldAttackCommand command) {
        if (!command.getEnabled()) {
            releaseAttack();
            return;
        }
        holdingAttack = true;
        holdAttackTicksRemaining = command.getDurationTicks();
        attackTarget = command.hasTarget()
            ? new BlockPos(command.getTarget().getX(), command.getTarget().getY(), command.getTarget().getZ())
            : null;
        attackHit = null;
        client.missTime = 0;
    }

    private void releaseAttack() {
        holdingAttack = false;
        holdAttackTicksRemaining = 0;
        attackTarget = null;
        attackHit = null;
        if (client.gameMode != null) {
            client.gameMode.stopDestroyBlock();
        }
    }

    public void handleGetHoldUseStatus(String messageId) {
        World.HoldUseStatusResponse response = World.HoldUseStatusResponse.newBuilder()
            .setRequestId(messageId)
            .setEnabled(holdingUse)
            .build();
        Protocol.ClientToManagerMessage msg = Protocol.ClientToManagerMessage.newBuilder()
            .setMessageId(UUID.randomUUID().toString())
            .setTimestamp(System.currentTimeMillis())
            .setHoldUseStatusResponse(response)
            .build();
        connection.sendMessage(msg);
    }

    public void handleHoldUse(World.HoldUseCommand command) {
        holdingUse = command.getEnabled();
        holdUseTicksRemaining = command.getDurationTicks();
        if (!holdingUse) {
            releaseUse();
        }
    }

    private void releaseUse() {
        client.options.keyUse.setDown(false);
        if (client.player != null && client.gameMode != null && client.player.isUsingItem()) {
            client.gameMode.releaseUsingItem(client.player);
        }
    }

    public void handleHoldKey(World.HoldKeyCommand command) {
        KeyMapping mapping = mappingFor(command.getKey());
        if (mapping == null) {
            LOGGER.warn("Unknown key to hold: {}", command.getKey());
            return;
        }
        if (!command.getEnabled()) {
            heldKeys.remove(command.getKey());
            mapping.setDown(false);
            return;
        }
        heldKeys.put(command.getKey(), command.getDurationTicks());
    }

    public void handleGetHeldKeys(String messageId) {
        World.HeldKeysResponse response = World.HeldKeysResponse.newBuilder()
            .setRequestId(messageId)
            .addAllKeys(heldKeys.keySet())
            .build();
        Protocol.ClientToManagerMessage msg = Protocol.ClientToManagerMessage.newBuilder()
            .setMessageId(UUID.randomUUID().toString())
            .setTimestamp(System.currentTimeMillis())
            .setHeldKeysResponse(response)
            .build();
        connection.sendMessage(msg);
    }

    // Sneak and sprint are ToggleKeyMappings: with the game's toggle option on, setDown(true)
    // flips the state and setDown(false) does nothing. Both options are off by default and
    // nothing here turns them on, so they are driven like plain keys.
    private KeyMapping mappingFor(World.HeldKey key) {
        return switch (key) {
            case KEY_JUMP -> client.options.keyJump;
            case KEY_SNEAK -> client.options.keyShift;
            case KEY_SPRINT -> client.options.keySprint;
            case KEY_FORWARD -> client.options.keyUp;
            case KEY_BACK -> client.options.keyDown;
            case KEY_LEFT -> client.options.keyLeft;
            case KEY_RIGHT -> client.options.keyRight;
            default -> null;
        };
    }

    public void tick() {
        tickHoldAttack();
        tickHoldUse();
        tickHeldKeys();
    }

    // Same shape as tickHoldUse: re-asserted every tick because opening a screen releases every
    // binding, and a duration counts down to a release.
    private void tickHeldKeys() {
        if (heldKeys.isEmpty()) return;
        Iterator<Map.Entry<World.HeldKey, Integer>> it = heldKeys.entrySet().iterator();
        while (it.hasNext()) {
            Map.Entry<World.HeldKey, Integer> entry = it.next();
            KeyMapping mapping = mappingFor(entry.getKey());
            int left = entry.getValue();
            if (left > 0) {
                left--;
                if (left == 0) {
                    it.remove();
                    mapping.setDown(false);
                    continue;
                }
                entry.setValue(left);
            }
            if (client.player != null) mapping.setDown(true);
        }
    }

    // Drives the real use key. With it down, vanilla's handleKeybinds starts the use, keeps it
    // going and never releases it; without it, the next tick releases whatever is in progress.
    // Re-asserted every tick because opening a screen calls KeyMapping.releaseAll().
    private void tickHoldUse() {
        if (holdUseTicksRemaining > 0) {
            holdUseTicksRemaining--;
            if (holdUseTicksRemaining == 0) {
                holdingUse = false;
                releaseUse();
                return;
            }
        }
        if (!holdingUse || client.player == null) return;
        client.options.keyUse.setDown(true);
        // With a screen up vanilla never reads the key, so start the use the way it would
        MinecraftInputInvoker input = (MinecraftInputInvoker) client;
        if (VersionCompat.currentScreen(client) != null && client.gameMode != null
                && input.mcbot$getRightClickDelay() == 0 && !client.player.isUsingItem()) {
            input.mcbot$startUseItem();
        }
    }

    // Vanilla does the digging (see HeldAttackMixin); this only decides when the hold ends.
    private void tickHoldAttack() {
        if (holdAttackTicksRemaining > 0) {
            holdAttackTicksRemaining--;
            if (holdAttackTicksRemaining == 0) {
                releaseAttack();
                return;
            }
        }
        if (!holdingAttack) return;
        // Releasing here rather than waiting for the manager to notice the break: that round trip
        // is time vanilla spends starting on the block behind it.
        if (attackTarget != null && (client.level == null || client.level.getBlockState(attackTarget).isAir())) {
            releaseAttack();
            return;
        }
        // Closing a screen grabs the mouse, which parks missTime at 10000 until a button-up tick
        client.missTime = 0;
        // Vanilla only runs continueAttack with no screen up, so chat open would stop the dig.
        // This runs at the head of the tick, before vanilla's own check.
        if (VersionCompat.currentScreen(client) != null && client.player != null && client.gameMode != null) {
            ((MinecraftInputInvoker) client).mcbot$continueAttack(true);
        }
    }

    public void handleInteractWithBlock(String messageId, World.InteractWithBlockCommand command) {
        LocalPlayer player = client.player;
        ClientLevel level = client.level;

        if (player == null || level == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        Common.BlockPos protoPos = command.getPosition();
        BlockPos blockPos = new BlockPos(protoPos.getX(), protoPos.getY(), protoPos.getZ());

        InteractionHand hand = command.getHand() == Common.Hand.MAIN_HAND
            ? InteractionHand.MAIN_HAND
            : InteractionHand.OFF_HAND;

        if (level.isOutsideBuildHeight(blockPos)) {
            sendFailure(messageId, "Block position is outside world height");
            return;
        }

        boolean wasSneaking = player.isShiftKeyDown();
        if (command.getSneak() != wasSneaking) {
            player.setShiftKeyDown(command.getSneak());
        }

        try {
            double blockReachDistance = VersionCompat.getBlockReachDistance(player);

            Common.BlockFace protoFace = command.getFace();
            Optional<BlockHitResult> hitOpt = (protoFace != Common.BlockFace.FACE_AUTO)
                ? rayTraceBlockFace(level, player, player.getEyePosition(), blockPos, blockReachDistance, protoFace.getNumber())
                : rayTraceBlock(level, player, player.getEyePosition(), blockPos, blockReachDistance);
            if (hitOpt.isEmpty()) {
                sendFailure(messageId, "Block not reachable");
                return;
            }
            BlockHitResult hitResult = hitOpt.get();

            if (command.getLookAtBlock()) {
                BlockFaceUtil.applyRotationToward(player, player.getEyePosition(), hitResult.getLocation());
            }

            LOGGER.debug("Interacting with {} - hit: {}, face: {}, looked: {}",
                blockPos.toShortString(), hitResult.getLocation(), hitResult.getDirection(), command.getLookAtBlock());

            var interactionResult = client.gameMode.useItemOn(player, hand, hitResult);

            if (interactionResult.consumesAction()) {
                sendSuccess(messageId, "Interacted with block at " + blockPos.toShortString());
            } else {
                sendFailure(messageId, "Block interaction had no effect");
            }

        } catch (Exception e) {
            LOGGER.error("Error interacting with block", e);
            sendFailure(messageId, "Error: " + e.getMessage());
        } finally {
            if (command.getSneak() != wasSneaking) {
                player.setShiftKeyDown(wasSneaking);
            }
        }
    }

    // Eye position a query is traced from: its own from_position when set (centered on the block
    // in X/Z), otherwise the supplied player origin. Sneak selects the crouching eye height.
    private Vec3 reachEyePosition(LocalPlayer player, Vec3 origin, World.CanReachBlockCommand query) {
        Common.BlockPos from = query.hasFromPosition() ? query.getFromPosition() : null;
        double baseX = from != null ? from.getX() + 0.5 : origin.x;
        double baseY = from != null ? from.getY() : origin.y;
        double baseZ = from != null ? from.getZ() + 0.5 : origin.z;
        Pose pose = query.getSneak() ? Pose.CROUCHING : Pose.STANDING;
        return new Vec3(baseX, baseY + player.getEyeHeight(pose), baseZ);
    }

    private boolean evaluateReach(ClientLevel level, LocalPlayer player, Vec3 origin,
                                  double reachDistance, World.CanReachBlockCommand query) {
        Common.BlockPos protoPos = query.getPosition();
        BlockPos blockPos = new BlockPos(protoPos.getX(), protoPos.getY(), protoPos.getZ());
        try {
            Vec3 eyePos = reachEyePosition(player, origin, query);
            int faceOrdinal = query.getFace().getNumber();
            if (faceOrdinal == 0) { // AUTO - check all faces
                return rayTraceBlock(level, player, eyePos, blockPos, reachDistance).isPresent();
            }
            return rayTraceBlockFace(level, player, eyePos, blockPos, reachDistance, faceOrdinal).isPresent();
        } catch (Exception e) {
            LOGGER.error("Error checking reachability at {}", blockPos.toShortString(), e);
            return false;
        }
    }

    public void handleCanReachBlocks(String messageId, World.CanReachBlocksCommand command) {
        final int count = command.getQueriesCount();
        if (count == 0) {
            sendCanReachBlocksResponse(messageId, new boolean[0], 0);
            return;
        }

        LocalPlayer player = client.player;
        ClientLevel level = client.level;
        if (player == null || level == null) {
            sendCanReachBlocksResponse(messageId, new boolean[0], 0);
            return;
        }

        Vec3 origin = new Vec3(player.getX(), player.getY(), player.getZ());

        double reachDistance;
        try {
            reachDistance = VersionCompat.getBlockReachDistance(player);
        } catch (Exception e) {
            LOGGER.error("Could not determine block reach distance", e);
            sendCanReachBlocksResponse(messageId, new boolean[0], 0);
            return;
        }

        boolean[] results = new boolean[count];
        List<World.CanReachBlockCommand> queries = command.getQueriesList();
        for (int i = 0; i < count; i++) {
            results[i] = evaluateReach(level, player, origin, reachDistance, queries.get(i));
        }

        sendCanReachBlocksResponse(messageId, results, count);
    }

    private Optional<BlockHitResult> rayTraceBlock(ClientLevel level, LocalPlayer player, Vec3 eyePos, BlockPos blockPos, double reachDistance) {
        VoxelShape shape = level.getBlockState(blockPos).getShape(level, blockPos);
        if (shape.isEmpty()) return Optional.empty();
        AABB aabb = shape.bounds();
        for (Direction face : Direction.values()) {
            for (Vec3 target : BlockFaceUtil.faceCandidates(blockPos, face, aabb)) {
                if (eyePos.distanceTo(target) > reachDistance) continue;
                Vec3 end = BlockFaceUtil.extendRay(eyePos, target);
                BlockHitResult hit = level.clip(new ClipContext(
                    eyePos, end,
                    ClipContext.Block.OUTLINE,
                    ClipContext.Fluid.NONE,
                    player
                ));
                if (hit.getType() == HitResult.Type.BLOCK && hit.getBlockPos().equals(blockPos)) {
                    return Optional.of(hit);
                }
            }
        }
        return Optional.empty();
    }

    private Optional<BlockHitResult> rayTraceBlockFace(ClientLevel level, LocalPlayer player, Vec3 eyePos, BlockPos blockPos, double reachDistance, int faceOrdinal) {
        Direction face = BlockFaceUtil.faceFromOrdinal(faceOrdinal);
        if (face == null) return Optional.empty();
        VoxelShape shape = level.getBlockState(blockPos).getShape(level, blockPos);
        if (shape.isEmpty()) return Optional.empty();
        AABB aabb = shape.bounds();
        for (Vec3 target : BlockFaceUtil.faceCandidates(blockPos, face, aabb)) {
            if (eyePos.distanceTo(target) > reachDistance) continue;
            Vec3 end = BlockFaceUtil.extendRay(eyePos, target);
            BlockHitResult hit = level.clip(new ClipContext(
                eyePos, end,
                ClipContext.Block.OUTLINE,
                ClipContext.Fluid.NONE,
                player
            ));
            if (hit.getType() == HitResult.Type.BLOCK && hit.getBlockPos().equals(blockPos) && hit.getDirection() == face) {
                return Optional.of(hit);
            }
        }
        return Optional.empty();
    }

    private void sendCanReachBlocksResponse(String messageId, boolean[] reachable, int count) {
        World.CanReachBlocksResponse.Builder response = World.CanReachBlocksResponse.newBuilder()
            .setRequestId(messageId);
        for (int i = 0; i < count; i++) {
            response.addReachable(reachable[i]);
        }
        Protocol.ClientToManagerMessage msg = Protocol.ClientToManagerMessage.newBuilder()
            .setMessageId(UUID.randomUUID().toString())
            .setTimestamp(System.currentTimeMillis())
            .setCanReachBlocksResponse(response.build())
            .build();
        connection.sendMessage(msg);
    }
}
