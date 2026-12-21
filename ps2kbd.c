#include <linux/module.h>
#include <linux/serio.h>
#include <linux/slab.h>

#define DRIVER_DESC "PS/2 keyboard driver"

MODULE_AUTHOR("Abraham Thomas");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL");

struct ps2kbd {
    struct serio *serio;
};

static irqreturn_t ps2kbd_interrupt(struct serio *serio, unsigned char data, unsigned int flags) {
    return IRQ_NONE;
}

static int ps2kbd_connect(struct serio *serio, struct serio_driver *drv) {
    struct ps2kbd *ps2kbd = kzalloc(sizeof(*ps2kbd), GFP_KERNEL);
    if (!ps2kbd) {
        return -ENOMEM;
    }

    ps2kbd->serio = serio;
    serio_set_drvdata(serio, ps2kbd);

    int err = serio_open(serio, drv);
    if (err) {
        serio_set_drvdata(serio, NULL);
        kfree(ps2kbd);
        return err;
    }

    return 0;
}

static void ps2kbd_disconnect(struct serio *serio) {
    struct ps2kbd *ps2kbd = serio_get_drvdata(serio);
    
    serio_close(serio);
    serio_set_drvdata(serio, NULL);
    kfree(ps2kbd);
}

static const struct serio_device_id ps2kbd_serio_ids[] = {
    {
        .type = SERIO_8042_XL,
        .proto = SERIO_ANY,
        .id = SERIO_ANY,
        .extra = SERIO_ANY
    },
    { 0 }
};

MODULE_DEVICE_TABLE(serio, ps2kbd_serio_ids);

static struct serio_driver ps2kbd_drv = {
    .driver = {
        .name = "ps2kbd"
    },
    .description = DRIVER_DESC,
    .id_table = ps2kbd_serio_ids,
    .manual_bind = true,
    .interrupt = ps2kbd_interrupt,
    .connect = ps2kbd_connect,
    .disconnect = ps2kbd_disconnect
};

module_serio_driver(ps2kbd_drv);
