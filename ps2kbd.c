#include <linux/array_size.h>
#include <linux/bitmap.h>
#include <linux/container_of.h>
#include <linux/input.h>
#include <linux/libps2.h>
#include <linux/module.h>
#include <linux/serio.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>

#define DRIVER_DESC "PS/2 keyboard driver"

MODULE_AUTHOR("Abraham Thomas");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL");

static const unsigned short ps2kbd_set1_keycode[256] = {
    0, KEY_ESC, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6,
    KEY_7, KEY_8, KEY_9, KEY_0, KEY_MINUS, KEY_EQUAL, KEY_BACKSPACE, KEY_TAB,
    KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I,
    KEY_O, KEY_P, KEY_LEFTBRACE, KEY_RIGHTBRACE, KEY_ENTER, KEY_LEFTCTRL, KEY_A, KEY_S,
    KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L, KEY_SEMICOLON,
    KEY_APOSTROPHE, KEY_GRAVE, KEY_LEFTSHIFT, KEY_BACKSLASH, KEY_Z, KEY_X, KEY_C, KEY_V,
    KEY_B, KEY_N, KEY_M, KEY_COMMA, KEY_DOT, KEY_SLASH, KEY_RIGHTSHIFT, KEY_KPASTERISK,
    KEY_LEFTALT, KEY_SPACE, KEY_CAPSLOCK, KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, 
    KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_NUMLOCK, KEY_SCROLLLOCK, KEY_KP7,
    KEY_KP8, KEY_KP9, KEY_KPMINUS, KEY_KP4, KEY_KP5, KEY_KP6, KEY_KPPLUS, KEY_KP1,
    KEY_KP2, KEY_KP3, KEY_KP0, KEY_KPDOT, 0, 0, 0, KEY_F11, 
    KEY_F12,
    [0x90] = KEY_PREVIOUSSONG,
    [0x99] = KEY_NEXTSONG,
    [0x9C] = KEY_KPENTER, KEY_RIGHTCTRL,
    [0xA0] = KEY_MUTE, KEY_CALC, KEY_PLAYPAUSE, 0, KEY_STOPCD,
    [0xAE] = KEY_VOLUMEDOWN,
    [0xB0] = KEY_VOLUMEUP, 0, KEY_HOMEPAGE, 0, 0, KEY_KPSLASH,
             0, KEY_SYSRQ, KEY_RIGHTALT,
    [0xC7] = KEY_HOME, KEY_UP, KEY_PAGEUP, 0, KEY_LEFT, 0, KEY_RIGHT,
             0, KEY_END, KEY_DOWN, KEY_PAGEDOWN, KEY_INSERT, KEY_DELETE,
    [0xDB] = KEY_LEFTMETA, KEY_RIGHTMETA, KEY_COMPOSE, KEY_POWER, KEY_SLEEP,
    [0xE3] = KEY_WAKEUP, 0, KEY_SEARCH, KEY_BOOKMARKS, KEY_REFRESH, KEY_STOP, 
             KEY_FORWARD, KEY_BACK, KEY_COMPUTER, KEY_MAIL, KEY_MEDIA
};

static const unsigned char ps2kbd_pause_set1_seq[] = {
    0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5
};

struct ps2kbd {
    struct ps2dev ps2dev;
    struct input_dev *dev;
    bool extended;
    unsigned char pause_pos;
    struct work_struct led_work;
    struct work_struct repeat_work;
};

static irqreturn_t ps2kbd_interrupt(struct serio *serio, unsigned char data, unsigned int flags) {
    struct ps2dev *ps2dev = serio_get_drvdata(serio);
    struct ps2kbd *ps2kbd = container_of_const(ps2dev, struct ps2kbd, ps2dev);

    struct input_dev *input_dev = ps2kbd->dev;

    if (flags || data == 0xFF) {
        ps2kbd->extended = false;
        ps2kbd->pause_pos = 0;

        unsigned long key;
        for_each_set_bit(key, input_dev->keybit, KEY_CNT) {
            input_report_key(input_dev, key, 0);
        }

        input_sync(input_dev);

        return IRQ_HANDLED;
    }

    if (ps2kbd->pause_pos) {
        if (data != ps2kbd_pause_set1_seq[ps2kbd->pause_pos]) {
            ps2kbd->pause_pos = 0;
        } else if (++ps2kbd->pause_pos == ARRAY_SIZE(ps2kbd_pause_set1_seq)) {
            ps2kbd->pause_pos = 0;

            input_report_key(input_dev, KEY_PAUSE, 1);
            input_sync(input_dev);
            input_report_key(input_dev, KEY_PAUSE, 0);
            input_sync(input_dev);
        }

        return IRQ_HANDLED;
    }

    if (data == 0xE1) {
        ps2kbd->extended = false;
        ps2kbd->pause_pos = 1;
        return IRQ_HANDLED;
    }

    if (data == 0xE0) {
        ps2kbd->extended = true;
        return IRQ_HANDLED;
    }

    unsigned short keycode = ps2kbd_set1_keycode[(data & 0x7F) | (ps2kbd->extended ? 0x80 : 0)];

    ps2kbd->extended = false;

    if (keycode != KEY_RESERVED) {
        int value = !(data & 0x80);

        if (value && test_bit(keycode, input_dev->key)) {
            value = 2;
        }

        input_event(input_dev, EV_KEY, keycode, value);
        input_sync(input_dev);
    }

    return IRQ_HANDLED;
}

static enum ps2_disposition ps2kbd_pre_receive(struct ps2dev *ps2dev, unsigned char data, unsigned int flags) {
    if (flags) {
        ps2kbd_interrupt(ps2dev->serio, data, flags);
        return PS2_ERROR;
    }

    return PS2_PROCESS;
}

static void ps2kbd_receive(struct ps2dev *ps2dev, unsigned char data) {
    ps2kbd_interrupt(ps2dev->serio, data, 0);
}

static void ps2kbd_led_work(struct work_struct *work) {
    struct ps2kbd *ps2kbd = container_of_const(work, struct ps2kbd, led_work);
    struct input_dev *input_dev = ps2kbd->dev;

    unsigned char leds = (test_bit(LED_SCROLLL, input_dev->led) ? 0x01 : 0) |
                         (test_bit(LED_NUML, input_dev->led) ? 0x02 : 0) |
                         (test_bit(LED_CAPSL, input_dev->led) ? 0x04 : 0);
    
    int err = ps2_command(&ps2kbd->ps2dev, &leds, 0x10ED);
    if (err) {
        dev_warn(&input_dev->dev, "Failed to update keyboard LED: %d\n", err);
    }
}

static void ps2kbd_repeat_work(struct work_struct *work) {
    struct ps2kbd *ps2kbd = container_of_const(work, struct ps2kbd, repeat_work);
    struct input_dev *input_dev = ps2kbd->dev;

    static const unsigned short periods[] = {
        33, 37, 42, 46, 50, 54, 58, 63,
        67, 75, 83, 92, 100, 109, 116, 125,
        133, 149, 167, 182, 200, 217, 232, 250,
        270, 303, 333, 370, 400, 435, 470, 500
    };

    static const unsigned short delays[] = {
        250, 500, 750, 1000
    };

    unsigned int rate = 0, delay = 0;

    spin_lock_irq(&input_dev->event_lock);

    while (rate < ARRAY_SIZE(periods) - 1 && periods[rate] < input_dev->rep[REP_PERIOD]) {
        rate++;
    }

    while (delay < ARRAY_SIZE(delays) - 1 && delays[delay] < input_dev->rep[REP_DELAY]) {
        delay++;
    }

    input_dev->rep[REP_PERIOD] = periods[rate];
    input_dev->rep[REP_DELAY] = delays[delay];

    spin_unlock_irq(&input_dev->event_lock);

    unsigned char param = rate | (delay << 5);

    int err = ps2_command(&ps2kbd->ps2dev, &param, 0x10F3);
    if (err) {
        dev_warn(&input_dev->dev, "Failed to set keyboard repeat parameters: %d\n", err);
    }
}

static int ps2kbd_event(struct input_dev *input_dev, unsigned int type, unsigned int code, int value) {
    struct ps2kbd *ps2kbd = input_get_drvdata(input_dev);

    if (type ==  EV_LED) {
        schedule_work(&ps2kbd->led_work);
    } else if (type == EV_REP) {
        schedule_work(&ps2kbd->repeat_work);
    } else {
        return -EINVAL;
    }

    return 0;
}

static int ps2kbd_connect(struct serio *serio, struct serio_driver *drv) {
    struct ps2kbd *ps2kbd = kzalloc(sizeof(*ps2kbd), GFP_KERNEL);
    struct input_dev *input_dev = input_allocate_device();

    if (!ps2kbd || !input_dev) {
        input_free_device(input_dev);
        kfree(ps2kbd);
        return -ENOMEM;
    }

    ps2kbd->dev = input_dev;

    input_dev->name = "PS/2 keyboard";
    input_dev->phys = serio->phys;
    input_dev->id.bustype = BUS_I8042;
    input_dev->dev.parent = &serio->dev;

    for (int i = 0; i < ARRAY_SIZE(ps2kbd_set1_keycode); i++) {
        if (ps2kbd_set1_keycode[i] != KEY_RESERVED) {
            input_set_capability(input_dev, EV_KEY, ps2kbd_set1_keycode[i]);
        }
    }

    input_set_capability(input_dev, EV_KEY, KEY_PAUSE);

    if (serio->write) {
        INIT_WORK(&ps2kbd->led_work, ps2kbd_led_work);
        disable_work(&ps2kbd->led_work);

        INIT_WORK(&ps2kbd->repeat_work, ps2kbd_repeat_work);
        disable_work(&ps2kbd->repeat_work);

        __set_bit(EV_REP, input_dev->evbit);

        input_dev->rep[REP_DELAY] = 250;
        input_dev->rep[REP_PERIOD] = 33;

        input_set_drvdata(input_dev, ps2kbd);
        input_dev->event = ps2kbd_event;

        input_set_capability(input_dev, EV_LED, LED_SCROLLL);
        input_set_capability(input_dev, EV_LED, LED_NUML);
        input_set_capability(input_dev, EV_LED, LED_CAPSL);
    }

    int err = input_register_device(input_dev);
    if (err) {
        input_free_device(input_dev);
        kfree(ps2kbd);
        return err;
    }

    ps2_init(&ps2kbd->ps2dev, serio, ps2kbd_pre_receive, ps2kbd_receive);

    err = serio_open(serio, drv);
    if (err) {
        serio_set_drvdata(serio, NULL);
        input_unregister_device(input_dev);
        kfree(ps2kbd);
        return err;
    }

    if (serio->write) {
        err = ps2_command(&ps2kbd->ps2dev, NULL, 0xF4);
        if (err) {
            dev_warn(&serio->dev, "Failed to enable keyboard scanning: %d\n", err);
        }

        enable_work(&ps2kbd->led_work);
        schedule_work(&ps2kbd->led_work);

        enable_work(&ps2kbd->repeat_work);
        schedule_work(&ps2kbd->repeat_work);
    }

    return 0;
}

static int ps2kbd_reconnect(struct serio *serio) {
    struct ps2dev *ps2dev = serio_get_drvdata(serio);
    struct ps2kbd *ps2kbd = container_of_const(ps2dev, struct ps2kbd, ps2dev);

    serio_pause_rx(serio);
    ps2kbd->extended = false;
    ps2kbd->pause_pos = 0;
    serio_continue_rx(serio);

    input_reset_device(ps2kbd->dev);

    if (serio->write) {
        int err = ps2_command(ps2dev, NULL, 0xF4);
        if (err) {
            return err;
        }
    }

    return 0;
}

static void ps2kbd_disconnect(struct serio *serio) {
    struct ps2dev *ps2dev = serio_get_drvdata(serio);
    struct ps2kbd *ps2kbd = container_of_const(ps2dev, struct ps2kbd, ps2dev);
    
    if (serio->write) {
        disable_work_sync(&ps2kbd->led_work);
        disable_work_sync(&ps2kbd->repeat_work);
    }

    serio_close(serio);
    serio_set_drvdata(serio, NULL);
    input_unregister_device(ps2kbd->dev);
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
    .interrupt = ps2_interrupt,
    .connect = ps2kbd_connect,
    .reconnect = ps2kbd_reconnect,
    .disconnect = ps2kbd_disconnect
};

module_serio_driver(ps2kbd_drv);
