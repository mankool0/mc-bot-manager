package mankool.mcBotClient.handler.inbound;

import mankool.mcbot.protocol.Commands;
import mankool.mcbot.protocol.Common;
import mankool.mcBotClient.handler.outbound.ContainerOutbound;
import mankool.mcBotClient.handler.outbound.InventoryOutbound;
import mankool.mcBotClient.util.VersionCompat;
import net.minecraft.client.Minecraft;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.world.InteractionHand;
import mankool.mcBotClient.connection.PipeConnection;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

public class InventoryHandler extends BaseInboundHandler {
    private static final Logger LOGGER = LoggerFactory.getLogger(InventoryHandler.class);

    public InventoryHandler(Minecraft client, PipeConnection connection) {
        super(client, connection);
    }

    public void handleSwitchHotbar(String messageId, Commands.SwitchHotbarSlotCommand command) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        int slot = command.getSlot();
        if (slot < 0 || slot > 8) {
            sendFailure(messageId, "Invalid slot: " + slot + " (must be 0-8)");
            return;
        }

        try {
            VersionCompat.setSelectedSlot(player.getInventory(), slot);
            sendSuccess(messageId, "Switched to hotbar slot " + slot);
        } catch (Exception e) {
            LOGGER.error("Failed to switch hotbar slot: {}", e.getMessage());
            sendFailure(messageId, "Failed to switch slot: " + e.getMessage());
        }
    }

    public void handleUseItem(String messageId, Commands.UseItemCommand command) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        try {
            InteractionHand hand = command.getHand() == Common.Hand.OFF_HAND ? InteractionHand.OFF_HAND : InteractionHand.MAIN_HAND;

            if (client.gameMode != null) {
                client.gameMode.useItem(player, hand);
                sendSuccess(messageId, "Used item in " + hand + " hand");
            } else {
                sendFailure(messageId, "Interaction manager not available");
            }
        } catch (Exception e) {
            LOGGER.error("Failed to use item: {}", e.getMessage());
            sendFailure(messageId, "Failed to use item: " + e.getMessage());
        }
    }

    public void handleDropItem(String messageId, Commands.DropItemCommand command) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        try {
            boolean dropAll = command.getDropAll();
            boolean dropped = VersionCompat.dropSelected(client, player, dropAll);

            if (dropped) {
                sendSuccess(messageId, "Dropped item" + (dropAll ? " stack" : ""));
            } else {
                sendFailure(messageId, "No item to drop");
            }
        } catch (Exception e) {
            LOGGER.error("Failed to drop item: {}", e.getMessage());
            sendFailure(messageId, "Failed to drop item: " + e.getMessage());
        }
    }

    public void handleClickContainerSlot(String messageId, Commands.ClickContainerSlotCommand command) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        try {
            int slotIndex = command.getSlotIndex();
            int button = command.getButton();

            if (client.gameMode != null) {
                // containerMenu is never null: with nothing open it is the player's own
                // InventoryMenu (id 0), and clicking that is a supported path (2x2 crafting,
                // stack consolidation), so say where the click went instead of refusing.
                int containerId = player.containerMenu.containerId;
                String target = player.containerMenu == player.inventoryMenu ? "player inventory" : "container " + containerId;
                VersionCompat.clickContainerSlot(client.gameMode, containerId, slotIndex, button, command.getClickType(), player);
                sendSuccess(messageId, "Clicked slot " + slotIndex + " in " + target + " with button " + button + " (type: " + command.getClickType() + ")");
            } else {
                sendFailure(messageId, "Game mode not available");
            }
        } catch (Exception e) {
            LOGGER.error("Failed to click container slot: {}", e.getMessage(), e);
            sendFailure(messageId, "Failed to click slot: " + e.getMessage());
        }
    }

    public void handleCloseContainer(String messageId, Commands.CloseContainerCommand command) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        try {
            closeContainer(player);
            sendSuccess(messageId, "Closed container");
        } catch (Exception e) {
            sendFailure(messageId, "Failed to close container: " + e.getMessage());
        }
    }

    /**
     * Closes whatever menu the player has open and reports it to the manager. The server only
     * sends ClientboundContainerClosePacket for closes it initiated, so a client-side close
     * would otherwise leave ContainerOutbound (and the manager) believing the container is
     * still open until the screen change is noticed a tick later - or never, if another
     * screen replaces it within the same tick.
     */
    private static void closeContainer(LocalPlayer player) {
        // closeContainer() swaps containerMenu back to inventoryMenu, so read the id first
        int containerId = player.containerMenu.containerId;
        player.closeContainer();
        ContainerOutbound handler = ContainerOutbound.getInstance();
        if (handler != null) {
            handler.onContainerClosed(containerId);
        }
    }

    public void handleOpenInventory(String messageId, Commands.OpenInventoryCommand command) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        try {
            // Replacing only the screen would leave containerMenu pointing at the container, so
            // clicks would still go there (with the inventory screen's slot numbering) and the
            // container would keep being reported as open.
            boolean closedContainer = player.containerMenu != player.inventoryMenu;
            if (closedContainer) {
                closeContainer(player);
            }
            VersionCompat.setScreen(client, new net.minecraft.client.gui.screens.inventory.InventoryScreen(player));
            sendSuccess(messageId, closedContainer ? "Closed container and opened inventory" : "Opened inventory");
        } catch (Exception e) {
            sendFailure(messageId, "Failed to open inventory: " + e.getMessage());
        }
    }

    public void handleRequestInventoryResync(String messageId) {
        LocalPlayer player = client.player;
        if (player == null) {
            sendFailure(messageId, "Not in game");
            return;
        }

        if (player.containerMenu.containerId != 0) {
            sendFailure(messageId, "Cannot resync while a container is open");
            return;
        }

        try {
            VersionCompat.requestInventoryResync(player);
            InventoryOutbound outbound = InventoryOutbound.getInstance();
            if (outbound != null) {
                outbound.queueFullUpdate();
            }
            sendSuccess(messageId, "Inventory resync requested");
        } catch (Exception e) {
            LOGGER.error("Failed to request inventory resync: {}", e.getMessage());
            sendFailure(messageId, "Failed to request resync: " + e.getMessage());
        }
    }
}