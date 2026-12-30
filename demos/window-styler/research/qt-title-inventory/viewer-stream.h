#pragma once
#include "../composition-check/window-stream.h"
#include <QImage>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QWinEventNotifier>
#include <QWidget>
#include <algorithm>
#include <array>
#include <winrt/base.h>

// Compare the delivered title pixels with the same title rendered by Qt.
// Never record full frames or use the desktop as a capture source.
struct ViewerStream final {
    struct Signal {
        HANDLE ready{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
        ~Signal() { if (ready) CloseHandle(ready); }
    };
    std::shared_ptr<Signal> signal{std::make_shared<Signal>()};
    std::unique_ptr<QWinEventNotifier> notifier;
    std::unique_ptr<WindowStream> stream;
    QJsonArray frames;
    int rows{};
    bool failed{};
    QString failure;
    void record(const QString &stage) {
        failed=true;
        try { throw; }
        catch(const winrt::hresult_error &error) {
            failure=stage+QString("hr=%1 ").arg(quint32(error.code().value),8,16,QLatin1Char('0'))+
                QString::fromWCharArray(error.message().c_str());
        } catch(const std::exception &error) {
            failure=stage+QString::fromLatin1(error.what());
        } catch(...) { failure=stage+"unknown"; }
    }

    static QJsonObject inspect(const uint32_t *bits, int width, int height, int stride) {
        const std::array<QRgb,3> colors{0xff5f57, 0xffbd2e, 0x28c840};
        std::array<int,3> ink{}, left{width,width,width};
        int bright{}, opaque{}, nonempty{}, maxAlpha{}, maxChannel{}, nonBlack{};
        int incompleteRows{}, partialRows{};
        QCryptographicHash pixels(QCryptographicHash::Sha256);
        for (int y=0;y<height;++y) {
            int solid{};
            pixels.addData(reinterpret_cast<const char *>(bits+y*stride),width*sizeof(uint32_t));
            for (int x=0;x<width;++x) {
                const auto pixel=bits[y*stride+x];
                maxAlpha=std::max(maxAlpha,qAlpha(pixel));
                if (qAlpha(pixel)) {
                    ++nonempty;
                    if (pixel&0xffffff) ++nonBlack;
                    maxChannel=std::max({maxChannel,qRed(pixel),qGreen(pixel),qBlue(pixel)});
                }
                if (qAlpha(pixel)<220) continue;
                ++opaque;
                ++solid;
                if (x>width/2 && std::min({qRed(pixel),qGreen(pixel),qBlue(pixel)})>128) ++bright;
                for (int i=0;i<3;++i) {
                    if (std::abs(qRed(pixel)-qRed(colors[i]))>10 || std::abs(qGreen(pixel)-qGreen(colors[i]))>10 ||
                        std::abs(qBlue(pixel)-qBlue(colors[i]))>10) continue;
                    ++ink[i];
                    left[i]=std::min(left[i],x);
                }
            }
            if (solid!=width) ++incompleteRows;
            if (solid>0 && solid!=width) ++partialRows;
        }
        return {{"maxAlpha",maxAlpha},{"maxChannel",maxChannel},{"nonBlack",nonBlack},
                {"incompleteRows",incompleteRows},{"partialRows",partialRows},
                {"digest",QString::fromLatin1(pixels.result().toHex())},{"size",QJsonArray{width,height}},{"ink",QJsonArray{ink[0],ink[1],ink[2]}},
                {"starts",QJsonArray{left[0],left[1],left[2]}},{"brightRight",bright},{"opaque",opaque},{"nonempty",nonempty}};
    }
    void drain() {
        if(!stream || failed) return;
        try {
            stream->drain([this](const uint32_t *bits,int w,int h,int stride,int64_t tick) {
                if(frames.size()>=24) { failed=true; return; }
                auto frame=inspect(bits,w,std::min(h,rows),stride);
                frame["tick"]=QString::number(tick);
                frames.append(frame);
            });
        } catch(...) { record("frame: "); }
    }
    void start(HWND hwnd, QWidget *bar) {
        rows=qRound(bar->height()*bar->devicePixelRatioF());
        try {
            if(!signal->ready || rows<1) { failed=true; return; }
            notifier=std::make_unique<QWinEventNotifier>(signal->ready);
            QObject::connect(notifier.get(),&QWinEventNotifier::activated,notifier.get(),[this]{ drain(); });
            stream=std::make_unique<WindowStream>(hwnd,[copy=signal] { SetEvent(copy->ready); },rows);
        } catch(...) { record("prepare: "); return; }
        try { stream->start(nullptr); }
        catch(...) { record("start: "); }
    }
    QJsonObject finish(QWidget *bar) {
        if(notifier) notifier->setEnabled(false);
        drain();
        stream.reset();
        QJsonObject result{{"failed",failed},{"frames",frames},{"failure",failure}};
        if(bar) {
            const auto image=bar->grab().toImage().convertToFormat(QImage::Format_ARGB32);
            result["reference"]=inspect(reinterpret_cast<const uint32_t *>(image.constBits()),
                                        image.width(),image.height(),image.bytesPerLine()/4);
        }
        return result;
    }
};
