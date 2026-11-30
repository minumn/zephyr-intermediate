#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>

LOG_MODULE_REGISTER(demo, LOG_LEVEL_DBG);

#define STACK_SIZE        2048
#define SENSOR_PERIOD_MS   100
#define LOGGER_WORK_MS      80

/* ================================================================== */
/*  Channel message                                                   */
/* ================================================================== */

struct sensor_data {
    int32_t temperature_mc;
    uint32_t timestamp_ms;
    uint32_t seq;
};

static void display_listener_cb(const struct zbus_channel *chan);

/* ================================================================== */
/*  Observers                                                         */
/* ================================================================== */

/* Listener: callback runs synchronously in the publisher's thread. */
ZBUS_LISTENER_DEFINE(display_lis, display_listener_cb);

/* Subscriber: gets channel notifications in a queue, handled by its own thread. */
ZBUS_SUBSCRIBER_DEFINE(logger_sub, 4);

/* ================================================================== */
/*  Channel                                                           */
/* ================================================================== */

ZBUS_CHAN_DEFINE(sensor_chan, struct sensor_data,
                 NULL, NULL,
                 ZBUS_OBSERVERS(display_lis, logger_sub),
                 ZBUS_MSG_INIT(0));

/* ================================================================== */
/*  Listener - fast display update                                    */
/* ================================================================== */

static void display_listener_cb(const struct zbus_channel *chan)
{
    /* Channel is locked during the callback, so reading in place is safe. */
    const struct sensor_data *msg = zbus_chan_const_msg(chan);

    /* Runs in publisher context: keep it short, never block. */
    LOG_INF("[DISPLAY] seq=%u temp=%d.%03d C",
            msg->seq,
            msg->temperature_mc / 1000,
            msg->temperature_mc % 1000);
}

/* ================================================================== */
/*  Publisher - simulated sensor                                      */
/* ================================================================== */

static void sensor_thread_fn(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    struct sensor_data data = { 0 };

    while (true) {
        /* Simulated temperature: ramps 22.000 C .. 25.900 C and wraps. */
        data.temperature_mc = 22000 + (int32_t)(data.seq % 40) * 100;
        data.timestamp_ms = k_uptime_get_32();

        int ret = zbus_chan_pub(&sensor_chan, &data, K_MSEC(SENSOR_PERIOD_MS));
        if (ret != 0) {
            LOG_WRN("[SENSOR] publish failed seq=%u ret=%d", data.seq, ret);
        }

        data.seq++;
        k_msleep(SENSOR_PERIOD_MS);
    }
}

/* ================================================================== */
/*  Subscriber - slower logging                                       */
/* ================================================================== */

static void logger_thread_fn(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    const struct zbus_channel *chan;
    struct sensor_data msg;

    while (zbus_sub_wait(&logger_sub, &chan, K_FOREVER) == 0) {
        if (chan != &sensor_chan) {
            continue;
        }

        /* Only a channel reference was queued; read the current value. */
        if (zbus_chan_read(chan, &msg, K_MSEC(10)) != 0) {
            continue;
        }

        LOG_INF("[LOGGER] seq=%u temp=%d mC latency=%u ms",
                msg.seq,
                msg.temperature_mc,
                k_uptime_get_32() - msg.timestamp_ms);

        /* Simulate slow work, e.g. writing to flash. Allowed here, not in a listener. */
        k_msleep(LOGGER_WORK_MS);
    }
}

/* ================================================================== */
/*  Threads                                                           */
/* ================================================================== */

/* Logger has lower priority (higher number) than the sensor. */
K_THREAD_DEFINE(sensor_thread, STACK_SIZE, sensor_thread_fn,
                NULL, NULL, NULL, 5, 0, 0);

K_THREAD_DEFINE(logger_thread, STACK_SIZE, logger_thread_fn,
                NULL, NULL, NULL, 7, 0, 0);

int main(void)
{
    LOG_INF("=== Zbus: sensor channel, display listener, logger subscriber ===");
    return 0;
}
