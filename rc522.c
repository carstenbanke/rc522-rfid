#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/spi/spi.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/string.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Carsten");
MODULE_DESCRIPTION("RC522 RFID Kernel Treiber");

#define DEVICE_NAME "rc522"

/* RC522 Register */
#define CommandReg      0x01
#define ComIEnReg       0x02
#define DivIrqReg       0x05
#define ComIrqReg       0x04
#define ErrorReg        0x06
#define Status2Reg      0x08
#define FIFODataReg     0x09
#define FIFOLevelReg    0x0A
#define BitFramingReg   0x0D
#define ModeReg         0x11
#define TxControlReg    0x14
#define TxASKReg        0x15
#define CRCResultRegH   0x21
#define CRCResultRegL   0x22
#define TModeReg        0x2A
#define TPrescalerReg   0x2B
#define TReloadRegH     0x2C
#define TReloadRegL     0x2D
#define VersionReg      0x37

/* RC522 Kommandos */
#define PCD_IDLE        0x00
#define PCD_CALCCRC     0x03
#define PCD_AUTHENT     0x0E
#define PCD_TRANSCEIVE  0x0C
#define PCD_RESETPHASE  0x0F

/* PICC Kommandos */
#define PICC_REQIDL     0x26
#define PICC_HALT_CMD   0x50
#define PICC_AUTHKEYA   0x60
#define PICC_READ       0x30
#define PICC_WRITE      0xA0

/* Kommando-Typen für das Interface */
#define CMD_UID         0
#define CMD_READ        1
#define CMD_WRITE       2

static struct spi_device *rc522_spi;
static int major_number;
static struct class *rc522_class;
static DEFINE_MUTEX(rc522_mutex);

/* Aktueller Befehl (gesetzt per dev_write) */
static int cmd_type  = CMD_UID;
static u8  cmd_block = 1;
static u8  cmd_data[16];

/* ------------------------------------------------------------------ */
/* SPI Hilfsfunktionen                                                  */
/* ------------------------------------------------------------------ */

static void rc522_reg_write(u8 reg, u8 val)
{
    u8 buf[2];
    buf[0] = (reg << 1) & 0x7E;
    buf[1] = val;
    spi_write(rc522_spi, buf, 2);
}

static u8 rc522_reg_read(u8 reg)
{
    u8 addr = ((reg << 1) & 0x7E) | 0x80;
    u8 val = 0;
    spi_write_then_read(rc522_spi, &addr, 1, &val, 1);
    return val;
}

/* ------------------------------------------------------------------ */
/* RC522 Hardware                                                        */
/* ------------------------------------------------------------------ */

static void rc522_init_device(void)
{
    u8 val;

    rc522_reg_write(CommandReg,    PCD_RESETPHASE);
    msleep(50);

    rc522_reg_write(TModeReg,      0x8D);
    rc522_reg_write(TPrescalerReg, 0x3E);
    rc522_reg_write(TReloadRegL,   0x1E);
    rc522_reg_write(TReloadRegH,   0x00);
    rc522_reg_write(TxASKReg,      0x40);
    rc522_reg_write(ModeReg,       0x3D);

    val = rc522_reg_read(TxControlReg);
    if (!(val & 0x03))
        rc522_reg_write(TxControlReg, val | 0x03);

    printk(KERN_INFO "rc522: Initialisiert, Version: 0x%02X\n",
           rc522_reg_read(VersionReg));
}

static int rc522_calc_crc(u8 *data, int len, u8 *result)
{
    int i;
    u8 irq;

    rc522_reg_write(CommandReg,   PCD_IDLE);
    rc522_reg_write(DivIrqReg,    0x04);
    rc522_reg_write(FIFOLevelReg, 0x80);

    for (i = 0; i < len; i++)
        rc522_reg_write(FIFODataReg, data[i]);

    rc522_reg_write(CommandReg, PCD_CALCCRC);

    for (i = 0; i < 50; i++) {
        irq = rc522_reg_read(DivIrqReg);
        if (irq & 0x04) break;
        udelay(1000);
    }
    rc522_reg_write(CommandReg, PCD_IDLE);

    if (!(irq & 0x04))
        return 0;

    result[0] = rc522_reg_read(CRCResultRegL);
    result[1] = rc522_reg_read(CRCResultRegH);
    return 1;
}

static int rc522_transceive(u8 *send, int slen, u8 *recv, int *rlen)
{
    int i;
    u8 irq, err;

    rc522_reg_write(CommandReg,   PCD_IDLE);
    rc522_reg_write(ComIrqReg,    0x7F);
    rc522_reg_write(FIFOLevelReg, 0x80);
    rc522_reg_write(ComIEnReg,    0x77);

    for (i = 0; i < slen; i++)
        rc522_reg_write(FIFODataReg, send[i]);

    rc522_reg_write(BitFramingReg, 0x00);
    rc522_reg_write(CommandReg,    PCD_TRANSCEIVE);
    rc522_reg_write(BitFramingReg, 0x80);

    for (i = 0; i < 40; i++) {
        irq = rc522_reg_read(ComIrqReg);
        if (irq & 0x30) break;
        if (irq & 0x01) break;
        udelay(1000);
    }
    rc522_reg_write(BitFramingReg, 0x00);
    rc522_reg_write(CommandReg,    PCD_IDLE);

    err = rc522_reg_read(ErrorReg);
    *rlen = rc522_reg_read(FIFOLevelReg);

    if (err & 0x1B)
        return 0;

    for (i = 0; i < *rlen && i < 18; i++)
        recv[i] = rc522_reg_read(FIFODataReg);

    return 1;
}

static int rc522_request(void)
{
    int i;
    u8 irq, err;
    int rlen;

    rc522_reg_write(CommandReg,    PCD_IDLE);
    rc522_reg_write(ComIrqReg,     0x7F);
    rc522_reg_write(FIFOLevelReg,  0x80);
    rc522_reg_write(ComIEnReg,     0x77);

    rc522_reg_write(FIFODataReg,   0x52);  /* WUPA: weckt IDLE und HALT */
    rc522_reg_write(BitFramingReg, 0x07);
    rc522_reg_write(CommandReg,    PCD_TRANSCEIVE);
    rc522_reg_write(BitFramingReg, 0x87);

    for (i = 0; i < 25; i++) {
        irq = rc522_reg_read(ComIrqReg);
        if (irq & 0x30) break;
        if (irq & 0x01) break;
        udelay(1000);
    }
    rc522_reg_write(BitFramingReg, 0x00);
    rc522_reg_write(CommandReg,    PCD_IDLE);

    err = rc522_reg_read(ErrorReg);
    rlen = rc522_reg_read(FIFOLevelReg);

    return !(err & 0x1B) && rlen > 0;
}

static int rc522_anticoll(u8 *uid)
{
    u8 send[2] = {0x93, 0x20};
    u8 recv[5];
    int rlen;

    if (!rc522_transceive(send, 2, recv, &rlen))
        return 0;
    if (rlen < 5)
        return 0;
    if ((recv[0] ^ recv[1] ^ recv[2] ^ recv[3]) != recv[4]) {
        printk(KERN_WARNING "rc522: BCC-Fehler\n");
        return 0;
    }

    memcpy(uid, recv, 4);
    return 1;
}

static int rc522_select(u8 *uid)
{
    u8 buf[9];
    u8 recv[4];
    int rlen;

    buf[0] = 0x93;
    buf[1] = 0x70;
    memcpy(&buf[2], uid, 4);
    buf[6] = uid[0] ^ uid[1] ^ uid[2] ^ uid[3];

    if (!rc522_calc_crc(buf, 7, &buf[7]))
        return 0;

    return rc522_transceive(buf, 9, recv, &rlen);
}

static int rc522_authenticate(u8 block, u8 *key, u8 *uid)
{
    int i;
    u8 irq;

    rc522_reg_write(CommandReg,   PCD_IDLE);
    rc522_reg_write(ComIrqReg,    0x7F);
    rc522_reg_write(FIFOLevelReg, 0x80);
    rc522_reg_write(ComIEnReg,    0x77);

    rc522_reg_write(FIFODataReg, PICC_AUTHKEYA);
    rc522_reg_write(FIFODataReg, block);
    for (i = 0; i < 6; i++)
        rc522_reg_write(FIFODataReg, key[i]);
    for (i = 0; i < 4; i++)
        rc522_reg_write(FIFODataReg, uid[i]);

    rc522_reg_write(CommandReg, PCD_AUTHENT);

    for (i = 0; i < 25; i++) {
        irq = rc522_reg_read(ComIrqReg);
        if (irq & 0x10) break;
        if (irq & 0x01) break;
        udelay(1000);
    }

    return (rc522_reg_read(Status2Reg) & 0x08) != 0;
}

static int rc522_read_block(u8 block, u8 *data)
{
    u8 buf[4], recv[18];
    int rlen;

    buf[0] = PICC_READ;
    buf[1] = block;
    if (!rc522_calc_crc(buf, 2, &buf[2]))
        return 0;

    if (!rc522_transceive(buf, 4, recv, &rlen))
        return 0;
    if (rlen < 16)
        return 0;

    memcpy(data, recv, 16);
    return 1;
}

static int rc522_write_block(u8 block, u8 *data)
{
    u8 buf[18], recv[2];
    int rlen;

    /* Schritt 1: WRITE-Kommando + Block-Adresse */
    buf[0] = PICC_WRITE;
    buf[1] = block;
    if (!rc522_calc_crc(buf, 2, &buf[2]))
        return 0;

    if (!rc522_transceive(buf, 4, recv, &rlen))
        return 0;
    if (rlen < 1 || recv[0] != 0x0A)   /* ACK erwartet */
        return 0;

    /* Schritt 2: 16 Byte Daten + CRC */
    memcpy(buf, data, 16);
    if (!rc522_calc_crc(buf, 16, &buf[16]))
        return 0;

    if (!rc522_transceive(buf, 18, recv, &rlen))
        return 0;

    return rlen >= 1 && recv[0] == 0x0A;
}

static void rc522_halt(void)
{
    u8 buf[4], recv[2];
    int rlen;

    buf[0] = PICC_HALT_CMD;
    buf[1] = 0x00;
    if (rc522_calc_crc(buf, 2, &buf[2]))
        rc522_transceive(buf, 4, recv, &rlen);

    rc522_reg_write(Status2Reg, 0x00);
}

/* ------------------------------------------------------------------ */
/* Karte aktivieren: REQA + ANTICOLL + SELECT                           */
/* ------------------------------------------------------------------ */

static int rc522_activate(u8 *uid)
{
    if (!rc522_request())
        return 0;
    if (!rc522_anticoll(uid))
        return 0;
    if (!rc522_select(uid))
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* /dev/rc522 Interface                                                  */
/* ------------------------------------------------------------------ */

/* Schreiben: Befehl setzen
 *   "UID"                              -> UID lesen
 *   "READ <block>"                     -> Block lesen
 *   "WRITE <block> <32 Hex-Zeichen>"   -> Block schreiben
 */
static ssize_t dev_write(struct file *filep, const char __user *ubuf,
                         size_t len, loff_t *offset)
{
    char buf[64];
    unsigned int block, i;
    char hexbuf[33];

    if (len == 0 || len >= sizeof(buf))
        return -EINVAL;

    if (copy_from_user(buf, ubuf, len))
        return -EFAULT;

    buf[len] = '\0';

    mutex_lock(&rc522_mutex);

    if (strncmp(buf, "UID", 3) == 0) {
        cmd_type = CMD_UID;

    } else if (sscanf(buf, "READ %u", &block) == 1) {
        if (block == 0 || block % 4 == 3 || block > 63) {
            mutex_unlock(&rc522_mutex);
            return -EINVAL;
        }
        cmd_type  = CMD_READ;
        cmd_block = (u8)block;

    } else if (sscanf(buf, "WRITE %u %32s", &block, hexbuf) == 2) {
        if (block == 0 || block % 4 == 3 || block > 63) {
            mutex_unlock(&rc522_mutex);
            return -EINVAL;
        }
        if (strlen(hexbuf) != 32) {
            mutex_unlock(&rc522_mutex);
            return -EINVAL;
        }
        for (i = 0; i < 16; i++) {
            unsigned int byte;
            if (sscanf(hexbuf + i * 2, "%02x", &byte) != 1) {
                mutex_unlock(&rc522_mutex);
                return -EINVAL;
            }
            cmd_data[i] = (u8)byte;
        }
        cmd_type  = CMD_WRITE;
        cmd_block = (u8)block;

    } else {
        mutex_unlock(&rc522_mutex);
        return -EINVAL;
    }

    mutex_unlock(&rc522_mutex);
    return len;
}

/* Lesen: Befehl ausführen */
static ssize_t dev_read(struct file *filep, char __user *ubuf,
                        size_t len, loff_t *offset)
{
    char msg[128];
    u8 uid[4], block_data[16];
    u8 key[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    int l, i, type, block;

    if (*offset > 0)
        return 0;

    mutex_lock(&rc522_mutex);
    type  = cmd_type;
    block = cmd_block;
    if (type == CMD_WRITE)
        memcpy(block_data, cmd_data, 16);
    mutex_unlock(&rc522_mutex);

    if (!rc522_activate(uid)) {
        l = snprintf(msg, sizeof(msg), "ERROR: keine Karte\n");
        goto out;
    }

    switch (type) {

    case CMD_UID:
        l = snprintf(msg, sizeof(msg), "UID: %02X:%02X:%02X:%02X\n",
                     uid[0], uid[1], uid[2], uid[3]);
        break;

    case CMD_READ:
        if (!rc522_authenticate(block, key, uid)) {
            l = snprintf(msg, sizeof(msg), "ERROR: AUTH fehlgeschlagen\n");
            break;
        }
        if (!rc522_read_block(block, block_data)) {
            l = snprintf(msg, sizeof(msg), "ERROR: READ fehlgeschlagen\n");
            break;
        }
        l = snprintf(msg, sizeof(msg), "UID: %02X:%02X:%02X:%02X  Block%d:",
                     uid[0], uid[1], uid[2], uid[3], block);
        for (i = 0; i < 16; i++)
            l += snprintf(msg + l, sizeof(msg) - l, " %02X", block_data[i]);
        l += snprintf(msg + l, sizeof(msg) - l, "\n");
        break;

    case CMD_WRITE:
        if (!rc522_authenticate(block, key, uid)) {
            l = snprintf(msg, sizeof(msg), "ERROR: AUTH fehlgeschlagen\n");
            break;
        }
        if (!rc522_write_block(block, block_data)) {
            l = snprintf(msg, sizeof(msg), "ERROR: WRITE fehlgeschlagen\n");
            break;
        }
        l = snprintf(msg, sizeof(msg), "OK: Block%d geschrieben\n", block);
        break;

    default:
        l = snprintf(msg, sizeof(msg), "ERROR: unbekannter Befehl\n");
        break;
    }

    rc522_halt();

out:
    if (copy_to_user(ubuf, msg, l))
        return -EFAULT;
    *offset = l;
    return l;
}

static struct file_operations fops = {
    .owner = THIS_MODULE,
    .read  = dev_read,
    .write = dev_write,
};

/* ------------------------------------------------------------------ */
/* SPI Probe / Remove                                                    */
/* ------------------------------------------------------------------ */

static int rc522_probe(struct spi_device *spi)
{
    rc522_spi = spi;

    spi->mode          = SPI_MODE_0;
    spi->max_speed_hz  = 1000000;
    spi->bits_per_word = 8;
    spi_setup(spi);

    rc522_init_device();

    major_number = register_chrdev(0, DEVICE_NAME, &fops);
    if (major_number < 0) {
        printk(KERN_ALERT "rc522: register_chrdev fehlgeschlagen\n");
        return major_number;
    }

    rc522_class = class_create(DEVICE_NAME);
    if (IS_ERR(rc522_class)) {
        unregister_chrdev(major_number, DEVICE_NAME);
        return PTR_ERR(rc522_class);
    }

    device_create(rc522_class, NULL, MKDEV(major_number, 0), NULL, DEVICE_NAME);

    printk(KERN_INFO "rc522: /dev/rc522 bereit\n");
    return 0;
}

static void rc522_remove(struct spi_device *spi)
{
    device_destroy(rc522_class, MKDEV(major_number, 0));
    class_destroy(rc522_class);
    unregister_chrdev(major_number, DEVICE_NAME);
    printk(KERN_INFO "rc522: Treiber entladen\n");
}

static const struct spi_device_id rc522_id[] = {
    { "rc522", 0 },
    { }
};
MODULE_DEVICE_TABLE(spi, rc522_id);

static struct spi_driver rc522_driver = {
    .driver = {
        .name  = DEVICE_NAME,
        .owner = THIS_MODULE,
    },
    .probe    = rc522_probe,
    .remove   = rc522_remove,
    .id_table = rc522_id,
};

static int __init rc522_init(void)
{
    return spi_register_driver(&rc522_driver);
}

static void __exit rc522_exit(void)
{
    spi_unregister_driver(&rc522_driver);
}

module_init(rc522_init);
module_exit(rc522_exit);
