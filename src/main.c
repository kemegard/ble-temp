#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/printk.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>

#define TEMP_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(nordic_nrf_temp)
#if !DT_NODE_EXISTS(TEMP_NODE)
#error "No nordic,nrf-temp compatible node found"
#endif

#define LED0_NODE DT_ALIAS(led0)
#define LED1_NODE DT_ALIAS(led1)
#define LED2_NODE DT_ALIAS(led2)
#define LED3_NODE DT_ALIAS(led3)

struct led_control {
const struct gpio_dt_spec *spec;
uint8_t id;
uint8_t state;
};

static const struct device *const temp_dev = DEVICE_DT_GET(TEMP_NODE);

#if DT_NODE_HAS_STATUS(LED0_NODE, okay)
static const struct gpio_dt_spec led0 = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
static struct led_control led0_ctrl = {
.spec = &led0,
.id = 0,
};
#endif
#if DT_NODE_HAS_STATUS(LED1_NODE, okay)
static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(LED1_NODE, gpios);
static struct led_control led1_ctrl = {
.spec = &led1,
.id = 1,
};
#endif
#if DT_NODE_HAS_STATUS(LED2_NODE, okay)
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(LED2_NODE, gpios);
static struct led_control led2_ctrl = {
.spec = &led2,
.id = 2,
};
#endif
#if DT_NODE_HAS_STATUS(LED3_NODE, okay)
static const struct gpio_dt_spec led3 = GPIO_DT_SPEC_GET(LED3_NODE, gpios);
static struct led_control led3_ctrl = {
.spec = &led3,
.id = 3,
};
#endif

#define BT_UUID_BLE_TEMP_SERVICE_VAL BT_UUID_128_ENCODE(0x12345678, 0x90ab, 0xcdef, 0x1234, 0x56789abc0000)
#define BT_UUID_TEMP_CHAR_VAL BT_UUID_128_ENCODE(0x12345678, 0x90ab, 0xcdef, 0x1234, 0x56789abc0001)
#define BT_UUID_LED0_CHAR_VAL BT_UUID_128_ENCODE(0x12345678, 0x90ab, 0xcdef, 0x1234, 0x56789abc0010)
#define BT_UUID_LED1_CHAR_VAL BT_UUID_128_ENCODE(0x12345678, 0x90ab, 0xcdef, 0x1234, 0x56789abc0011)
#define BT_UUID_LED2_CHAR_VAL BT_UUID_128_ENCODE(0x12345678, 0x90ab, 0xcdef, 0x1234, 0x56789abc0012)
#define BT_UUID_LED3_CHAR_VAL BT_UUID_128_ENCODE(0x12345678, 0x90ab, 0xcdef, 0x1234, 0x56789abc0013)

static struct bt_uuid_128 ble_temp_service_uuid = BT_UUID_INIT_128(BT_UUID_BLE_TEMP_SERVICE_VAL);
static struct bt_uuid_128 temp_char_uuid = BT_UUID_INIT_128(BT_UUID_TEMP_CHAR_VAL);
static struct bt_uuid_128 led0_char_uuid = BT_UUID_INIT_128(BT_UUID_LED0_CHAR_VAL);
static struct bt_uuid_128 led1_char_uuid = BT_UUID_INIT_128(BT_UUID_LED1_CHAR_VAL);
static struct bt_uuid_128 led2_char_uuid = BT_UUID_INIT_128(BT_UUID_LED2_CHAR_VAL);
static struct bt_uuid_128 led3_char_uuid = BT_UUID_INIT_128(BT_UUID_LED3_CHAR_VAL);

static int16_t temp_centi_c;
static bool temp_notify_enabled;
static struct k_work_delayable temp_work;

static ssize_t read_temp(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
 uint16_t len, uint16_t offset)
{
int16_t value = sys_cpu_to_le16(temp_centi_c);

return bt_gatt_attr_read(conn, attr, buf, len, offset, &value, sizeof(value));
}

static ssize_t read_led(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
uint16_t len, uint16_t offset)
{
const struct led_control *led = attr->user_data;

return bt_gatt_attr_read(conn, attr, buf, len, offset, &led->state, sizeof(led->state));
}

static ssize_t write_led(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
 uint16_t len, uint16_t offset, uint8_t flags)
{
struct led_control *led = attr->user_data;
const uint8_t *value = buf;
int err;

ARG_UNUSED(conn);
ARG_UNUSED(flags);

if (offset != 0U || len != sizeof(uint8_t)) {
return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
}

if (value[0] > 1U) {
return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
}

err = gpio_pin_set_dt(led->spec, value[0]);
if (err) {
return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
}

led->state = value[0];
printk("BLE LED%u -> %s\n", led->id, led->state ? "ON" : "OFF");

return len;
}

static void temp_ccc_cfg_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	temp_notify_enabled = (value == BT_GATT_CCC_NOTIFY);
}

BT_GATT_SERVICE_DEFINE(ble_temp_svc,
BT_GATT_PRIMARY_SERVICE(&ble_temp_service_uuid),
BT_GATT_CHARACTERISTIC(&temp_char_uuid.uuid,
       BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
       BT_GATT_PERM_READ, read_temp, NULL, NULL),
BT_GATT_CCC(temp_ccc_cfg_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
#if DT_NODE_HAS_STATUS(LED0_NODE, okay)
,
BT_GATT_CHARACTERISTIC(&led0_char_uuid.uuid,
       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
       BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, read_led, write_led,
       &led0_ctrl)
#endif
#if DT_NODE_HAS_STATUS(LED1_NODE, okay)
,
BT_GATT_CHARACTERISTIC(&led1_char_uuid.uuid,
       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
       BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, read_led, write_led,
       &led1_ctrl)
#endif
#if DT_NODE_HAS_STATUS(LED2_NODE, okay)
,
BT_GATT_CHARACTERISTIC(&led2_char_uuid.uuid,
       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
       BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, read_led, write_led,
       &led2_ctrl)
#endif
#if DT_NODE_HAS_STATUS(LED3_NODE, okay)
,
BT_GATT_CHARACTERISTIC(&led3_char_uuid.uuid,
       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
       BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, read_led, write_led,
       &led3_ctrl)
#endif
);

static int32_t sensor_value_to_centi_c(const struct sensor_value *value)
{
return (value->val1 * 100) + (value->val2 / 10000);
}

static void temp_work_handler(struct k_work *work)
{
struct sensor_value die_temp;
int err;
int16_t notify_temp;

ARG_UNUSED(work);

err = sensor_sample_fetch(temp_dev);
if (err == 0) {
err = sensor_channel_get(temp_dev, SENSOR_CHAN_DIE_TEMP, &die_temp);
}

if (err == 0) {
temp_centi_c = (int16_t)sensor_value_to_centi_c(&die_temp);
notify_temp = sys_cpu_to_le16(temp_centi_c);
printk("Die temp: %d.%02d C\n", temp_centi_c / 100, abs(temp_centi_c % 100));
if (temp_notify_enabled) {
(void)bt_gatt_notify(NULL, &ble_temp_svc.attrs[2], &notify_temp,
     sizeof(notify_temp));
}
} else {
printk("Temperature read failed (%d)\n", err);
}

k_work_schedule(&temp_work, K_SECONDS(2));
}

static const struct bt_data ad[] = {
BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static void connected(struct bt_conn *conn, uint8_t err)
{
	ARG_UNUSED(conn);
	if (err) {
printk("BLE connection failed (err 0x%02x)\n", err);
return;
}

printk("BLE connected\n");
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
ARG_UNUSED(conn);
printk("BLE disconnected (reason 0x%02x)\n", reason);
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
.connected = connected,
.disconnected = disconnected,
};

static int init_led(struct led_control *led)
{
if (!gpio_is_ready_dt(led->spec)) {
printk("LED%u GPIO not ready\n", led->id);
return -ENODEV;
}

if (gpio_pin_configure_dt(led->spec, GPIO_OUTPUT_INACTIVE) != 0) {
printk("LED%u init failed\n", led->id);
return -EIO;
}

led->state = 0;
return 0;
}

int main(void)
{
int err;

if (!device_is_ready(temp_dev)) {
printk("Temperature device not ready\n");
return 0;
}

#if DT_NODE_HAS_STATUS(LED0_NODE, okay)
(void)init_led(&led0_ctrl);
#endif
#if DT_NODE_HAS_STATUS(LED1_NODE, okay)
(void)init_led(&led1_ctrl);
#endif
#if DT_NODE_HAS_STATUS(LED2_NODE, okay)
(void)init_led(&led2_ctrl);
#endif
#if DT_NODE_HAS_STATUS(LED3_NODE, okay)
(void)init_led(&led3_ctrl);
#endif

err = bt_enable(NULL);
if (err != 0) {
printk("BLE init failed (%d)\n", err);
return 0;
}

err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), NULL, 0);
if (err != 0) {
printk("BLE advertising failed (%d)\n", err);
return 0;
}

printk("ble-temp started\n");
k_work_init_delayable(&temp_work, temp_work_handler);
k_work_schedule(&temp_work, K_NO_WAIT);

return 0;
}
