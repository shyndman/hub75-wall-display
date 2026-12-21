// Auto generated code by esphome
// ========== AUTO GENERATED INCLUDE BLOCK BEGIN ===========
#include "esphome.h"
#include "app/matrix_app.h"
using namespace esphome;
alignas(logger::Logger) static unsigned char logger__logger_logger_id__pstorage[sizeof(logger::Logger)];
static logger::Logger *const logger_logger_id = reinterpret_cast<logger::Logger *>(logger__logger_logger_id__pstorage);
#ifndef __PICOLIBC__
using std::isnan;
#endif
using std::min;
using std::max;
#include <new>
using namespace time;
using namespace button;
using namespace binary_sensor;
using namespace sensor;
using namespace select;
using namespace text_sensor;
using namespace audio_dac;
using namespace speaker;
using namespace microphone;
using namespace switch_;
using namespace number;
using namespace display;
alignas(web_server_base::WebServerBase) static unsigned char web_server_base__web_server_base_webserverbase_id__pstorage[sizeof(web_server_base::WebServerBase)];
static web_server_base::WebServerBase *const web_server_base_webserverbase_id = reinterpret_cast<web_server_base::WebServerBase *>(web_server_base__web_server_base_webserverbase_id__pstorage);
alignas(captive_portal::CaptivePortal) static unsigned char captive_portal__captive_portal_captiveportal_id__pstorage[sizeof(captive_portal::CaptivePortal)];
static captive_portal::CaptivePortal *const captive_portal_captiveportal_id = reinterpret_cast<captive_portal::CaptivePortal *>(captive_portal__captive_portal_captiveportal_id__pstorage);
alignas(wifi::WiFiComponent) static unsigned char wifi__wifi_wificomponent_id__pstorage[sizeof(wifi::WiFiComponent)];
static wifi::WiFiComponent *const wifi_wificomponent_id = reinterpret_cast<wifi::WiFiComponent *>(wifi__wifi_wificomponent_id__pstorage);
const uint8_t esphome::wifi::MANUAL_IP_TABLE[] PROGMEM = {192, 168, 85, 19, 192, 168, 86, 1, 255, 255, 252, 0, 0, 0, 0, 0, 0, 0, 0, 0};
alignas(ethernet::EthernetComponent) static unsigned char ethernet__ethernet_ethernetcomponent_id__pstorage[sizeof(ethernet::EthernetComponent)];
static ethernet::EthernetComponent *const ethernet_ethernetcomponent_id = reinterpret_cast<ethernet::EthernetComponent *>(ethernet__ethernet_ethernetcomponent_id__pstorage);
alignas(mdns::MDNSComponent) static unsigned char mdns__mdns_mdnscomponent_id__pstorage[sizeof(mdns::MDNSComponent)];
static mdns::MDNSComponent *const mdns_mdnscomponent_id = reinterpret_cast<mdns::MDNSComponent *>(mdns__mdns_mdnscomponent_id__pstorage);
alignas(network::NetworkComponent) static unsigned char network__network_networkcomponent_id__pstorage[sizeof(network::NetworkComponent)];
static network::NetworkComponent *const network_networkcomponent_id = reinterpret_cast<network::NetworkComponent *>(network__network_networkcomponent_id__pstorage);
alignas(esphome::ESPHomeOTAComponent) static unsigned char esphome__esphome_esphomeotacomponent_id__pstorage[sizeof(esphome::ESPHomeOTAComponent)];
static esphome::ESPHomeOTAComponent *const esphome_esphomeotacomponent_id = reinterpret_cast<esphome::ESPHomeOTAComponent *>(esphome__esphome_esphomeotacomponent_id__pstorage);
alignas(web_server::WebServerOTAComponent) static unsigned char web_server__web_server_webserverotacomponent_id__pstorage[sizeof(web_server::WebServerOTAComponent)];
static web_server::WebServerOTAComponent *const web_server_webserverotacomponent_id = reinterpret_cast<web_server::WebServerOTAComponent *>(web_server__web_server_webserverotacomponent_id__pstorage);
alignas(preferences::IntervalSyncer) static unsigned char preferences__preferences_intervalsyncer_id__pstorage[sizeof(preferences::IntervalSyncer)];
static preferences::IntervalSyncer *const preferences_intervalsyncer_id = reinterpret_cast<preferences::IntervalSyncer *>(preferences__preferences_intervalsyncer_id__pstorage);
alignas(safe_mode::SafeModeComponent) static unsigned char safe_mode__safe_mode_safemodecomponent_id__pstorage[sizeof(safe_mode::SafeModeComponent)];
static safe_mode::SafeModeComponent *const safe_mode_safemodecomponent_id = reinterpret_cast<safe_mode::SafeModeComponent *>(safe_mode__safe_mode_safemodecomponent_id__pstorage);
alignas(api::APIServer) static unsigned char api__api_apiserver_id__pstorage[sizeof(api::APIServer)];
static api::APIServer *const api_apiserver_id = reinterpret_cast<api::APIServer *>(api__api_apiserver_id__pstorage);
using namespace api;
static void esphome__automation_id__fn();
alignas(StartupCallback<esphome__automation_id__fn, 0xC2C80000>) static unsigned char esphome__startupcallback_id__pstorage[sizeof(StartupCallback<esphome__automation_id__fn, 0xC2C80000>)];
static StartupCallback<esphome__automation_id__fn, 0xC2C80000> *const startupcallback_id = reinterpret_cast<StartupCallback<esphome__automation_id__fn, 0xC2C80000> *>(esphome__startupcallback_id__pstorage);
using namespace i2c;
alignas(i2c::IDFI2CBus) static unsigned char i2c__internal_i2c__pstorage[sizeof(i2c::IDFI2CBus)];
static i2c::IDFI2CBus *const internal_i2c = reinterpret_cast<i2c::IDFI2CBus *>(i2c__internal_i2c__pstorage);
alignas(debug::DebugComponent) static unsigned char debug__debug_debugcomponent_id__pstorage[sizeof(debug::DebugComponent)];
static debug::DebugComponent *const debug_debugcomponent_id = reinterpret_cast<debug::DebugComponent *>(debug__debug_debugcomponent_id__pstorage);
alignas(homeassistant::HomeassistantTime) static unsigned char homeassistant__esptime__pstorage[sizeof(homeassistant::HomeassistantTime)];
static homeassistant::HomeassistantTime *const esptime = reinterpret_cast<homeassistant::HomeassistantTime *>(homeassistant__esptime__pstorage);
static void esphome__restart_button__fn(button::Button * entity);
alignas(button::ApplyButton<esphome__restart_button__fn>) static unsigned char button__restart_button__pstorage[sizeof(button::ApplyButton<esphome__restart_button__fn>)];
static button::ApplyButton<esphome__restart_button__fn> *const restart_button = reinterpret_cast<button::ApplyButton<esphome__restart_button__fn> *>(button__restart_button__pstorage);
static void esphome__button_applybutton_id__fn(button::Button * entity);
alignas(button::ApplyButton<esphome__button_applybutton_id__fn>) static unsigned char button__button_applybutton_id__pstorage[sizeof(button::ApplyButton<esphome__button_applybutton_id__fn>)];
static button::ApplyButton<esphome__button_applybutton_id__fn> *const button_applybutton_id = reinterpret_cast<button::ApplyButton<esphome__button_applybutton_id__fn> *>(button__button_applybutton_id__pstorage);
alignas(status::StatusBinarySensor) static unsigned char status__node_status__pstorage[sizeof(status::StatusBinarySensor)];
static status::StatusBinarySensor *const node_status = reinterpret_cast<status::StatusBinarySensor *>(status__node_status__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id__pstorage);
alignas(uptime::UptimeTimestampSensor) static unsigned char uptime__uptime_uptimetimestampsensor_id__pstorage[sizeof(uptime::UptimeTimestampSensor)];
static uptime::UptimeTimestampSensor *const uptime_uptimetimestampsensor_id = reinterpret_cast<uptime::UptimeTimestampSensor *>(uptime__uptime_uptimetimestampsensor_id__pstorage);
alignas(wifi_signal::WiFiSignalSensor) static unsigned char wifi_signal__wifi_rssi__pstorage[sizeof(wifi_signal::WiFiSignalSensor)];
static wifi_signal::WiFiSignalSensor *const wifi_rssi = reinterpret_cast<wifi_signal::WiFiSignalSensor *>(wifi_signal__wifi_rssi__pstorage);
alignas(internal_temperature::InternalTemperatureSensor) static unsigned char internal_temperature__esp_internal_temp__pstorage[sizeof(internal_temperature::InternalTemperatureSensor)];
static internal_temperature::InternalTemperatureSensor *const esp_internal_temp = reinterpret_cast<internal_temperature::InternalTemperatureSensor *>(internal_temperature__esp_internal_temp__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id_2__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id_2 = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_2__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id_3__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id_3 = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_3__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id_5__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id_5 = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_5__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id_4__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id_4 = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_4__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id_6__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id_6 = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_6__pstorage);
alignas(sensor::Sensor) static unsigned char sensor__sensor_sensor_id_7__pstorage[sizeof(sensor::Sensor)];
static sensor::Sensor *const sensor_sensor_id_7 = reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_7__pstorage);
alignas(logger::LoggerLevelSelect) static unsigned char logger__logger_loggerlevelselect_id__pstorage[sizeof(logger::LoggerLevelSelect)];
static logger::LoggerLevelSelect *const logger_loggerlevelselect_id = reinterpret_cast<logger::LoggerLevelSelect *>(logger__logger_loggerlevelselect_id__pstorage);
alignas(wifi_info::SSIDWiFiInfo) static unsigned char wifi_info__wifi_info_ssidwifiinfo_id__pstorage[sizeof(wifi_info::SSIDWiFiInfo)];
static wifi_info::SSIDWiFiInfo *const wifi_info_ssidwifiinfo_id = reinterpret_cast<wifi_info::SSIDWiFiInfo *>(wifi_info__wifi_info_ssidwifiinfo_id__pstorage);
alignas(wifi_info::BSSIDWiFiInfo) static unsigned char wifi_info__wifi_info_bssidwifiinfo_id__pstorage[sizeof(wifi_info::BSSIDWiFiInfo)];
static wifi_info::BSSIDWiFiInfo *const wifi_info_bssidwifiinfo_id = reinterpret_cast<wifi_info::BSSIDWiFiInfo *>(wifi_info__wifi_info_bssidwifiinfo_id__pstorage);
alignas(wifi_info::IPAddressWiFiInfo) static unsigned char wifi_info__wifi_info_ipaddresswifiinfo_id__pstorage[sizeof(wifi_info::IPAddressWiFiInfo)];
static wifi_info::IPAddressWiFiInfo *const wifi_info_ipaddresswifiinfo_id = reinterpret_cast<wifi_info::IPAddressWiFiInfo *>(wifi_info__wifi_info_ipaddresswifiinfo_id__pstorage);
alignas(text_sensor::TextSensor) static unsigned char text_sensor__text_sensor_textsensor_id__pstorage[sizeof(text_sensor::TextSensor)];
static text_sensor::TextSensor *const text_sensor_textsensor_id = reinterpret_cast<text_sensor::TextSensor *>(text_sensor__text_sensor_textsensor_id__pstorage);
alignas(text_sensor::TextSensor) static unsigned char text_sensor__text_sensor_textsensor_id_2__pstorage[sizeof(text_sensor::TextSensor)];
static text_sensor::TextSensor *const text_sensor_textsensor_id_2 = reinterpret_cast<text_sensor::TextSensor *>(text_sensor__text_sensor_textsensor_id_2__pstorage);
alignas(psram::PsramComponent) static unsigned char psram__psram_psramcomponent_id__pstorage[sizeof(psram::PsramComponent)];
static psram::PsramComponent *const psram_psramcomponent_id = reinterpret_cast<psram::PsramComponent *>(psram__psram_psramcomponent_id__pstorage);
alignas(esp_ldo::EspLdo) static unsigned char esp_ldo__vddpst5_ldo__pstorage[sizeof(esp_ldo::EspLdo)];
static esp_ldo::EspLdo *const vddpst5_ldo = reinterpret_cast<esp_ldo::EspLdo *>(esp_ldo__vddpst5_ldo__pstorage);
alignas(i2s_audio::I2SAudioComponent) static unsigned char i2s_audio__onboard_i2s_audio__pstorage[sizeof(i2s_audio::I2SAudioComponent)];
static i2s_audio::I2SAudioComponent *const onboard_i2s_audio = reinterpret_cast<i2s_audio::I2SAudioComponent *>(i2s_audio__onboard_i2s_audio__pstorage);
alignas(es8311::ES8311) static unsigned char es8311__onboard_es8311__pstorage[sizeof(es8311::ES8311)];
static es8311::ES8311 *const onboard_es8311 = reinterpret_cast<es8311::ES8311 *>(es8311__onboard_es8311__pstorage);
alignas(i2s_audio::I2SAudioSpeaker) static unsigned char i2s_audio__onboard_speaker__pstorage[sizeof(i2s_audio::I2SAudioSpeaker)];
static i2s_audio::I2SAudioSpeaker *const onboard_speaker = reinterpret_cast<i2s_audio::I2SAudioSpeaker *>(i2s_audio__onboard_speaker__pstorage);
alignas(i2s_audio::I2SAudioMicrophone) static unsigned char i2s_audio__onboard_microphone__pstorage[sizeof(i2s_audio::I2SAudioMicrophone)];
static i2s_audio::I2SAudioMicrophone *const onboard_microphone = reinterpret_cast<i2s_audio::I2SAudioMicrophone *>(i2s_audio__onboard_microphone__pstorage);
alignas(gpio::GPIOSwitch) static unsigned char gpio__onboard_speaker_enable__pstorage[sizeof(gpio::GPIOSwitch)];
static gpio::GPIOSwitch *const onboard_speaker_enable = reinterpret_cast<gpio::GPIOSwitch *>(gpio__onboard_speaker_enable__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id__pstorage);
alignas(template_::TemplateNumber) static unsigned char template__matrix_brightness__pstorage[sizeof(template_::TemplateNumber)];
static template_::TemplateNumber *const matrix_brightness = reinterpret_cast<template_::TemplateNumber *>(template__matrix_brightness__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_2__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_2 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_2__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_3__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_3 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_3__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_4__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_4 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_4__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_5__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_5 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_5__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_6__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_6 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_6__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_7__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_7 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_7__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_8__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_8 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_8__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_9__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_9 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_9__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_10__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_10 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_10__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_11__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_11 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_11__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_13__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_13 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_13__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_14__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_14 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_14__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_15__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_15 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_15__pstorage);
alignas(esp32::ESP32InternalGPIOPin) static unsigned char esp32__esp32_esp32internalgpiopin_id_12__pstorage[sizeof(esp32::ESP32InternalGPIOPin)];
static esp32::ESP32InternalGPIOPin *const esp32_esp32internalgpiopin_id_12 = reinterpret_cast<esp32::ESP32InternalGPIOPin *>(esp32__esp32_esp32internalgpiopin_id_12__pstorage);
alignas(::esphome::hub75::HUB75Display) static unsigned char __matrix_display__pstorage[sizeof(::esphome::hub75::HUB75Display)];
static ::esphome::hub75::HUB75Display *const matrix_display = reinterpret_cast<::esphome::hub75::HUB75Display *>(__matrix_display__pstorage);
static void esphome__automation_id_3__fn();
alignas(interval::IntervalCallback<esphome__automation_id_3__fn>) static unsigned char interval__interval_intervalcallback_id__pstorage[sizeof(interval::IntervalCallback<esphome__automation_id_3__fn>)];
static interval::IntervalCallback<esphome__automation_id_3__fn> *const interval_intervalcallback_id = reinterpret_cast<interval::IntervalCallback<esphome__automation_id_3__fn> *>(interval__interval_intervalcallback_id__pstorage);
alignas(Automation<float>) static unsigned char esphome__automation_id_2__pstorage[sizeof(Automation<float>)];
static Automation<float> *const automation_id_2 = reinterpret_cast<Automation<float> *>(esphome__automation_id_2__pstorage);
alignas(StatelessLambdaAction<float>) static unsigned char esphome__lambdaaction_id_3__pstorage[sizeof(StatelessLambdaAction<float>)];
static StatelessLambdaAction<float> *const lambdaaction_id_3 = reinterpret_cast<StatelessLambdaAction<float> *>(esphome__lambdaaction_id_3__pstorage);
static void esphome__automation_id_4__fn();
alignas(interval::IntervalCallback<esphome__automation_id_4__fn>) static unsigned char interval__interval_intervalcallback_id_2__pstorage[sizeof(interval::IntervalCallback<esphome__automation_id_4__fn>)];
static interval::IntervalCallback<esphome__automation_id_4__fn> *const interval_intervalcallback_id_2 = reinterpret_cast<interval::IntervalCallback<esphome__automation_id_4__fn> *>(interval__interval_intervalcallback_id_2__pstorage);
decltype(esphome::app_lists::APP_BINARY_SENSOR_LIST) esphome::app_lists::APP_BINARY_SENSOR_LIST PROGMEM = {reinterpret_cast<status::StatusBinarySensor *>(status__node_status__pstorage)};
static_assert(ESPHOME_ENTITY_BINARY_SENSOR_COUNT == 1, "ESPHOME_ENTITY_BINARY_SENSOR_COUNT must match esphome::app_lists::APP_BINARY_SENSOR_LIST");
decltype(esphome::app_lists::APP_SENSOR_LIST) esphome::app_lists::APP_SENSOR_LIST PROGMEM = {reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id__pstorage), reinterpret_cast<uptime::UptimeTimestampSensor *>(uptime__uptime_uptimetimestampsensor_id__pstorage), reinterpret_cast<wifi_signal::WiFiSignalSensor *>(wifi_signal__wifi_rssi__pstorage), reinterpret_cast<internal_temperature::InternalTemperatureSensor *>(internal_temperature__esp_internal_temp__pstorage), reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_2__pstorage), reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_3__pstorage), reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_5__pstorage), reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_4__pstorage), reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_6__pstorage), reinterpret_cast<sensor::Sensor *>(sensor__sensor_sensor_id_7__pstorage)};
static_assert(ESPHOME_ENTITY_SENSOR_COUNT == 10, "ESPHOME_ENTITY_SENSOR_COUNT must match esphome::app_lists::APP_SENSOR_LIST");
decltype(esphome::app_lists::APP_SWITCH_LIST) esphome::app_lists::APP_SWITCH_LIST PROGMEM = {reinterpret_cast<gpio::GPIOSwitch *>(gpio__onboard_speaker_enable__pstorage)};
static_assert(ESPHOME_ENTITY_SWITCH_COUNT == 1, "ESPHOME_ENTITY_SWITCH_COUNT must match esphome::app_lists::APP_SWITCH_LIST");
decltype(esphome::app_lists::APP_BUTTON_LIST) esphome::app_lists::APP_BUTTON_LIST PROGMEM = {reinterpret_cast<button::ApplyButton<esphome__restart_button__fn> *>(button__restart_button__pstorage), reinterpret_cast<button::ApplyButton<esphome__button_applybutton_id__fn> *>(button__button_applybutton_id__pstorage)};
static_assert(ESPHOME_ENTITY_BUTTON_COUNT == 2, "ESPHOME_ENTITY_BUTTON_COUNT must match esphome::app_lists::APP_BUTTON_LIST");
decltype(esphome::app_lists::APP_TEXT_SENSOR_LIST) esphome::app_lists::APP_TEXT_SENSOR_LIST PROGMEM = {reinterpret_cast<wifi_info::SSIDWiFiInfo *>(wifi_info__wifi_info_ssidwifiinfo_id__pstorage), reinterpret_cast<wifi_info::BSSIDWiFiInfo *>(wifi_info__wifi_info_bssidwifiinfo_id__pstorage), reinterpret_cast<wifi_info::IPAddressWiFiInfo *>(wifi_info__wifi_info_ipaddresswifiinfo_id__pstorage), reinterpret_cast<text_sensor::TextSensor *>(text_sensor__text_sensor_textsensor_id__pstorage), reinterpret_cast<text_sensor::TextSensor *>(text_sensor__text_sensor_textsensor_id_2__pstorage)};
static_assert(ESPHOME_ENTITY_TEXT_SENSOR_COUNT == 5, "ESPHOME_ENTITY_TEXT_SENSOR_COUNT must match esphome::app_lists::APP_TEXT_SENSOR_LIST");
decltype(esphome::app_lists::APP_NUMBER_LIST) esphome::app_lists::APP_NUMBER_LIST PROGMEM = {reinterpret_cast<template_::TemplateNumber *>(template__matrix_brightness__pstorage)};
static_assert(ESPHOME_ENTITY_NUMBER_COUNT == 1, "ESPHOME_ENTITY_NUMBER_COUNT must match esphome::app_lists::APP_NUMBER_LIST");
decltype(esphome::app_lists::APP_SELECT_LIST) esphome::app_lists::APP_SELECT_LIST PROGMEM = {reinterpret_cast<logger::LoggerLevelSelect *>(logger__logger_loggerlevelselect_id__pstorage)};
static_assert(ESPHOME_ENTITY_SELECT_COUNT == 1, "ESPHOME_ENTITY_SELECT_COUNT must match esphome::app_lists::APP_SELECT_LIST");
#include <tuple>
static auto esphome_controllers() { return std::tuple{api_apiserver_id}; }
#include "esphome/core/controller_dispatch.h"
namespace esphome {
static const char COMP_SRC_TABLE_STR_0[] PROGMEM = "logger";
static const char COMP_SRC_TABLE_STR_1[] PROGMEM = "captive_portal";
static const char COMP_SRC_TABLE_STR_2[] PROGMEM = "wifi";
static const char COMP_SRC_TABLE_STR_3[] PROGMEM = "ethernet";
static const char COMP_SRC_TABLE_STR_4[] PROGMEM = "mdns";
static const char COMP_SRC_TABLE_STR_5[] PROGMEM = "network";
static const char COMP_SRC_TABLE_STR_6[] PROGMEM = "esphome.ota";
static const char COMP_SRC_TABLE_STR_7[] PROGMEM = "preferences";
static const char COMP_SRC_TABLE_STR_8[] PROGMEM = "safe_mode";
static const char COMP_SRC_TABLE_STR_9[] PROGMEM = "web_server.ota";
static const char COMP_SRC_TABLE_STR_10[] PROGMEM = "api";
static const char COMP_SRC_TABLE_STR_11[] PROGMEM = "esphome.coroutine";
static const char COMP_SRC_TABLE_STR_12[] PROGMEM = "i2c";
static const char COMP_SRC_TABLE_STR_13[] PROGMEM = "debug";
static const char COMP_SRC_TABLE_STR_14[] PROGMEM = "homeassistant.time";
static const char COMP_SRC_TABLE_STR_15[] PROGMEM = "status.binary_sensor";
static const char COMP_SRC_TABLE_STR_16[] PROGMEM = "uptime.sensor";
static const char COMP_SRC_TABLE_STR_17[] PROGMEM = "wifi_signal.sensor";
static const char COMP_SRC_TABLE_STR_18[] PROGMEM = "internal_temperature.sensor";
static const char COMP_SRC_TABLE_STR_19[] PROGMEM = "logger.select";
static const char COMP_SRC_TABLE_STR_20[] PROGMEM = "wifi_info.text_sensor";
static const char COMP_SRC_TABLE_STR_21[] PROGMEM = "psram";
static const char COMP_SRC_TABLE_STR_22[] PROGMEM = "esp_ldo";
static const char COMP_SRC_TABLE_STR_23[] PROGMEM = "i2s_audio";
static const char COMP_SRC_TABLE_STR_24[] PROGMEM = "es8311.audio_dac";
static const char COMP_SRC_TABLE_STR_25[] PROGMEM = "i2s_audio.speaker";
static const char COMP_SRC_TABLE_STR_26[] PROGMEM = "i2s_audio.microphone";
static const char COMP_SRC_TABLE_STR_27[] PROGMEM = "gpio.switch";
static const char COMP_SRC_TABLE_STR_28[] PROGMEM = "template.number";
static const char COMP_SRC_TABLE_STR_29[] PROGMEM = "display";
static const char COMP_SRC_TABLE_STR_30[] PROGMEM = "interval";
static const char COMP_SRC_TABLE_STR_31[] PROGMEM = "globals";
static const char *const COMP_SRC_TABLE[] PROGMEM = {COMP_SRC_TABLE_STR_0, COMP_SRC_TABLE_STR_1, COMP_SRC_TABLE_STR_2, COMP_SRC_TABLE_STR_3, COMP_SRC_TABLE_STR_4, COMP_SRC_TABLE_STR_5, COMP_SRC_TABLE_STR_6, COMP_SRC_TABLE_STR_7, COMP_SRC_TABLE_STR_8, COMP_SRC_TABLE_STR_9, COMP_SRC_TABLE_STR_10, COMP_SRC_TABLE_STR_11, COMP_SRC_TABLE_STR_12, COMP_SRC_TABLE_STR_13, COMP_SRC_TABLE_STR_14, COMP_SRC_TABLE_STR_15, COMP_SRC_TABLE_STR_16, COMP_SRC_TABLE_STR_17, COMP_SRC_TABLE_STR_18, COMP_SRC_TABLE_STR_19, COMP_SRC_TABLE_STR_20, COMP_SRC_TABLE_STR_21, COMP_SRC_TABLE_STR_22, COMP_SRC_TABLE_STR_23, COMP_SRC_TABLE_STR_24, COMP_SRC_TABLE_STR_25, COMP_SRC_TABLE_STR_26, COMP_SRC_TABLE_STR_27, COMP_SRC_TABLE_STR_28, COMP_SRC_TABLE_STR_29, COMP_SRC_TABLE_STR_30, COMP_SRC_TABLE_STR_31};
const LogString *component_source_lookup(uint8_t index) {
  if (index == 0 || index > 32) return LOG_STR("<unknown>");
  return reinterpret_cast<const LogString *>(
    progmem_read_ptr(&COMP_SRC_TABLE[index - 1]));
}
}  // namespace esphome
namespace esphome {
static const char ENTITY_DC_TABLE_STR_0[] PROGMEM = "restart";
static const char ENTITY_DC_TABLE_STR_1[] PROGMEM = "connectivity";
static const char ENTITY_DC_TABLE_STR_2[] PROGMEM = "timestamp";
static const char ENTITY_DC_TABLE_STR_3[] PROGMEM = "signal_strength";
static const char ENTITY_DC_TABLE_STR_4[] PROGMEM = "temperature";
static const char ENTITY_DC_TABLE_STR_5[] PROGMEM = "data_size";
static const char ENTITY_DC_TABLE_STR_6[] PROGMEM = "frequency";
static const char ENTITY_DC_TABLE_EMPTY[] PROGMEM = "";
static const char *const ENTITY_DC_TABLE[] PROGMEM = {ENTITY_DC_TABLE_STR_0, ENTITY_DC_TABLE_STR_1, ENTITY_DC_TABLE_STR_2, ENTITY_DC_TABLE_STR_3, ENTITY_DC_TABLE_STR_4, ENTITY_DC_TABLE_STR_5, ENTITY_DC_TABLE_STR_6};
const char *entity_device_class_lookup(uint8_t index) {
  if (index == 0 || index > 7) return ENTITY_DC_TABLE_EMPTY;
  return progmem_read_ptr(&ENTITY_DC_TABLE[index - 1]);
}

static const char *const ENTITY_UOM_TABLE[] PROGMEM = {"ms", "dBm", "\302\260C", "B", "%", "Hz"};
const char *entity_uom_lookup(uint8_t index) {
  if (index == 0 || index > 6) return "";
  return progmem_read_ptr(&ENTITY_UOM_TABLE[index - 1]);
}

static const char ENTITY_ICON_TABLE_STR_0[] PROGMEM = "mdi:restart";
static const char ENTITY_ICON_TABLE_STR_1[] PROGMEM = "mdi:restart-alert";
static const char ENTITY_ICON_TABLE_STR_2[] PROGMEM = "mdi:timer-outline";
static const char ENTITY_ICON_TABLE_STR_3[] PROGMEM = "mdi:counter";
static const char ENTITY_ICON_TABLE_STR_4[] PROGMEM = "mdi:speedometer";
static const char ENTITY_ICON_TABLE_STR_5[] PROGMEM = "mdi:bug";
static const char ENTITY_ICON_TABLE_STR_6[] PROGMEM = "mdi:chip";
static const char ENTITY_ICON_TABLE_EMPTY[] PROGMEM = "";
static const char *const ENTITY_ICON_TABLE[] PROGMEM = {ENTITY_ICON_TABLE_STR_0, ENTITY_ICON_TABLE_STR_1, ENTITY_ICON_TABLE_STR_2, ENTITY_ICON_TABLE_STR_3, ENTITY_ICON_TABLE_STR_4, ENTITY_ICON_TABLE_STR_5, ENTITY_ICON_TABLE_STR_6};
const char *entity_icon_lookup(uint8_t index) {
  if (index == 0 || index > 7) return ENTITY_ICON_TABLE_EMPTY;
  return progmem_read_ptr(&ENTITY_ICON_TABLE[index - 1]);
}

}  // namespace esphome
static constexpr size_t ESPHOME_LOOPING_COMPONENT_COUNT = \
  (1 * HasLoopOverride<logger::Logger>::value) + \
  (1 * HasLoopOverride<captive_portal::CaptivePortal>::value) + \
  (1 * HasLoopOverride<wifi::WiFiComponent>::value) + \
  (1 * HasLoopOverride<ethernet::EthernetComponent>::value) + \
  (1 * HasLoopOverride<mdns::MDNSComponent>::value) + \
  (1 * HasLoopOverride<network::NetworkComponent>::value) + \
  (1 * HasLoopOverride<esphome::ESPHomeOTAComponent>::value) + \
  (1 * HasLoopOverride<preferences::IntervalSyncer>::value) + \
  (1 * HasLoopOverride<safe_mode::SafeModeComponent>::value) + \
  (1 * HasLoopOverride<web_server::WebServerOTAComponent>::value) + \
  (1 * HasLoopOverride<api::APIServer>::value) + \
  (1 * HasLoopOverride<StartupCallback<esphome__automation_id__fn, 0xC2C80000>>::value) + \
  (1 * HasLoopOverride<i2c::IDFI2CBus>::value) + \
  (1 * HasLoopOverride<debug::DebugComponent>::value) + \
  (1 * HasLoopOverride<homeassistant::HomeassistantTime>::value) + \
  (1 * HasLoopOverride<status::StatusBinarySensor>::value) + \
  (1 * HasLoopOverride<uptime::UptimeTimestampSensor>::value) + \
  (1 * HasLoopOverride<wifi_signal::WiFiSignalSensor>::value) + \
  (1 * HasLoopOverride<internal_temperature::InternalTemperatureSensor>::value) + \
  (1 * HasLoopOverride<logger::LoggerLevelSelect>::value) + \
  (1 * HasLoopOverride<wifi_info::SSIDWiFiInfo>::value) + \
  (1 * HasLoopOverride<wifi_info::BSSIDWiFiInfo>::value) + \
  (1 * HasLoopOverride<wifi_info::IPAddressWiFiInfo>::value) + \
  (1 * HasLoopOverride<psram::PsramComponent>::value) + \
  (1 * HasLoopOverride<esp_ldo::EspLdo>::value) + \
  (1 * HasLoopOverride<i2s_audio::I2SAudioComponent>::value) + \
  (1 * HasLoopOverride<es8311::ES8311>::value) + \
  (1 * HasLoopOverride<i2s_audio::I2SAudioSpeaker>::value) + \
  (1 * HasLoopOverride<i2s_audio::I2SAudioMicrophone>::value) + \
  (1 * HasLoopOverride<gpio::GPIOSwitch>::value) + \
  (1 * HasLoopOverride<template_::TemplateNumber>::value) + \
  (1 * HasLoopOverride<::esphome::hub75::HUB75Display>::value) + \
  (1 * HasLoopOverride<interval::IntervalCallback<esphome__automation_id_3__fn>>::value) + \
  (1 * HasLoopOverride<interval::IntervalCallback<esphome__automation_id_4__fn>>::value);
namespace esphome {
static Component *looping_components_storage[std::max<size_t>(ESPHOME_LOOPING_COMPONENT_COUNT, 1)];
}  // namespace esphome
static void esphome__restart_button__fn(button::Button * entity) {
  restart::restart_device();
}
static void esphome__button_applybutton_id__fn(button::Button * entity) {
  ::safe_mode_safemodecomponent_id->restart_in_safe_mode();
}
static constexpr const char * select_options[] PROGMEM = {"NONE", "ERROR", "WARN", "INFO", "DEBUG"};
ESPHOME_FLASH_CONSTINIT static audio_dac::AudioDac * const speaker_audio_dacs[] PROGMEM = {onboard_es8311};
static constexpr number::NumberRange number_range[] PROGMEM = {{0.0f, 100.0f, 1.0f}};
static void esphome__automation_id__fn() {
  matrix_app::on_boot(*::matrix_display);
}
static void esphome__automation_id_3__fn() {
  matrix_app::on_render_tick(*::matrix_display);
}
static void esphome__automation_id_4__fn() {
  matrix_app::sample_and_log_diagnostics();
}
// ========== AUTO GENERATED INCLUDE BLOCK END ==========="

void setup() {
  // ========== AUTO GENERATED CODE BEGIN ===========
  // logger:
  //   baud_rate: 115200
  //   boot_log_buffer_size: 0
  //   boot_log_level: WARN
  //   boot_logs: {}
  //   deassert_rts_dtr: false
  //   hardware_uart: UART0
  //   id: logger_logger_id
  //   level: DEBUG
  //   logs:
  //     HUB75: DEBUG
  //     ParlioDma: DEBUG
  //     hub75: DEBUG
  //     parlio: DEBUG
  //   runtime_tag_levels: false
  //   task_log_buffer_size: 768
  //   tx_buffer_size: 512
  new(logger_logger_id) logger::Logger(115200);
  logger_logger_id->create_pthread_key();
  logger_logger_id->pre_setup();
  logger_logger_id->set_log_level(ESPHOME_LOG_LEVEL_DEBUG);
  // network:
  //   enable_ipv4: true
  //   enable_ipv6: false
  //   id: network_networkcomponent_id
  //   min_ipv6_addr_count: 0
  //   priority:
  //     - interface: ethernet
  //     - interface: wifi
  // esphome:
  //   areas: []
  //   build_flags: []
  //   build_path: build/office_matrix
  //   debug_scheduler: false
  //   devices: []
  //   environment_variables: {}
  //   friendly_name: Office Matrix
  //   friendly_name_separator: ' '
  //   includes:
  //     - <soc/parl_io_struct.h>
  //     - <soc/axi_dma_struct.h>
  //     - /home/shyndman/dev/projects/esphome-configs/office-matrix-diag.h
  //   includes_c: []
  //   libraries: []
  //   merge_warnings: true
  //   min_version: 2026.12.1
  //   name: office_matrix
  //   name_add_mac_suffix: false
  //   on_boot:
  //     - automation_id: automation_id
  //       priority: -100.0
  //       then:
  //         - component.update:
  //             id: matrix_display
  //           type_id: applyaction_id
  //         - lambda: !lambda |-
  //             office_matrix_diag::pulse_probe.setup();
  //           type_id: lambdaaction_id
  //         - logger.log:
  //             args: []
  //             format: '2x2 TOP_LEFT_DOWN (256x128) @ 32MHz: 5-scene rotation (10s each)'
  //             level: INFO
  //             logger_id: logger_logger_id
  //             tag: matrix_comparison
  //           type_id: lambdaaction_id_2
  //       trigger_id: startupcallback_id
  //   platformio_options: {}
  //   suspend_loop: false
  new (&App) Application;
  App.pre_setup("office_matrix", 13, "Office Matrix", 13);
  App.looping_components_.init(std::span<Component *>(looping_components_storage, ESPHOME_LOOPING_COMPONENT_COUNT));
  // time:
  // button:
  // binary_sensor:
  // sensor:
  // select:
  // text_sensor:
  // audio_dac:
  // speaker:
  // microphone:
  // switch:
  // number:
  // display:
  logger_logger_id->set_log_level("ParlioDma", ESPHOME_LOG_LEVEL_DEBUG);
  logger_logger_id->set_log_level("HUB75", ESPHOME_LOG_LEVEL_DEBUG);
  logger_logger_id->set_log_level("hub75", ESPHOME_LOG_LEVEL_DEBUG);
  logger_logger_id->set_log_level("parlio", ESPHOME_LOG_LEVEL_DEBUG);
  App.register_component_(logger_logger_id, 1);
  // web_server_base:
  //   id: web_server_base_webserverbase_id
  new(web_server_base_webserverbase_id) web_server_base::WebServerBase();
  web_server_base::global_web_server_base = web_server_base_webserverbase_id;
  // captive_portal:
  //   compression: gzip
  //   id: captive_portal_captiveportal_id
  //   web_server_base_id: web_server_base_webserverbase_id
  new(captive_portal_captiveportal_id) captive_portal::CaptivePortal(web_server_base_webserverbase_id);
  App.register_component_(captive_portal_captiveportal_id, 2);
  // wifi:
  //   ap:
  //     ap_mode: FALLBACK
  //     ap_timeout: 90s
  //     id: wifi_wifiap_id
  //     password: !secret 'fallback_ap_password'
  //   domain: .local
  //   enable_btm: false
  //   enable_on_boot: true
  //   enable_rrm: false
  //   enable_sae_pk: false
  //   fast_connect:
  //     enabled: true
  //     storage: flash
  //   id: wifi_wificomponent_id
  //   lease_cache:
  //     enabled: false
  //   manual_ip:
  //     dns1: 0.0.0.0
  //     dns2: 0.0.0.0
  //     gateway: !secret 'gateway_ip'
  //     static_ip: 192.168.85.19
  //     subnet: !secret 'subnet_mask'
  //   min_auth_mode: WPA2
  //   networks:
  //     - id: wifi_wifiap_id_2
  //       password: !secret 'wifi_password'
  //       priority: 0
  //       ssid: !secret 'wifi_ssid'
  //   passive_scan: false
  //   post_connect_roaming: true
  //   power_save_mode: LIGHT
  //   reboot_timeout: 15min
  //   use_address: 192.168.85.19
  new(wifi_wificomponent_id) wifi::WiFiComponent();
  wifi_wificomponent_id->set_setup_priority(245.0f);
  wifi_wificomponent_id->set_use_address("192.168.85.19");
  {
  wifi::WiFiAP wifi_wifiap_id_2 = wifi::WiFiAP();
  wifi_wifiap_id_2.set_ssid(ESPHOME_F("Magmazitorium"));
  wifi_wifiap_id_2.set_password(ESPHOME_F("snazzy1983"));
  wifi_wifiap_id_2.set_manual_ip(0);
  wifi_wificomponent_id->add_sta(wifi_wifiap_id_2);
  }
  {
  wifi::WiFiAP wifi_wifiap_id = wifi::WiFiAP();
  wifi_wifiap_id.set_password(ESPHOME_F("wqFytdL/UXr48CSUUVZzE7jHYEZCiB/QoldDI7D7qAc="));
  wifi_wificomponent_id->set_ap(wifi_wifiap_id);
  }
  wifi_wificomponent_id->set_power_save_mode(wifi::WIFI_POWER_SAVE_LIGHT);
  App.register_component_(wifi_wificomponent_id, 3);
  // ethernet:
  //   clk:
  //     mode: CLK_EXT_IN
  //     pin: 50
  //   domain: .local
  //   enable_on_boot: true
  //   id: ethernet_ethernetcomponent_id
  //   mdc_pin: 31
  //   mdio_pin: 52
  //   phy_addr: 1
  //   power_pin: 51
  //   type: IP101
  //   use_address: office_matrix.local
  new(ethernet_ethernetcomponent_id) ethernet::EthernetComponent();
  ethernet_ethernetcomponent_id->set_setup_priority(250.0f);
  App.register_component_(ethernet_ethernetcomponent_id, 4);
  ethernet_ethernetcomponent_id->set_phy_addr(1);
  ethernet_ethernetcomponent_id->set_mdc_pin(31);
  ethernet_ethernetcomponent_id->set_mdio_pin(52);
  ethernet_ethernetcomponent_id->set_clk_pin(50);
  ethernet_ethernetcomponent_id->set_power_pin(51);
  ethernet_ethernetcomponent_id->set_type(ethernet::ETHERNET_TYPE_IP101);
  // mdns:
  //   disabled: false
  //   id: mdns_mdnscomponent_id
  //   services: []
  new(mdns_mdnscomponent_id) mdns::MDNSComponent();
  App.register_component_(mdns_mdnscomponent_id, 5);
  new(network_networkcomponent_id) network::NetworkComponent();
  App.register_component_(network_networkcomponent_id, 6);
  // ota:
  // ota.esphome:
  //   allow_partition_access: false
  //   id: esphome_esphomeotacomponent_id
  //   platform: esphome
  //   port: 3232
  //   version: 2
  new(esphome_esphomeotacomponent_id) esphome::ESPHomeOTAComponent();
  esphome_esphomeotacomponent_id->set_port(3232);
  App.register_component_(esphome_esphomeotacomponent_id, 7);
  network_networkcomponent_id->add_active_interface_listener(mdns_mdnscomponent_id);
  // ota.web_server:
  //   id: web_server_webserverotacomponent_id
  //   platform: web_server
  new(web_server_webserverotacomponent_id) web_server::WebServerOTAComponent();
  // preferences:
  //   flash_write_interval: 60s
  //   id: preferences_intervalsyncer_id
  new(preferences_intervalsyncer_id) preferences::IntervalSyncer();
  preferences_intervalsyncer_id->set_update_interval(60000);
  App.register_component_(preferences_intervalsyncer_id, 8);
  // safe_mode:
  //   boot_is_good_after: 1min
  //   boot_is_good_on_shutdown: true
  //   disabled: false
  //   id: safe_mode_safemodecomponent_id
  //   num_attempts: 10
  //   reboot_timeout: 5min
  //   storage: flash
  new(safe_mode_safemodecomponent_id) safe_mode::SafeModeComponent();
  App.register_component_(safe_mode_safemodecomponent_id, 9);
  if (safe_mode_safemodecomponent_id->should_enter_safe_mode(10, 300000, 60000, true)) return;
  App.register_component_(web_server_webserverotacomponent_id, 10);
  // api:
  //   batch_delay: 100ms
  //   custom_services: false
  //   homeassistant_services: false
  //   homeassistant_states: false
  //   id: api_apiserver_id
  //   keepalive: 60s
  //   listen_backlog: 4
  //   max_connections: 5
  //   max_send_queue: 8
  //   port: 6053
  //   reboot_timeout: 5min
  new(api_apiserver_id) api::APIServer();
  App.register_component_(api_apiserver_id, 11);
  api_apiserver_id->set_reboot_timeout(300000);
  new(startupcallback_id) StartupCallback<esphome__automation_id__fn, 0xC2C80000>();
  App.register_component_(startupcallback_id, 12);
  // i2c:
  //   frequency: 400000.0
  //   id: internal_i2c
  //   scan: true
  //   scl: 8
  //   scl_pullup_enabled: true
  //   sda: 7
  //   sda_pullup_enabled: true
  new(internal_i2c) i2c::IDFI2CBus();
  App.register_component_(internal_i2c, 13);
  internal_i2c->set_sda_pin(7);
  internal_i2c->set_sda_pullup_enabled(true);
  internal_i2c->set_scl_pin(8);
  internal_i2c->set_scl_pullup_enabled(true);
  internal_i2c->set_frequency(400000);
  internal_i2c->set_scan(true);
  // substitutions:
  //   friendly_name: Office Matrix
  //   ip_am_radio: 192.168.85.25
  //   ip_back_stairs_light: 192.168.85.20
  //   ip_back_stairs_switches: 192.168.86.241
  //   ip_bedroom_movement_detection: 192.168.85.234
  //   ip_bedroom_presence: 192.168.85.4
  //   ip_bedroom_spectre: 192.168.86.233
  //   ip_bedside_lamp: 192.168.85.45
  //   ip_bench_helper: 192.168.85.24
  //   ip_c3_scratch_device: 192.168.85.6
  //   ip_dc_motor_scratch: 192.168.85.13
  //   ip_deep_freeze_plug: 192.168.85.64
  //   ip_drone_esc_driver: 192.168.85.8
  //   ip_dryer_smart_plug: 192.168.85.61
  //   ip_ender_keys: 192.168.85.29
  //   ip_front_hall_camera: 192.168.86.227
  //   ip_front_hall_presence: 192.168.86.229
  //   ip_front_hall_switches: 192.168.86.240
  //   ip_fume_extractor: 192.168.85.14
  //   ip_hot_air_station_smart_plug: 192.168.85.62
  //   ip_ir_scratch_device: 192.168.85.15
  //   ip_kitchen_radar: 192.168.86.230
  //   ip_living_room_air_aficianado: 192.168.86.231
  //   ip_living_room_floor_lamp: 192.168.86.28
  //   ip_living_room_left_shelf_bulb: 192.168.85.44
  //   ip_living_room_radar: 192.168.85.48
  //   ip_living_room_right_shelf_bulb: 192.168.85.46
  //   ip_living_room_tv_cec: 192.168.85.66
  //   ip_matrix_scratch: 192.168.85.235
  //   ip_neo_bench_light: 192.168.85.23
  //   ip_network_hub_plug: 192.168.85.40
  //   ip_office_assist_incumbent: 192.168.85.67
  //   ip_office_bench_light: 192.168.85.18
  //   ip_office_desk_lamp: 192.168.85.43
  //   ip_office_matrix: 192.168.85.19
  //   ip_office_primary_plug: 192.168.85.41
  //   ip_office_radar: 192.168.86.232
  //   ip_office_ring_light: 192.168.85.21
  //   ip_office_wall_lamp: 192.168.85.47
  //   ip_p4_bay_utility: 192.168.86.228
  //   ip_p4_master_relay: 192.168.86.220
  //   ip_rig_friend: 192.168.85.30
  //   ip_rig_plug: 192.168.85.63
  //   ip_rig_plug_support: 192.168.85.65
  //   ip_scratch_device: 192.168.85.5
  //   ip_speaker_scratch_device: 192.168.85.7
  //   ip_theoretical_thermostat: 192.168.85.27
  //   ip_theoretical_thermostat_display: 192.168.85.26
  //   ip_thermostat_climate_scratch: 192.168.85.9
  //   ip_thermostat_headunit: 192.168.85.31
  //   ip_washer_smart_plug: 192.168.85.60
  //   name: office_matrix
  // esp32:
  //   board: esp32-p4
  //   cpu_frequency: 360MHZ
  //   engineering_sample: true
  //   flash_size: 16MB
  //   framework:
  //     advanced:
  //       adc_oneshot_in_iram: false
  //       compiler_optimization: SIZE
  //       disable_debug_stubs: true
  //       disable_dev_null_vfs: true
  //       disable_fatfs: true
  //       disable_libc_locks_in_iram: true
  //       disable_mbedtls_peer_cert: true
  //       disable_mbedtls_pkcs7: true
  //       disable_mbedtls_tls: true
  //       disable_mbedtls_tls_extras: true
  //       disable_mbedtls_tls_server: true
  //       disable_ocd_aware: true
  //       disable_regi2c_in_iram: true
  //       disable_usb_serial_jtag_secondary: true
  //       disable_vfs_support_dir: true
  //       disable_vfs_support_select: true
  //       disable_vfs_support_termios: true
  //       enable_full_printf: false
  //       enable_idf_experimental_features: true
  //       enable_lwip_assert: true
  //       enable_lwip_bridge_interface: false
  //       enable_lwip_check_thread_safety: true
  //       enable_lwip_mdns_queries: true
  //       enable_lwip_tcpip_core_locking: true
  //       enable_mbedtls_tls13: false
  //       enable_ota_downgrade_protection: false
  //       enable_ota_rollback: true
  //       execute_from_psram: false
  //       freertos_in_iram: false
  //       heap_in_iram: false
  //       ignore_efuse_custom_mac: false
  //       ignore_efuse_mac_crc: false
  //       include_builtin_idf_components:
  //         - esp_driver_pcnt
  //       loop_task_stack_size: 8192
  //       ringbuf_in_iram: false
  //       sram1_as_iram: false
  //       use_full_certificate_bundle: false
  //     components:
  //       - name: esphome/esp-hub75
  //         path: /home/shyndman/dev/projects/esphome-configs/external_components/esp-hub75
  //     log_level: INFO
  //     sdkconfig_options:
  //       CONFIG_CACHE_L2_CACHE_128KB: y
  //       CONFIG_CACHE_L2_CACHE_256KB: n
  //       CONFIG_ESP_MM_CACHE_MSYNC_C2M_CHUNKED_OPS: y
  //       CONFIG_ESP_MM_CACHE_MSYNC_C2M_CHUNKED_OPS_MAX_LEN: '0x4000'
  //     type: esp-idf
  //     version: 6.1.1
  //   variant: ESP32P4
  //   watchdog_timeout: 5s
  // debug:
  //   id: debug_debugcomponent_id
  //   update_interval: 10s
  new(debug_debugcomponent_id) debug::DebugComponent();
  debug_debugcomponent_id->set_update_interval(10000);
  App.register_component_(debug_debugcomponent_id, 14);
  // time.homeassistant:
  //   id: esptime
  //   platform: homeassistant
  //   timezone: EST5EDT,M3.2.0,M11.1.0
  //   update_interval: 15min
  new(esptime) homeassistant::HomeassistantTime();
  {
  time::ParsedTimezone tz{};
  tz.std_offset_seconds = 18000;
  tz.dst_offset_seconds = 14400;
  tz.dst_start.time_seconds = 7200;
  tz.dst_start.day = 0;
  tz.dst_start.type = time::DSTRuleType::MONTH_WEEK_DAY;
  tz.dst_start.month = 3;
  tz.dst_start.week = 2;
  tz.dst_start.day_of_week = 0;
  tz.dst_end.time_seconds = 7200;
  tz.dst_end.day = 0;
  tz.dst_end.type = time::DSTRuleType::MONTH_WEEK_DAY;
  tz.dst_end.month = 11;
  tz.dst_end.week = 1;
  tz.dst_end.day_of_week = 0;
  time::set_global_tz(tz);
  }
  esptime->set_update_interval(900000);
  App.register_component_(esptime, 15);
  // button.restart:
  //   device_class: restart
  //   disabled_by_default: false
  //   entity_category: config
  //   icon: mdi:restart
  //   id: restart_button
  //   name: Restart
  //   platform: restart
  new(restart_button) button::ApplyButton<esphome__restart_button__fn>();
  esphome::Application::configure_button(restart_button, ESPHOME_PSTR("Restart"), 3121516082UL, 67174401);  // category:config, dc:restart, icon:mdi:restart
  // button.safe_mode:
  //   device_class: restart
  //   disabled_by_default: false
  //   entity_category: config
  //   icon: mdi:restart-alert
  //   id: button_applybutton_id
  //   name: Restart (Safe Mode)
  //   platform: safe_mode
  //   safe_mode: safe_mode_safemodecomponent_id
  new(button_applybutton_id) button::ApplyButton<esphome__button_applybutton_id__fn>();
  esphome::Application::configure_button(button_applybutton_id, ESPHOME_PSTR("Restart (Safe Mode)"), 3193616487UL, 67239937);  // category:config, dc:restart, icon:mdi:restart-alert
  // binary_sensor.status:
  //   device_class: connectivity
  //   disabled_by_default: false
  //   entity_category: diagnostic
  //   id: node_status
  //   internal: true
  //   name: node_status
  //   platform: status
  //   update_interval: 1s
  new(node_status) status::StatusBinarySensor();
  node_status->set_trigger_on_initial_state(false);
  esphome::Application::configure_binary_sensor(node_status, ESPHOME_PSTR("node_status"), 3577800246UL, 150994946);  // internal, category:diagnostic, dc:connectivity
  node_status->set_update_interval(1000);
  App.register_component_(node_status, 16);
  // sensor.debug:
  //   debug_id: debug_debugcomponent_id
  //   loop_time:
  //     accuracy_decimals: 0
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:timer-outline
  //     id: sensor_sensor_id
  //     name: Loop Time
  //     state_class: measurement
  //     unit_of_measurement: ms
  //   platform: debug
  new(sensor_sensor_id) sensor::Sensor();
  sensor_sensor_id->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(sensor_sensor_id, ESPHOME_PSTR("Loop Time"), 2319015786UL, 134414592);  // category:diagnostic, uom:ms, icon:mdi:timer-outline
  debug_debugcomponent_id->set_loop_time_sensor(sensor_sensor_id);
  // sensor.uptime:
  //   accuracy_decimals: 0
  //   device_class: timestamp
  //   disabled_by_default: false
  //   entity_category: diagnostic
  //   force_update: false
  //   icon: mdi:timer-outline
  //   id: uptime_uptimetimestampsensor_id
  //   name: Uptime Sensor
  //   platform: uptime
  //   time_id: esptime
  //   type: timestamp
  new(uptime_uptimetimestampsensor_id) uptime::UptimeTimestampSensor();
  uptime_uptimetimestampsensor_id->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(uptime_uptimetimestampsensor_id, ESPHOME_PSTR("Uptime Sensor"), 2019622229, 134414339);  // category:diagnostic, dc:timestamp, icon:mdi:timer-outline
  App.register_component_(uptime_uptimetimestampsensor_id, 17);
  uptime_uptimetimestampsensor_id->set_time(esptime);
  // sensor.wifi_signal:
  //   accuracy_decimals: 0
  //   device_class: signal_strength
  //   disabled_by_default: false
  //   entity_category: diagnostic
  //   force_update: false
  //   id: wifi_rssi
  //   name: Wifi RSSI
  //   platform: wifi_signal
  //   state_class: measurement
  //   unit_of_measurement: dBm
  //   update_interval: 120s
  new(wifi_rssi) wifi_signal::WiFiSignalSensor();
  wifi_rssi->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  wifi_rssi->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(wifi_rssi, ESPHOME_PSTR("Wifi RSSI"), 1232762275, 134218244);  // category:diagnostic, dc:signal_strength, uom:dBm
  wifi_rssi->set_update_interval(120000);
  App.register_component_(wifi_rssi, 18);
  // sensor.internal_temperature:
  //   accuracy_decimals: 1
  //   device_class: temperature
  //   disabled_by_default: false
  //   entity_category: diagnostic
  //   force_update: false
  //   id: esp_internal_temp
  //   name: Internal Temperature
  //   platform: internal_temperature
  //   state_class: measurement
  //   unit_of_measurement: °C
  //   update_interval: 10s
  new(esp_internal_temp) internal_temperature::InternalTemperatureSensor();
  esp_internal_temp->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  esp_internal_temp->set_accuracy_decimals(1);
  esphome::Application::configure_sensor(esp_internal_temp, ESPHOME_PSTR("Internal Temperature"), 82957592, 134218501);  // category:diagnostic, dc:temperature, uom:°C
  esp_internal_temp->set_update_interval(10000);
  App.register_component_(esp_internal_temp, 19);
  // sensor.debug:
  //   block:
  //     accuracy_decimals: 0
  //     device_class: data_size
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:counter
  //     id: sensor_sensor_id_3
  //     name: Heap Max Block
  //     state_class: measurement
  //     unit_of_measurement: B
  //   cpu_frequency:
  //     accuracy_decimals: 0
  //     device_class: frequency
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:speedometer
  //     id: sensor_sensor_id_7
  //     name: CPU Frequency
  //     state_class: measurement
  //     unit_of_measurement: Hz
  //   debug_id: debug_debugcomponent_id
  //   fragmentation:
  //     accuracy_decimals: 1
  //     device_class: data_size
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:counter
  //     id: sensor_sensor_id_5
  //     name: Heap Fragmentation
  //     state_class: measurement
  //     unit_of_measurement: '%'
  //   free:
  //     accuracy_decimals: 0
  //     device_class: data_size
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:counter
  //     id: sensor_sensor_id_2
  //     name: Heap Free
  //     state_class: measurement
  //     unit_of_measurement: B
  //   min_free:
  //     accuracy_decimals: 0
  //     device_class: data_size
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:counter
  //     id: sensor_sensor_id_4
  //     name: Heap Min Free
  //     state_class: measurement
  //     unit_of_measurement: B
  //   platform: debug
  //   psram:
  //     accuracy_decimals: 0
  //     device_class: data_size
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     force_update: false
  //     icon: mdi:counter
  //     id: sensor_sensor_id_6
  //     name: Free PSRAM
  //     state_class: measurement
  //     unit_of_measurement: B
  new(sensor_sensor_id_2) sensor::Sensor();
  sensor_sensor_id_2->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id_2->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(sensor_sensor_id_2, ESPHOME_PSTR("Heap Free"), 2901302123UL, 134480902);  // category:diagnostic, dc:data_size, uom:B, icon:mdi:counter
  debug_debugcomponent_id->set_free_sensor(sensor_sensor_id_2);
  new(sensor_sensor_id_3) sensor::Sensor();
  sensor_sensor_id_3->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id_3->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(sensor_sensor_id_3, ESPHOME_PSTR("Heap Max Block"), 1031586170, 134480902);  // category:diagnostic, dc:data_size, uom:B, icon:mdi:counter
  debug_debugcomponent_id->set_block_sensor(sensor_sensor_id_3);
  new(sensor_sensor_id_5) sensor::Sensor();
  sensor_sensor_id_5->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id_5->set_accuracy_decimals(1);
  esphome::Application::configure_sensor(sensor_sensor_id_5, ESPHOME_PSTR("Heap Fragmentation"), 4259386080UL, 134481158);  // category:diagnostic, dc:data_size, uom:%, icon:mdi:counter
  debug_debugcomponent_id->set_fragmentation_sensor(sensor_sensor_id_5);
  new(sensor_sensor_id_4) sensor::Sensor();
  sensor_sensor_id_4->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id_4->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(sensor_sensor_id_4, ESPHOME_PSTR("Heap Min Free"), 2171583655UL, 134480902);  // category:diagnostic, dc:data_size, uom:B, icon:mdi:counter
  debug_debugcomponent_id->set_min_free_sensor(sensor_sensor_id_4);
  new(sensor_sensor_id_6) sensor::Sensor();
  sensor_sensor_id_6->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id_6->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(sensor_sensor_id_6, ESPHOME_PSTR("Free PSRAM"), 737686430, 134480902);  // category:diagnostic, dc:data_size, uom:B, icon:mdi:counter
  debug_debugcomponent_id->set_psram_sensor(sensor_sensor_id_6);
  new(sensor_sensor_id_7) sensor::Sensor();
  sensor_sensor_id_7->set_state_class(sensor::STATE_CLASS_MEASUREMENT);
  sensor_sensor_id_7->set_accuracy_decimals(0);
  esphome::Application::configure_sensor(sensor_sensor_id_7, ESPHOME_PSTR("CPU Frequency"), 564516767, 134546951);  // category:diagnostic, dc:frequency, uom:Hz, icon:mdi:speedometer
  debug_debugcomponent_id->set_cpu_frequency_sensor(sensor_sensor_id_7);
  // select.logger:
  //   disabled_by_default: false
  //   entity_category: config
  //   icon: mdi:bug
  //   id: logger_loggerlevelselect_id
  //   logger_id: logger_logger_id
  //   name: Log Level
  //   platform: logger
  new(logger_loggerlevelselect_id) logger::LoggerLevelSelect();
  logger_loggerlevelselect_id->traits.set_options_static(select_options, 5);
  esphome::Application::configure_select(logger_loggerlevelselect_id, ESPHOME_PSTR("Log Level"), 4196342247UL, 67502080);  // category:config, icon:mdi:bug
  logger_loggerlevelselect_id->set_parent(logger_logger_id);
  App.register_component_(logger_loggerlevelselect_id, 20);
  // text_sensor.wifi_info:
  //   bssid:
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     id: wifi_info_bssidwifiinfo_id
  //     name: BSSID
  //   ip_address:
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     id: wifi_info_ipaddresswifiinfo_id
  //     name: IP
  //   platform: wifi_info
  //   ssid:
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     id: wifi_info_ssidwifiinfo_id
  //     name: SSID
  new(wifi_info_ssidwifiinfo_id) wifi_info::SSIDWiFiInfo();
  esphome::Application::configure_text_sensor(wifi_info_ssidwifiinfo_id, ESPHOME_PSTR("SSID"), 1945161680, 134217728);  // category:diagnostic
  App.register_component_(wifi_info_ssidwifiinfo_id, 21);
  new(wifi_info_bssidwifiinfo_id) wifi_info::BSSIDWiFiInfo();
  esphome::Application::configure_text_sensor(wifi_info_bssidwifiinfo_id, ESPHOME_PSTR("BSSID"), 3172197240UL, 134217728);  // category:diagnostic
  App.register_component_(wifi_info_bssidwifiinfo_id, 21);
  new(wifi_info_ipaddresswifiinfo_id) wifi_info::IPAddressWiFiInfo();
  esphome::Application::configure_text_sensor(wifi_info_ipaddresswifiinfo_id, ESPHOME_PSTR("IP"), 1215753778, 134217728);  // category:diagnostic
  App.register_component_(wifi_info_ipaddresswifiinfo_id, 21);
  // text_sensor.debug:
  //   debug_id: debug_debugcomponent_id
  //   device:
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     icon: mdi:chip
  //     id: text_sensor_textsensor_id
  //     name: Device Info
  //   platform: debug
  //   reset_reason:
  //     disabled_by_default: false
  //     entity_category: diagnostic
  //     icon: mdi:restart
  //     id: text_sensor_textsensor_id_2
  //     name: Reset Reason
  new(text_sensor_textsensor_id) text_sensor::TextSensor();
  esphome::Application::configure_text_sensor(text_sensor_textsensor_id, ESPHOME_PSTR("Device Info"), 4025866809UL, 134676480);  // category:diagnostic, icon:mdi:chip
  debug_debugcomponent_id->set_device_info_text_sensor(text_sensor_textsensor_id);
  new(text_sensor_textsensor_id_2) text_sensor::TextSensor();
  esphome::Application::configure_text_sensor(text_sensor_textsensor_id_2, ESPHOME_PSTR("Reset Reason"), 715074570, 134283264);  // category:diagnostic, icon:mdi:restart
  debug_debugcomponent_id->set_reset_reason_text_sensor(text_sensor_textsensor_id_2);
  // psram:
  //   disabled: false
  //   enable_ecc: false
  //   id: psram_psramcomponent_id
  //   ignore_not_found: true
  //   mode: hex
  //   speed: 200MHZ
  new(psram_psramcomponent_id) psram::PsramComponent();
  App.register_component_(psram_psramcomponent_id, 22);
  // esp_ldo:
  //   - adjustable: false
  //     allow_internal_channel: false
  //     channel: 4
  //     id: vddpst5_ldo
  //     voltage: passthrough
  new(vddpst5_ldo) esp_ldo::EspLdo(4);
  App.register_component_(vddpst5_ldo, 23);
  vddpst5_ldo->set_voltage(3300);
  vddpst5_ldo->set_adjustable(false);
  // esp32_hosted:
  //   active_high: true
  //   bus_width: 4
  //   clk_pin: 18
  //   cmd_pin: 19
  //   d0_pin: 14
  //   d1_pin: 15
  //   d2_pin: 16
  //   d3_pin: 17
  //   reset_pin: 54
  //   sdio_frequency: 40000000.0
  //   slot: 1
  //   type: sdio
  //   use_psram: false
  //   variant: ESP32C6
  // i2s_audio:
  //   full_duplex: false
  //   i2s_bclk_pin: 12
  //   i2s_lrclk_pin: 10
  //   i2s_mclk_pin: 13
  //   id: onboard_i2s_audio
  new(onboard_i2s_audio) i2s_audio::I2SAudioComponent();
  App.register_component_(onboard_i2s_audio, 24);
  onboard_i2s_audio->set_port(0);
  onboard_i2s_audio->set_lrclk_pin(10);
  onboard_i2s_audio->set_bclk_pin(12);
  onboard_i2s_audio->set_mclk_pin(13);
  // audio_dac.es8311:
  //   address: 0x18
  //   bits_per_sample: 16.0
  //   i2c_id: internal_i2c
  //   id: onboard_es8311
  //   mic_gain: 42DB
  //   platform: es8311
  //   sample_rate: 48000
  //   use_mclk: true
  //   use_microphone: true
  new(onboard_es8311) es8311::ES8311();
  App.register_component_(onboard_es8311, 25);
  onboard_es8311->set_i2c_bus(internal_i2c);
  onboard_es8311->set_i2c_address(0x18);
  onboard_es8311->set_bits_per_sample(es8311::ES8311_RESOLUTION_16);
  onboard_es8311->set_mic_gain(es8311::ES8311_MIC_GAIN_42DB);
  onboard_es8311->set_sample_frequency(48000);
  onboard_es8311->set_use_mclk(true);
  onboard_es8311->set_use_mic(true);
  // speaker.i2s_audio:
  //   audio_dac: onboard_es8311
  //   bits_per_sample: 16
  //   buffer_duration: 500ms
  //   channel: mono
  //   dac_type: external
  //   i2s_audio_id: onboard_i2s_audio
  //   i2s_comm_fmt: stand_i2s
  //   i2s_dout_pin: 9
  //   i2s_mode: primary
  //   id: onboard_speaker
  //   keep_alive: false
  //   max_bits_per_sample: 32
  //   max_channels: 2
  //   max_sample_rate: 48000
  //   mclk_multiple: 256
  //   min_bits_per_sample: 8
  //   min_channels: 1
  //   min_sample_rate: 16000
  //   num_channels: 1
  //   platform: i2s_audio
  //   sample_rate: 48000
  //   spdif_mode: false
  //   timeout: 500ms
  //   use_apll: false
  new(onboard_speaker) i2s_audio::I2SAudioSpeaker();
  App.register_component_(onboard_speaker, 26);
  onboard_speaker->set_parent(onboard_i2s_audio);
  onboard_speaker->set_i2s_role(::I2S_ROLE_MASTER);
  onboard_speaker->set_slot_mode(::I2S_SLOT_MODE_MONO);
  onboard_speaker->set_std_slot_mask(::I2S_STD_SLOT_BOTH);
  onboard_speaker->set_slot_bit_width(::I2S_SLOT_BIT_WIDTH_16BIT);
  onboard_speaker->set_sample_rate(48000);
  onboard_speaker->set_use_apll(false);
  onboard_speaker->set_mclk_multiple(::I2S_MCLK_MULTIPLE_256);
  onboard_speaker->set_audio_dacs(speaker_audio_dacs, 1);
  onboard_speaker->set_dout_pin(9);
  onboard_speaker->set_i2s_comm_fmt(i2s_audio::I2SCommFmt::STANDARD);
  onboard_speaker->set_timeout(500);
  onboard_speaker->set_buffer_duration(500);
  // microphone.i2s_audio:
  //   adc_type: external
  //   bits_per_sample: 16
  //   channel: left
  //   correct_dc_offset: false
  //   i2s_audio_id: onboard_i2s_audio
  //   i2s_din_pin: 11
  //   i2s_mode: primary
  //   id: onboard_microphone
  //   max_bits_per_sample: 16
  //   max_channels: 1
  //   max_sample_rate: 48000
  //   mclk_multiple: 256
  //   min_bits_per_sample: 16
  //   min_channels: 1
  //   min_sample_rate: 48000
  //   num_channels: 1
  //   pdm: false
  //   pdm_dsr: 8
  //   platform: i2s_audio
  //   sample_rate: 48000
  //   use_apll: false
  new(onboard_microphone) i2s_audio::I2SAudioMicrophone();
  App.register_component_(onboard_microphone, 27);
  onboard_microphone->set_parent(onboard_i2s_audio);
  onboard_microphone->set_i2s_role(::I2S_ROLE_MASTER);
  onboard_microphone->set_slot_mode(::I2S_SLOT_MODE_MONO);
  onboard_microphone->set_std_slot_mask(::I2S_STD_SLOT_LEFT);
  onboard_microphone->set_slot_bit_width(::I2S_SLOT_BIT_WIDTH_16BIT);
  onboard_microphone->set_sample_rate(48000);
  onboard_microphone->set_use_apll(false);
  onboard_microphone->set_mclk_multiple(::I2S_MCLK_MULTIPLE_256);
  onboard_microphone->set_din_pin(11);
  onboard_microphone->set_pdm(false);
  onboard_microphone->set_pdm_dsr(::I2S_PDM_DSR_8S);
  onboard_microphone->set_correct_dc_offset(false);
  // switch.gpio:
  //   disabled_by_default: false
  //   id: onboard_speaker_enable
  //   interlock_wait_time: 0ms
  //   name: Speaker Amplifier
  //   pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 53
  //   platform: gpio
  //   restore_mode: ALWAYS_ON
  new(onboard_speaker_enable) gpio::GPIOSwitch();
  onboard_speaker_enable->set_restore_mode(switch_::SWITCH_ALWAYS_ON);
  esphome::Application::configure_switch(onboard_speaker_enable, ESPHOME_PSTR("Speaker Amplifier"), 2509982337UL, 0);
  App.register_component_(onboard_speaker_enable, 28);
  new(esp32_esp32internalgpiopin_id) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id->set_pin(::GPIO_NUM_53);
  esp32_esp32internalgpiopin_id->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id->set_flags(gpio::Flags::FLAG_OUTPUT);
  onboard_speaker_enable->set_pin(esp32_esp32internalgpiopin_id);
  // external_components:
  //   - components:
  //       - hub75
  //     refresh: 1d
  //     source:
  //       path: /home/shyndman/dev/projects/esphome-configs/external_components/hub75/components
  //       type: local
  // number.template:
  //   disabled_by_default: false
  //   id: matrix_brightness
  //   initial_value: 86.0
  //   max_value: 100.0
  //   min_value: 0.0
  //   mode: SLIDER
  //   name: Brightness
  //   optimistic: true
  //   platform: template
  //   restore_value: false
  //   set_action:
  //     automation_id: automation_id_2
  //     then:
  //       - lambda: !lambda |-
  //           constexpr float MAX_BRIGHTNESS = 255.0f;
  //           constexpr float PERCENT_SCALE = 100.0f;
  //           const uint8_t raw = static_cast<uint8_t>(std::lround((x / PERCENT_SCALE) * MAX_BRIGHTNESS));
  //   
  //           ESP_LOGI("matrix_brightness", "setting brightness to %.0f%% (raw=%" PRIu8 "/255)", x, raw);
  //           id(matrix_display)->set_brightness(raw);
  //         type_id: lambdaaction_id_3
  //     trigger_id: trigger_id
  //   step: 1.0
  //   unit_of_measurement: '%'
  //   update_interval: 60s
  new(matrix_brightness) template_::TemplateNumber();
  matrix_brightness->set_update_interval(60000);
  App.register_component_(matrix_brightness, 29);
  matrix_brightness->set_range(number_range);
  matrix_brightness->traits.set_mode(number::NUMBER_MODE_SLIDER);
  esphome::Application::configure_number(matrix_brightness, ESPHOME_PSTR("Brightness"), 3293708684UL, 1280);  // uom:%
  matrix_brightness->set_optimistic(true);
  matrix_brightness->set_initial_value(86.0f);
  matrix_brightness->set_restore_value(false);
  // display.hub75:
  //   a_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_8
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 2
  //   auto_clear_enabled: false
  //   b1_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_4
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 22
  //   b2_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_7
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 33
  //   b_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_9
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 3
  //   brightness: 220
  //   c_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_10
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 4
  //   clk_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_15
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 47
  //   clock_speed: 32MHZ
  //   d_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_11
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 5
  //   double_buffer: true
  //   e_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_12
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 45
  //   g1_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_3
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 21
  //   g2_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_6
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 36
  //   id: matrix_display
  //   lambda: !lambda |-
  //     esphome::image::Image *const scenes[] = {
  //         id(scene_geo_1),
  //         id(scene_pastel_1),
  //         id(scene_pastel_bold_1),
  //         id(scene_pastel_bold_4),
  //         id(scene_swiss_3),
  //     };
  //     const char *const scene_names[] = {
  //         "geo-1",
  //         "pastel-1",
  //         "pastel-bold-1",
  //         "pastel-bold-4",
  //         "swiss-3",
  //     };
  //     constexpr size_t SCENE_COUNT = sizeof(scenes) / sizeof(scenes[0]);
  //     const size_t idx = static_cast<size_t>(id(scene_index)) % SCENE_COUNT;
  //   
  //     ESP_LOGI("matrix_scene", "rendering scene %zu/%zu: %s", idx + 1, SCENE_COUNT, scene_names[idx]);
  //     it.image(0, 0, scenes[idx]);
  //   lat_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_13
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 46
  //   layout: TOP_LEFT_DOWN
  //   layout_cols: 2
  //   layout_rows: 2
  //   min_refresh_rate: 80
  //   oe_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_14
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 48
  //   panel_height: 64
  //   panel_width: 128
  //   platform: hub75
  //   r1_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_2
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 20
  //   r2_pin:
  //     drive_strength: 20.0
  //     hold_state: false
  //     id: esp32_esp32internalgpiopin_id_5
  //     ignore_pin_validation_error: false
  //     ignore_strapping_warning: false
  //     inverted: false
  //     mode:
  //       input: false
  //       open_drain: false
  //       output: true
  //       pulldown: false
  //       pullup: false
  //     number: 23
  //   update_interval: 4294967295ms
  new(esp32_esp32internalgpiopin_id_2) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_2->set_pin(::GPIO_NUM_20);
  esp32_esp32internalgpiopin_id_2->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_2->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_3) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_3->set_pin(::GPIO_NUM_21);
  esp32_esp32internalgpiopin_id_3->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_3->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_4) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_4->set_pin(::GPIO_NUM_22);
  esp32_esp32internalgpiopin_id_4->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_4->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_5) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_5->set_pin(::GPIO_NUM_23);
  esp32_esp32internalgpiopin_id_5->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_5->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_6) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_6->set_pin(::GPIO_NUM_36);
  esp32_esp32internalgpiopin_id_6->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_6->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_7) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_7->set_pin(::GPIO_NUM_33);
  esp32_esp32internalgpiopin_id_7->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_7->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_8) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_8->set_pin(::GPIO_NUM_2);
  esp32_esp32internalgpiopin_id_8->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_8->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_9) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_9->set_pin(::GPIO_NUM_3);
  esp32_esp32internalgpiopin_id_9->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_9->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_10) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_10->set_pin(::GPIO_NUM_4);
  esp32_esp32internalgpiopin_id_10->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_10->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_11) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_11->set_pin(::GPIO_NUM_5);
  esp32_esp32internalgpiopin_id_11->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_11->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_13) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_13->set_pin(::GPIO_NUM_46);
  esp32_esp32internalgpiopin_id_13->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_13->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_14) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_14->set_pin(::GPIO_NUM_48);
  esp32_esp32internalgpiopin_id_14->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_14->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_15) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_15->set_pin(::GPIO_NUM_47);
  esp32_esp32internalgpiopin_id_15->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_15->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(esp32_esp32internalgpiopin_id_12) esp32::ESP32InternalGPIOPin();
  esp32_esp32internalgpiopin_id_12->set_pin(::GPIO_NUM_45);
  esp32_esp32internalgpiopin_id_12->set_drive_strength(::GPIO_DRIVE_CAP_2);
  esp32_esp32internalgpiopin_id_12->set_flags(gpio::Flags::FLAG_OUTPUT);
  new(matrix_display) ::esphome::hub75::HUB75Display(Hub75Config{
      .panel_width = 128,
      .panel_height = 64,
      .layout_rows = 2,
      .layout_cols = 2,
      .layout = ::Hub75PanelLayout::TOP_LEFT_DOWN,
      .pins = Hub75Pins{
      .r1 = static_cast<int8_t>(esp32_esp32internalgpiopin_id_2->get_pin()),
      .g1 = static_cast<int8_t>(esp32_esp32internalgpiopin_id_3->get_pin()),
      .b1 = static_cast<int8_t>(esp32_esp32internalgpiopin_id_4->get_pin()),
      .r2 = static_cast<int8_t>(esp32_esp32internalgpiopin_id_5->get_pin()),
      .g2 = static_cast<int8_t>(esp32_esp32internalgpiopin_id_6->get_pin()),
      .b2 = static_cast<int8_t>(esp32_esp32internalgpiopin_id_7->get_pin()),
      .a = static_cast<int8_t>(esp32_esp32internalgpiopin_id_8->get_pin()),
      .b = static_cast<int8_t>(esp32_esp32internalgpiopin_id_9->get_pin()),
      .c = static_cast<int8_t>(esp32_esp32internalgpiopin_id_10->get_pin()),
      .d = static_cast<int8_t>(esp32_esp32internalgpiopin_id_11->get_pin()),
      .e = static_cast<int8_t>(esp32_esp32internalgpiopin_id_12->get_pin()),
      .lat = static_cast<int8_t>(esp32_esp32internalgpiopin_id_13->get_pin()),
      .oe = static_cast<int8_t>(esp32_esp32internalgpiopin_id_14->get_pin()),
      .clk = static_cast<int8_t>(esp32_esp32internalgpiopin_id_15->get_pin()),
    },
      .output_clock_speed = ::Hub75ClockSpeed::HZ_32M,
      .min_refresh_rate = 80,
      .double_buffer = true,
      .brightness = 220,
  });
  matrix_display->set_update_interval(4294967295UL);
  App.register_component_(matrix_display, 30);
  matrix_display->set_auto_clear(false);
  // interval:
  //   - automation_id: automation_id_3
  //     id: interval_intervalcallback_id
  //     interval: 10s
  //     startup_delay: 0s
  //     then:
  //       - lambda: !lambda |-
  //           constexpr int SCENE_COUNT = 5;
  //           id(scene_index) = (id(scene_index) + 1) % SCENE_COUNT;
  //   
  //           const uint32_t t0 = millis();
  //           id(matrix_display)->update();
  //           const uint32_t elapsed_ms = millis() - t0;
  //   
  //           ESP_LOGI("matrix_scene", "scene swap took %" PRIu32 "ms (rdy=%" PRIu32 ")",
  //                    elapsed_ms, static_cast<uint32_t>(PARL_IO.st.tx_ready));
  //         type_id: lambdaaction_id_4
  //     trigger_id: trigger_id_2
  //   - automation_id: automation_id_4
  //     id: interval_intervalcallback_id_2
  //     interval: 10s
  //     startup_delay: 0s
  //     then:
  //       - lambda: !lambda |-
  //           const uint32_t int_raw = PARL_IO.int_raw.val;
  //           const uint32_t fifo_empty_raw = PARL_IO.int_raw.tx_fifo_rempty_int_raw;
  //           const uint32_t tx_eof_raw = PARL_IO.int_raw.tx_eof_int_raw;
  //           const uint32_t tx_ready = PARL_IO.st.tx_ready;
  //   
  //           const uint32_t rd_bit_cnt_0 = PARL_IO.tx_st0.tx_fifo_rd_bit_cnt;
  //           const uint32_t tx_cnt_0 = PARL_IO.tx_st0.tx_cnt;
  //           delayMicroseconds(50);
  //           const uint32_t rd_bit_cnt_1 = PARL_IO.tx_st0.tx_fifo_rd_bit_cnt;
  //           const uint32_t tx_cnt_1 = PARL_IO.tx_st0.tx_cnt;
  //   
  //           const uint32_t dma_park = AXI_DMA.out[0].conf.out_link1.outlink_park_chn;
  //           const uint32_t dma_state = AXI_DMA.out[0].conf.out_state.out_state_chn;
  //           const uint32_t dma_dscr_state = AXI_DMA.out[0].conf.out_state.out_dscr_state_chn;
  //           const uint32_t dma_dscr = AXI_DMA.out[0].conf.out_dscr.val;
  //           const uint32_t dma_int_raw = AXI_DMA.out[0].intr.raw.val;
  //           const uint32_t dma_fifo = AXI_DMA.out[0].conf.outfifo_status.val;
  //   
  //           ESP_LOGI("matrix_diag",
  //                    "PARLIO: int=0x%08" PRIx32 " (rempty=%" PRIu32 " eof=%" PRIu32 ") rdy=%" PRIu32
  //                    " bit=%" PRIu32 "->%" PRIu32 " cnt=%" PRIu32 "->%" PRIu32
  //                    " | dma0 park=%" PRIu32 " st=%" PRIu32 "/%" PRIu32
  //                    " dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " int=0x%08" PRIx32,
  //                    int_raw, fifo_empty_raw, tx_eof_raw, tx_ready,
  //                    rd_bit_cnt_0, rd_bit_cnt_1, tx_cnt_0, tx_cnt_1,
  //                    dma_park, dma_state, dma_dscr_state, dma_dscr, dma_fifo, dma_int_raw);
  //   
  //           const office_matrix_diag::ParlioStatus status{
  //               .tx_ready = tx_ready != 0,
  //               .dma_parked = dma_park != 0,
  //               .advancing = (rd_bit_cnt_0 != rd_bit_cnt_1) || (tx_cnt_0 != tx_cnt_1),
  //               .dma_dscr = dma_dscr,
  //               .dma_fifo = dma_fifo,
  //           };
  //           office_matrix_diag::pulse_probe.sample(status);
  //         type_id: lambdaaction_id_5
  //     trigger_id: trigger_id_3
  new(interval_intervalcallback_id) interval::IntervalCallback<esphome__automation_id_3__fn>();
  App.register_component_(interval_intervalcallback_id, 31);
  // socket:
  //   implementation: bsd_sockets
  // md5:
  // audio:
  //   {}
  // web_server_idf:
  //   {}
  new(automation_id_2) Automation<float>(matrix_brightness->get_set_trigger());
  new(lambdaaction_id_3) StatelessLambdaAction<float>([](float x) -> void {
    matrix_app::on_brightness_change(*matrix_display, x);
  });
  automation_id_2->add_action(lambdaaction_id_3);
  matrix_display->set_writer(matrix_app::render);
  interval_intervalcallback_id->set_update_interval(10000);
  new(interval_intervalcallback_id_2) interval::IntervalCallback<esphome__automation_id_4__fn>();
  App.register_component_(interval_intervalcallback_id_2, 31);
  interval_intervalcallback_id_2->set_update_interval(10000);
  // =========== AUTO GENERATED CODE END ============
  App.setup();
}

void loop() {
  App.loop();
}
