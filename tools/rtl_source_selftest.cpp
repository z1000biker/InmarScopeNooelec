#include "sdr/rtl_sdr_source.h"

#include <rtl-sdr.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

struct rtlsdr_dev {};
namespace {
rtlsdr_dev hardware;
unsigned count = 0;
int openError = 0;
const char* productName = "";
bool failDescriptors = false;
bool endStreamImmediately = false;
std::atomic<bool> armed{false};
std::atomic<bool> canceled{false};
int closeCount = 0;
int biasCalls = 0;
int lastBias = -1;
uint32_t center = 0;

void check(bool ok, const char* message)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
}

extern "C" {
uint32_t rtlsdr_get_device_count() { return count; }
const char* rtlsdr_get_device_name(uint32_t) { return "Generic RTL2832U OEM"; }
int rtlsdr_get_device_usb_strings(uint32_t, char*, char* product, char* serial)
{
    if (failDescriptors)
        return -6;
    if (product)
        std::strcpy(product, productName);
    if (serial)
        std::strcpy(serial, "00000001");
    return 0;
}
int rtlsdr_get_usb_strings(rtlsdr_dev_t*, char* vendor, char* product, char* serial)
{
    return rtlsdr_get_device_usb_strings(0, vendor, product, serial);
}
int rtlsdr_open(rtlsdr_dev_t** out, uint32_t)
{
    if (openError)
        return openError;
    canceled = false;
    *out = &hardware;
    return 0;
}
int rtlsdr_close(rtlsdr_dev_t*) { ++closeCount; return 0; }
rtlsdr_tuner rtlsdr_get_tuner_type(rtlsdr_dev_t*) { return RTLSDR_TUNER_E4000; }
int rtlsdr_set_sample_rate(rtlsdr_dev_t*, uint32_t) { return 0; }
uint32_t rtlsdr_get_sample_rate(rtlsdr_dev_t*) { return 2400000; }
int rtlsdr_set_freq_correction(rtlsdr_dev_t*, int) { return 0; }
int rtlsdr_set_center_freq(rtlsdr_dev_t*, uint32_t hz) { center = hz; return 0; }
uint32_t rtlsdr_get_center_freq(rtlsdr_dev_t*) { return center; }
int rtlsdr_set_tuner_gain_mode(rtlsdr_dev_t*, int) { return 0; }
int rtlsdr_set_agc_mode(rtlsdr_dev_t*, int) { return 0; }
int rtlsdr_get_tuner_gains(rtlsdr_dev_t*, int*) { return 0; }
int rtlsdr_set_tuner_gain(rtlsdr_dev_t*, int) { return 0; }
int rtlsdr_set_bias_tee(rtlsdr_dev_t*, int on) { ++biasCalls; lastBias = on; return 0; }
int rtlsdr_reset_buffer(rtlsdr_dev_t*) { return 0; }
int rtlsdr_read_async(rtlsdr_dev_t*, rtlsdr_read_async_cb_t, void*, uint32_t, uint32_t)
{
    if (endStreamImmediately)
        return -4;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    armed = true;
    while (!canceled)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    armed = false;
    return 0;
}
int rtlsdr_cancel_async(rtlsdr_dev_t*)
{
    if (!armed)
        return -2;
    canceled = true;
    return 0;
}
}

int main()
{
    RtlSdrSource radio;
    std::string error;
    check(radio.listDevices().empty(), "empty enumeration");
    check(!radio.start(0, {}, error) && error.find("No RTL-SDR") != std::string::npos,
          "missing receiver diagnostics");

    count = 1;
    openError = -6;
    failDescriptors = true;
    auto list = radio.listDevices();
    check(list.size() == 1 && list[0].name == "Generic RTL2832U OEM"
          && !list[0].fixedBiasTee, "generic name when USB strings unavailable");
    check(!radio.start(0, {}, error) && error.find("-6") != std::string::npos,
          "detected but busy diagnostics");

    openError = 0;
    failDescriptors = false;
    productName = "NESDR SMArTee XTR";
    list = radio.listDevices();
    check(list[0].name == productName && list[0].serial == "00000001"
          && list[0].fixedBiasTee, "fixed bias tee auto-identification");
    radio.setCenterFreq(1545e6);
    check(radio.start(0, {}, error) && radio.reportsFixedBiasTee()
          && radio.tunerType() == "E4000" && radio.actualCenterFreq() == 1545e6,
          "opening and tuning the named XTR");
    radio.setBiasTee(true);
    radio.setBiasTee(false);
    radio.stop();
    check(biasCalls == 0 && closeCount == 1 && !radio.running(), "skip bias commands and immediate stop");

    productName = "RTL2838UHIDIR";
    radio.setFixedBiasTeeProfile(true);
    check(radio.start(0, {}, error) && !radio.reportsFixedBiasTee(), "open with generic USB descriptor");
    radio.setBiasTee(true);
    radio.stop();
    check(biasCalls == 0, "manual profile prevents bias commands");

    productName = "NESDR SMArt XTR";
    check(!radio.listDevices()[0].fixedBiasTee, "SMArt XTR is a separate receiver");
    radio.setFixedBiasTeeProfile(false);
    radio.setBiasTee(false);
    endStreamImmediately = true;
    check(radio.start(0, {}, error) && biasCalls == 1 && lastBias == 0, "regular startup bias command");
    while (radio.running())
        std::this_thread::yield();

    endStreamImmediately = false;
    check(radio.start(0, {}, error) && closeCount == 3, "start again after async stream failure");
    radio.setBiasTee(true);
    check(lastBias == 1, "regular live bias command");
    radio.stop();
    check(closeCount == 4, "all opened handles closed");
    std::puts("PASS: RTL source enumeration, error reporting, XTR profiles and retry");
}
