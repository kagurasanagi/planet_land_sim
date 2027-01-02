#include "movie.h"
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <codecapi.h>
#include <wrl/client.h>
#include <algorithm>
using Microsoft::WRL::ComPtr;

namespace atlas {

// RGB → NV12（BT.709、16〜235）。色の成分は2×2画素の平均
static void toNV12(const uint8_t* s, int w, int h, uint8_t* d) {
    auto rows = [=](int y0, int y1) {
        for (int y = y0; y < y1; y++) {
            const uint8_t* p = s + (size_t)y * w * 4;
            uint8_t* q = d + (size_t)y * w;
            for (int x = 0; x < w; x++, p += 4) q[x] = (uint8_t)((11966 * p[0] + 40254 * p[1] + 4064 * p[2] + (16 << 16) + 32768) >> 16);
        }
        for (int y = y0; y < y1; y += 2) {
            const uint8_t *a = s + (size_t)y * w * 4, *b = a + (size_t)w * 4;
            uint8_t* q = d + (size_t)h * w + (size_t)(y / 2) * w;
            for (int x = 0; x < w; x += 2, a += 8, b += 8) {
                int r = a[0] + a[4] + b[0] + b[4], g = a[1] + a[5] + b[1] + b[5], l = a[2] + a[6] + b[2] + b[6];
                q[x] = (uint8_t)((-6596 * r - 22188 * g + 28784 * l + (128 << 18) + 131072) >> 18);
                q[x + 1] = (uint8_t)((28784 * r - 26145 * g - 2639 * l + (128 << 18) + 131072) >> 18);
            }
        }
    };
    int m = (h / 6) * 2;
    std::thread a(rows, 0, m), b(rows, m, 2 * m);
    rows(2 * m, h);
    a.join(); b.join();
}

bool Movie::open(const std::wstring& p, int W, int H, int f, int br, std::string& err) {
    path = p; w = W; h = H; fps = f; bitrate = br;
    count = 0; finish = ready = failed = false; error.clear(); q.clear();
    th = std::thread([this] { work(); });
    std::unique_lock<std::mutex> l(mu);
    cv.wait(l, [this] { return ready || failed; });
    if (!failed) return true;
    l.unlock();
    th.join();
    err = error;
    return false;
}

bool Movie::add(std::vector<uint8_t>&& f) {
    std::unique_lock<std::mutex> l(mu);
    cv.wait(l, [this] { return q.size() < 3 || failed; });
    if (failed) return false;
    q.push_back(std::move(f));
    cv.notify_all();
    return true;
}

bool Movie::close() {
    if (!th.joinable()) return !failed;
    { std::lock_guard<std::mutex> l(mu); finish = true; }
    cv.notify_all();
    th.join();
    return !failed;
}

void Movie::work() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT hr = MFStartup(MF_VERSION);
    auto fail = [&](const char* what) {
        char b[160];
        snprintf(b, sizeof b, "%s（0x%08lX）", what, (unsigned long)hr);
        std::lock_guard<std::mutex> l(mu);
        error = b; failed = true;
        cv.notify_all();
    };
    {
        ComPtr<IMFAttributes> at;
        ComPtr<IMFSinkWriter> sw;
        ComPtr<IMFMediaType> out, in;
        DWORD stream = 0;
        auto common = [&](IMFMediaType* t) {
            t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(t, MF_MT_FRAME_SIZE, w, h);
            MFSetAttributeRatio(t, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
            t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
            t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
            t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        };
        if (SUCCEEDED(hr)) hr = MFCreateAttributes(&at, 2);
        // まずグラフィックスの回路で縮める。使えなければ CPU で縮める
        for (int hw = 1; hw >= 0 && at; hw--) {
            sw.Reset(); out.Reset(); in.Reset();
            at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hw);
            at->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, 1);
            if (FAILED(hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, at.Get(), &sw))) break;
            MFCreateMediaType(&out); common(out.Get());
            out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
            out->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
            out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
            MFCreateMediaType(&in); common(in.Get());
            in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
            if (SUCCEEDED(hr = sw->AddStream(out.Get(), &stream)) && SUCCEEDED(hr = sw->SetInputMediaType(stream, in.Get(), nullptr)) && SUCCEEDED(hr = sw->BeginWriting())) break;
        }
        if (FAILED(hr) || !sw) fail("動画を作成できません");
        else { std::lock_guard<std::mutex> l(mu); ready = true; cv.notify_all(); }
        const DWORD size = (DWORD)((size_t)w * h * 3 / 2);
        while (SUCCEEDED(hr) && sw) {
            std::vector<uint8_t> f;
            {
                std::unique_lock<std::mutex> l(mu);
                cv.wait(l, [this] { return finish || !q.empty(); });
                if (q.empty()) break;
                f = std::move(q.front()); q.pop_front();
                cv.notify_all();
            }
            ComPtr<IMFMediaBuffer> b; ComPtr<IMFSample> s;
            BYTE* p = nullptr;
            if (FAILED(hr = MFCreateMemoryBuffer(size, &b)) || FAILED(hr = b->Lock(&p, nullptr, nullptr))) break;
            toNV12(f.data(), w, h, p);
            b->Unlock(); b->SetCurrentLength(size);
            MFCreateSample(&s); s->AddBuffer(b.Get());
            LONGLONG t0 = 10000000LL * count / fps, t1 = 10000000LL * (count + 1) / fps;
            s->SetSampleTime(t0); s->SetSampleDuration(t1 - t0);
            if (FAILED(hr = sw->WriteSample(stream, s.Get()))) break;
            count++;
        }
        if (ready && SUCCEEDED(hr)) hr = count ? sw->Finalize() : S_OK;
        if (ready && FAILED(hr)) fail("動画の書き込みに失敗しました");
    }
    MFShutdown();
    CoUninitialize();
}
}  // namespace atlas
