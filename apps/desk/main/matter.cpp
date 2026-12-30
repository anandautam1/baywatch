/*
 * Matter over Wi-Fi for Baywatch Desk (CONFIG_DESK_MATTER, milestone 2).
 *
 * The desk is a Window Covering endpoint with Lift + PositionAwareLift.
 * Matter lift: 0 % = fully open, 100 % = fully closed. The highest limit is
 * 0 % and the lowest 100 %, so an app showing "% open" rises with the desk.
 *
 * Safety (docs/desk.md):
 *   - Only the four commands move the desk, through the same mailbox and
 *     safety code as the web page (desk_move_mm / desk_stop). Attribute
 *     writes, stored attribute values and subscription restores are
 *     ignored: nothing here reacts to an attribute.
 *   - With no desk connected a move command answers Failure and changes
 *     nothing.
 *
 * Commissioning is on-network: Wi-Fi credentials come from sdkconfig.local
 * (CONFIG_DEFAULT_WIFI_SSID, set by `just desk-build matter`), CHIPoBLE is
 * off, and NimBLE belongs to the desk alone. Development test certificates.
 */
#include "matter.h"

#include <string.h>

#include "desk.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linak_move.h"
#include "sdkconfig.h"
#include "wifi.h"

#include <app-common/zap-generated/cluster-objects.h>
#include <app/CommandHandler.h>
#include <setup_payload/OnboardingCodesUtil.h>
#include <app/server/Server.h>
#include <esp_matter.h>
#include <platform/CHIPDeviceLayer.h>

using namespace esp_matter;
using namespace chip::app::Clusters;
using chip::app::ConcreteCommandPath;
using chip::Protocols::InteractionModel::Status;
using chip::TLV::TLVReader;

static const char *TAG = "matter";

static uint16_t s_wc_ep;
#if CONFIG_DESK_MATTER_CM_AS_LUX
static uint16_t s_lux_ep;
#endif

/* OperationalStatus bits: global 0-1, lift 2-3. 1 = opening, 2 = closing. */
static constexpr uint8_t k_op_opening = 0x01 | (0x01 << 2);  /* desk going up */
static constexpr uint8_t k_op_closing = 0x02 | (0x02 << 2);  /* desk going down */

/* ------------------------------------------------------------ commands */

/* No desk: answer Failure and skip the standard handler, so the target
 * attribute does not change either. */
static esp_err_t refuse(void *opaque, const ConcreteCommandPath &path)
{
    auto *handler = static_cast<chip::app::CommandHandler *>(opaque);
    if (handler) {
        handler->AddStatus(path, Status::Failure);
    }
    ESP_LOGW(TAG, "command refused: desk not connected");
    return ESP_FAIL;
}

static esp_err_t on_up_or_open(const ConcreteCommandPath &path, TLVReader &tlv, void *opaque)
{
    (void)tlv;
    desk_view_t v;
    desk_view(&v);
    return desk_move_mm(v.max_mm, "matter UpOrOpen") ? ESP_OK : refuse(opaque, path);
}

static esp_err_t on_down_or_close(const ConcreteCommandPath &path, TLVReader &tlv, void *opaque)
{
    (void)tlv;
    desk_view_t v;
    desk_view(&v);
    return desk_move_mm(v.min_mm, "matter DownOrClose") ? ESP_OK : refuse(opaque, path);
}

static esp_err_t on_stop_motion(const ConcreteCommandPath &path, TLVReader &tlv, void *opaque)
{
    (void)path;
    (void)tlv;
    (void)opaque;
    desk_stop("matter StopMotion");
    return ESP_OK;
}

static esp_err_t on_go_to_lift(const ConcreteCommandPath &path, TLVReader &tlv, void *opaque)
{
    WindowCovering::Commands::GoToLiftPercentage::DecodableType cmd;
    if (chip::app::DataModel::Decode(tlv, cmd) != CHIP_NO_ERROR || cmd.liftPercent100thsValue > 10000) {
        return ESP_OK;  /* the standard handler answers with the error; nothing moves */
    }
    desk_view_t v;
    desk_view(&v);
    const int32_t mm = linak_lift_pct100_to_mm(cmd.liftPercent100thsValue, v.min_mm, v.max_mm);
    return desk_move_mm(mm, "matter GoToLiftPercentage") ? ESP_OK : refuse(opaque, path);
}

static void hook(cluster_t *cluster, uint32_t command_id, command::callback_t cb)
{
    command_t *c = command::get(cluster, command_id, COMMAND_FLAG_ACCEPTED);
    if (c) {
        command::set_user_callback(c, cb);
    } else {
        ESP_LOGE(TAG, "command 0x%02x missing", (unsigned)command_id);
    }
}

/* ------------------------------------------------------------ callbacks */

/* Attributes never move the desk: accept every update and do nothing. */
static esp_err_t on_attribute(attribute::callback_type_t type, uint16_t endpoint_id, uint32_t cluster_id,
                              uint32_t attribute_id, esp_matter_attr_val_t *val, void *priv)
{
    (void)type; (void)endpoint_id; (void)cluster_id; (void)attribute_id; (void)val; (void)priv;
    return ESP_OK;
}

static esp_err_t on_identify(identification::callback_type_t type, uint16_t endpoint_id, uint8_t effect_id,
                             uint8_t effect_variant, void *priv)
{
    (void)endpoint_id; (void)effect_variant; (void)priv;
    ESP_LOGI(TAG, "identify (type %u, effect %u): the desk is not moved", type, effect_id);
    return ESP_OK;
}

static void on_event(const chip::DeviceLayer::ChipDeviceEvent *event, intptr_t arg)
{
    (void)arg;
    using namespace chip::DeviceLayer;
    switch (event->Type) {
    case DeviceEventType::kCommissioningComplete:
        ESP_LOGI(TAG, "commissioning complete");
        break;
    case DeviceEventType::kFailSafeTimerExpired:
        ESP_LOGW(TAG, "commissioning failed (fail-safe timer expired)");
        break;
    case DeviceEventType::kCommissioningWindowOpened:
        ESP_LOGI(TAG, "commissioning window open (on-network)");
        break;
    case DeviceEventType::kFabricRemoved:
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() == 0) {
            auto &cw = chip::Server::GetInstance().GetCommissioningWindowManager();
            if (!cw.IsCommissioningWindowOpen()) {
                cw.OpenBasicCommissioningWindow(chip::System::Clock::Seconds16(300),
                                                chip::CommissioningWindowAdvertisement::kDnssdOnly);
            }
        }
        break;
    case DeviceEventType::kInterfaceIpAddressChanged:
        ESP_LOGI(TAG, "IP address changed");
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------ position sync */

static void update_u16n(uint16_t ep, uint32_t cluster, uint32_t attr, uint16_t value)
{
    esp_matter_attr_val_t v = esp_matter_nullable_uint16(value);
    attribute::update(ep, cluster, attr, &v);
}

static void update_bitmap8(uint16_t ep, uint32_t cluster, uint32_t attr, uint8_t value)
{
    esp_matter_attr_val_t v = esp_matter_bitmap8(value);
    attribute::update(ep, cluster, attr, &v);
}

/* Height notifications -> CurrentPosition, throttled to one update per
 * 500 ms while moving; OperationalStatus while moving; Target = Current
 * when a move ends (so controllers do not wait for a target never reached). */
static void sync_task(void *arg)
{
    (void)arg;
    int last_pct = -1, last_op = -1;
    bool was_moving = false;
    TickType_t last_pos = 0;
#if CONFIG_DESK_MATTER_CM_AS_LUX
    int last_cm = -1;
    TickType_t last_lux = 0;
#endif
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        desk_view_t v;
        desk_view(&v);
        const bool ok = v.link == DESK_LINK_READY && v.have_height;
        const TickType_t now = xTaskGetTickCount();
        uint8_t op = 0;
        if (ok && v.moving) {
            op = v.target_mm > v.height_mm ? k_op_opening : k_op_closing;
        } else if (ok && v.speed != 0) {
            op = v.speed > 0 ? k_op_opening : k_op_closing;  /* the desk's own buttons */
        }
        if (op != last_op) {
            update_bitmap8(s_wc_ep, WindowCovering::Id, WindowCovering::Attributes::OperationalStatus::Id, op);
            last_op = op;
        }
        if (ok) {
            const int pct = linak_mm_to_lift_pct100(v.height_mm, v.min_mm, v.max_mm);
            const bool settled = op == 0;
            if (pct != last_pct && (settled || now - last_pos >= pdMS_TO_TICKS(500))) {
                update_u16n(s_wc_ep, WindowCovering::Id,
                            WindowCovering::Attributes::CurrentPositionLiftPercent100ths::Id, (uint16_t)pct);
                last_pct = pct;
                last_pos = now;
            }
            if (was_moving && !v.moving) {
                update_u16n(s_wc_ep, WindowCovering::Id,
                            WindowCovering::Attributes::TargetPositionLiftPercent100ths::Id, (uint16_t)pct);
            }
#if CONFIG_DESK_MATTER_CM_AS_LUX
            const int cm = (int)((v.height_mm + 5) / 10);
            if (cm != last_cm && now - last_lux >= pdMS_TO_TICKS(2000)) {
                update_u16n(s_lux_ep, IlluminanceMeasurement::Id,
                            IlluminanceMeasurement::Attributes::MeasuredValue::Id,
                            linak_cm_to_lux_measured((uint16_t)cm));
                last_cm = cm;
                last_lux = now;
            }
#endif
        }
        was_moving = ok && v.moving;
    }
}

/* ------------------------------------------------------------ start */

esp_err_t matter_start(void)
{
    node::config_t node_config;
    node_t *node = node::create(&node_config, on_attribute, on_identify);
    if (!node) {
        ESP_LOGE(TAG, "node create failed");
        return ESP_FAIL;
    }

    endpoint::window_covering::config_t wc_config;
    wc_config.window_covering.config_status = 0x01;  /* operational */
    wc_config.window_covering.feature_flags =
        cluster::window_covering::feature::lift::get_id() |
        cluster::window_covering::feature::position_aware_lift::get_id();
    endpoint_t *wc = endpoint::window_covering::create(node, &wc_config, ENDPOINT_FLAG_NONE, nullptr);
    if (!wc) {
        ESP_LOGE(TAG, "window covering endpoint failed");
        return ESP_FAIL;
    }
    s_wc_ep = endpoint::get_id(wc);
    cluster_t *cl = cluster::get(wc, WindowCovering::Id);
    hook(cl, WindowCovering::Commands::UpOrOpen::Id, on_up_or_open);
    hook(cl, WindowCovering::Commands::DownOrClose::Id, on_down_or_close);
    hook(cl, WindowCovering::Commands::StopMotion::Id, on_stop_motion);
    hook(cl, WindowCovering::Commands::GoToLiftPercentage::Id, on_go_to_lift);
    /* The position changes often while moving: keep it out of flash. */
    attribute::set_deferred_persistence(attribute::get(
        s_wc_ep, WindowCovering::Id, WindowCovering::Attributes::CurrentPositionLiftPercent100ths::Id));

#if CONFIG_DESK_MATTER_CM_AS_LUX
    endpoint::light_sensor::config_t lux_config;
    endpoint_t *lux = endpoint::light_sensor::create(node, &lux_config, ENDPOINT_FLAG_NONE, nullptr);
    if (lux) {
        s_lux_ep = endpoint::get_id(lux);
        ESP_LOGI(TAG, "height also reported as fake lux on endpoint %u (72 cm = 72 lux)", s_lux_ep);
    }
#endif

    const esp_err_t err = esp_matter::start(on_event);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Matter start failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Window Covering on endpoint %u; development test certificates", s_wc_ep);
    /* Pairing code and QR payload, with the on-network discovery flag. */
    PrintOnboardingCodes(chip::RendezvousInformationFlags(chip::RendezvousInformationFlag::kOnNetwork));

    wifi_attach_matter();
    if (xTaskCreate(sync_task, "matter_sync", 4096, nullptr, 3, nullptr) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void matter_factory_reset(void)
{
    esp_matter::factory_reset();  /* erases NVS and restarts */
}
