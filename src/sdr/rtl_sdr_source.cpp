#include "sdr/rtl_sdr_source.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <rtl-sdr.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cfgmgr32.h>
#endif

namespace
{
bool hasFixedBiasTee(std::string product)
{
    std::transform(product.begin(), product.end(), product.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return product.find("smartee") != std::string::npos;
}

#ifdef _WIN32
bool windowsSeesRtl2832()
{
    constexpr char enumerator[] = "USB";
    constexpr ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    ULONG size = 0;
    if (CM_Get_Device_ID_List_SizeA(&size, enumerator, flags) != CR_SUCCESS || size == 0)
        return false;
    std::vector<char> ids(size);
    if (CM_Get_Device_ID_ListA(enumerator, ids.data(), size, flags) != CR_SUCCESS)
        return false;
    for (const char* id = ids.data(); *id; id += std::strlen(id) + 1)
    {
        if (_strnicmp(id, "USB\\VID_0BDA&PID_2838", 21) == 0 ||
            _strnicmp(id, "USB\\VID_0BDA&PID_2832", 21) == 0)
            return true;
    }
    return false;
}

constexpr char rtlDriverHint[] = "Close OnAir and other SDR apps. If it still fails, check WinUSB on RTL-SDR Interface 0 in Zadig.";
#endif
}

RtlSdrSource::~RtlSdrSource()
{
    stop();
}

std::vector<SdrDeviceInfo> RtlSdrSource::listDevices()
{
    std::vector<SdrDeviceInfo> out;
    uint32_t count = rtlsdr_get_device_count();
    for (uint32_t i = 0; i < count; ++i)
    {
        char manufact[256] = {0}, product[256] = {0}, serial[256] = {0};
        SdrDeviceInfo info;
        info.index = (int)i;
        if (rtlsdr_get_device_usb_strings(i, manufact, product, serial) == 0)
        {
            info.name = product;
            info.serial = serial;
            info.fixedBiasTee = hasFixedBiasTee(product);
        }
        if (info.name.empty())
        {
            const char* genericName = rtlsdr_get_device_name(i);
            info.name = genericName && *genericName ? genericName : "RTL-SDR";
        }
        out.push_back(std::move(info));
    }
    return out;
}

void RtlSdrSource::applyGain()
{
    if (!dev_)
        return;

    if (gainDb_ < 0.0)
    {
        rtlsdr_set_tuner_gain_mode(dev_, 0); // auto
        rtlsdr_set_agc_mode(dev_, 1);
        return;
    }

    rtlsdr_set_agc_mode(dev_, 0);
    rtlsdr_set_tuner_gain_mode(dev_, 1); // manual

    int num = rtlsdr_get_tuner_gains(dev_, nullptr);
    if (num <= 0)
        return;
    std::vector<int> gains((size_t)num);
    rtlsdr_get_tuner_gains(dev_, gains.data());

    int target = (int)std::lround(gainDb_ * 10.0); // tenths of dB
    int best = gains[0];
    int bestDiff = std::abs(target - gains[0]);
    for (int i = 1; i < num; ++i)
    {
        int diff = std::abs(target - gains[i]);
        if (diff < bestDiff)
        {
            best = gains[i];
            bestDiff = diff;
        }
    }
    rtlsdr_set_tuner_gain(dev_, best);
}

bool RtlSdrSource::start(int deviceIndex, SdrSampleCb cb, std::string& err)
{
    if (running_.load())
        return true;
    if (dev_ || readThread_.joinable())
        stop();

    uint32_t count = rtlsdr_get_device_count();
    if (count == 0)
    {
#ifdef _WIN32
        if (windowsSeesRtl2832())
            err = std::string("Windows sees a Realtek RTL2832 USB device, but librtlsdr lists none. ") + rtlDriverHint;
        else
            err = "No RTL-SDR devices found. Reconnect the receiver and check Windows Device Manager.";
#else
        err = "No RTL-SDR devices found";
#endif
        return false;
    }
    if (deviceIndex < 0 || (uint32_t)deviceIndex >= count)
    {
        err = "RTL-SDR device index out of range";
        return false;
    }

    int openResult = rtlsdr_open(&dev_, (uint32_t)deviceIndex);
    if (openResult < 0 || !dev_)
    {
        err = "Found the RTL-SDR but could not open it (librtlsdr " + std::to_string(openResult) + ").";
#ifdef _WIN32
        err += std::string(" ") + rtlDriverHint;
#endif
        dev_ = nullptr;
        return false;
    }

    char manufacturer[256] = {}, product[256] = {}, serial[256] = {};
    deviceHasFixedBiasTee_ =
        rtlsdr_get_usb_strings(dev_, manufacturer, product, serial) == 0 && hasFixedBiasTee(product);

    // Identify the tuner so we can warn about out-of-range frequencies.
    switch (rtlsdr_get_tuner_type(dev_))
    {
    case RTLSDR_TUNER_E4000:  tunerType_ = "E4000";  tunerMaxFreq_ = 2200e6; break;
    case RTLSDR_TUNER_FC0012: tunerType_ = "FC0012"; tunerMaxFreq_ = 948e6;  break;
    case RTLSDR_TUNER_FC0013: tunerType_ = "FC0013"; tunerMaxFreq_ = 1100e6; break;
    case RTLSDR_TUNER_FC2580: tunerType_ = "FC2580"; tunerMaxFreq_ = 924e6;  break;
    case RTLSDR_TUNER_R820T:  tunerType_ = "R820T";  tunerMaxFreq_ = 1766e6; break;
    case RTLSDR_TUNER_R828D:  tunerType_ = "R828D";  tunerMaxFreq_ = 1766e6; break;
    default:                  tunerType_ = "unknown"; tunerMaxFreq_ = 0.0;   break;
    }

    rtlsdr_set_sample_rate(dev_, (uint32_t)sampleRate_);
    uint32_t actual = rtlsdr_get_sample_rate(dev_);
    if (actual)
        sampleRate_ = (double)actual;

    if (ppm_ != 0.0)
        rtlsdr_set_freq_correction(dev_, (int)std::lround(ppm_));

    rtlsdr_set_center_freq(dev_, (uint32_t)centerFreq_);
    actualCenter_.store((double)rtlsdr_get_center_freq(dev_));
    applyGain();

    setBiasTee(biasTee_);

    rtlsdr_reset_buffer(dev_);

    cb_ = std::move(cb);
    dcOffRe_ = dcOffIm_ = 0.0f;
    dcRate_ = (float)(50.0 / sampleRate_); // ~tens of Hz corner
    running_.store(true);

    readThread_ = std::thread([this]() {
        rtlsdr_read_async(dev_, &RtlSdrSource::asyncTrampoline, this, 15, 32768);
        running_.store(false);
    });

    return true;
}

void RtlSdrSource::stop()
{
    // Stop can arrive before librtlsdr has entered async mode. In that
    // case cancel returns -2 and a direct join would wait for an active stream.
    while (dev_ && running_.load() && rtlsdr_cancel_async(dev_) == -2)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (readThread_.joinable())
        readThread_.join();
    if (dev_)
    {
        rtlsdr_close(dev_);
        dev_ = nullptr;
    }
    running_.store(false);
    deviceHasFixedBiasTee_ = false;
    cb_ = nullptr;
}

void RtlSdrSource::asyncTrampoline(unsigned char* buf, uint32_t len, void* ctx)
{
    static_cast<RtlSdrSource*>(ctx)->onAsync(buf, len);
}

void RtlSdrSource::onAsync(unsigned char* buf, uint32_t len)
{
    if (!running_.load() || !cb_)
        return;

    uint32_t num = len / 2;
    if (scratch_.size() < (size_t)num * 2)
        scratch_.resize((size_t)num * 2);

    float* out = scratch_.data();
    bool dc = dcBlock_.load();
    float offRe = dcOffRe_, offIm = dcOffIm_;
    const float rate = dcRate_;
    for (uint32_t i = 0; i < num; ++i)
    {
        float re = ((int)buf[i * 2] - 128) * (1.0f / 128.0f);
        float im = ((int)buf[i * 2 + 1] - 128) * (1.0f / 128.0f);
        if (dc)
        {
            float ore = re - offRe;
            offRe += ore * rate;
            float oim = im - offIm;
            offIm += oim * rate;
            out[i * 2]     = ore;
            out[i * 2 + 1] = oim;
        }
        else
        {
            out[i * 2]     = re;
            out[i * 2 + 1] = im;
        }
    }
    dcOffRe_ = offRe;
    dcOffIm_ = offIm;

    cb_(out, (int)num);
}

void RtlSdrSource::setCenterFreq(double hz)
{
    centerFreq_ = hz;
    if (dev_)
    {
        rtlsdr_set_center_freq(dev_, (uint32_t)hz);
        actualCenter_.store((double)rtlsdr_get_center_freq(dev_));
    }
}

void RtlSdrSource::setSampleRate(double hz)
{
    sampleRate_ = hz;
    if (dev_)
    {
        rtlsdr_set_sample_rate(dev_, (uint32_t)hz);
        uint32_t actual = rtlsdr_get_sample_rate(dev_);
        if (actual)
            sampleRate_ = (double)actual;
    }
}

void RtlSdrSource::setGain(double db)
{
    gainDb_ = db;
    if (dev_)
        applyGain();
}

void RtlSdrSource::setBiasTee(bool on)
{
    biasTee_ = on;
    if (dev_ && !fixedBiasTeeProfile_ && !deviceHasFixedBiasTee_)
        rtlsdr_set_bias_tee(dev_, on ? 1 : 0);
}

void RtlSdrSource::setPpm(double ppm)
{
    ppm_ = ppm;
    if (dev_)
        rtlsdr_set_freq_correction(dev_, (int)std::lround(ppm));
}
