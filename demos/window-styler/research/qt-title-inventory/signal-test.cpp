#include "../../adapter-api.h"
#include "../../native-dwm-caption.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QLabel>
#include <QElapsedTimer>
#include <QThread>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>
#include <cstdio>
#include <cstring>

#define REQUIRE(test) do { if (!(test)) { std::printf("FAIL %d %s\n", __LINE__, #test); return 1; } \
    std::printf("PASS %s\n", #test); } while(false)

// Deliberately use unrelated class names. Neither role nor order is
// assigned to individual unnamed caption widgets by the adapter.
class PaperCaptionButton final : public QPushButton {
    Q_OBJECT
  public:
    PaperCaptionButton() { setFocusPolicy(Qt::NoFocus); }
};
class PaperTitleBar final : public QWidget {
    Q_OBJECT
  public:
    int paints{}, bad{};
    bool inspect{};
    QWidget *lights() const { return findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly); }
    bool ready() const {
        auto *strip = lights();
        if (!strip || !strip->isVisible() || !strip->layout() || strip->layout()->count() != 3) return false;
        auto *first = strip->layout()->itemAt(0)->widget();
        if (first->mapTo(this, QPoint()).x() != 8 || childAt(first->mapTo(this, first->rect().center())) != first)
            return false;
        const auto keys = findChildren<PaperCaptionButton *>(QString(), Qt::FindDirectChildrenOnly);
        if (keys.size() != 3) return false;
        for (auto *b : keys)
            if (!b->isHidden() || b->isEnabled()) return false;
        return true;
    }
    void paintEvent(QPaintEvent *e) override {
        if (inspect) {
            ++paints;
            if (!ready()) {
                ++bad;
                auto *s = lights();
                std::printf("bad paint %d strip=%d rtl=%d left=%d active=%d\n", paints, !!s, isRightToLeft(),
                            s ? s->mapTo(this, QPoint()).x() : -1, isEnabled());
            }
        }
        QWidget::paintEvent(e);
    }
  signals:
    void minimizeRequested();
    void maxRestoreRequested();
    void closeRequested();
};
static void flush() {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}
// The native frame is assigned to the client by this fixture. Use the
// same layout and signals with an ordinary frame to check rejection.
class ClientWindow final : public QWidget {
  public:
    bool custom{};
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    using Result = long;
#else
    using Result = qintptr;
#endif
    bool nativeEvent(const QByteArray &type, void *message, Result *result) override {
        if (custom && static_cast<MSG *>(message)->message == WM_NCCALCSIZE) {
            *result = 0;
            return true;
        }
        return QWidget::nativeEvent(type, message, result);
    }
};

static int clientTest(styler::AdapterProbeV1 probe, styler::AdapterAttachV1 attach) {
    using namespace styler;
    QWidget owner;
    ClientWindow window;
    window.resize(650,350);
    auto *column = new QVBoxLayout(&window);
    column->setContentsMargins(0,0,0,0);
    column->setSpacing(0);
    auto *body = new QLineEdit("original");
    int closes{}, zooms{}, other{};
    auto makeTitle = [&] {
        auto *title = new PaperTitleBar;
        title->setFixedHeight(36);
        const auto action = [&](void (PaperTitleBar::*request)()) {
            auto *key = new PaperCaptionButton;
            key->setParent(title);
            QObject::connect(key,&QAbstractButton::clicked,title,request);
        };
        action(&PaperTitleBar::maxRestoreRequested);
        action(&PaperTitleBar::closeRequested);
        action(&PaperTitleBar::minimizeRequested);
        QObject::connect(title,&PaperTitleBar::closeRequested,[&] { ++closes; });
        QObject::connect(title,&PaperTitleBar::maxRestoreRequested,[&] { ++zooms; });
        QObject::connect(title,&PaperTitleBar::minimizeRequested,[] {});
        return title;
    };
    auto *title = makeTitle();
    column->addWidget(title);
    column->addWidget(body);
    AdapterContextV1 ctx;
    ctx.window = reinterpret_cast<HWND>(window.winId());
    ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.adapterId = QT_VERSION_MAJOR == 5 ? Qt5WidgetsAdapter : Qt6WidgetsAdapter;
    window.show();
    flush();
    const auto hwnd = ctx.window;
    const auto initial = GetWindowLongW(hwnd,GWL_STYLE);
    REQUIRE((initial & WS_CAPTION) == WS_CAPTION);
    REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED && !title->layout());
    window.showMaximized();
    flush();
    REQUIRE(IsZoomed(hwnd) && probe(&ctx) == ERROR_NOT_SUPPORTED && !title->layout());
    window.showNormal();
    flush();
    window.custom = true;
    SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    flush();
    WINDOWINFO info{sizeof(info)};
    GetWindowInfo(hwnd,&info);
    std::printf("custom style=%lx flags=%x covers=%d margins=%d title=%dx%d native=%d keys=%d body=%d\n",
        info.dwStyle, unsigned(window.windowFlags()), EqualRect(&info.rcWindow,&info.rcClient),
        column->contentsMargins().left(),title->width(),title->height(),bool(title->internalWinId()),
        int(title->findChildren<PaperCaptionButton *>().size()),body->isVisible());
    REQUIRE(probe(&ctx) == ERROR_SUCCESS && !title->layout());
    auto *help = new QPushButton("Inspect",title);
    QObject::connect(help,&QAbstractButton::clicked,[&]{ ++other; });
    help->show();
    REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED && !title->layout() && help->isEnabled());
    help->click();
    delete help;
    auto *existing = new QHBoxLayout(title);
    REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED && title->layout()==existing);
    delete existing;
    body->setSelection(1,4);
    REQUIRE(attach(&ctx) == ERROR_SUCCESS);
    flush();
    REQUIRE(title->ready() && body->selectedText()=="rigi" && other==1);
    auto border = [&] { return GetPropW(hwnd,DwmCaption::borderKey); };
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0) &&
        !(contrast.dwFlags&HCF_HIGHCONTRASTON)) {
        REQUIRE(border());
        COLORREF color = RGB(26,51,87), actual{};
        REQUIRE(SUCCEEDED(DwmCaption::SetAttribute(hwnd,DWMWA_BORDER_COLOR,&color,sizeof(color))));
        SendMessageW(hwnd,WM_DWMCOLORIZATIONCOLORCHANGED,0,0);
        REQUIRE(DwmCaption::Requested(hwnd,actual) && actual==color);
    }
    TITLEBARINFOEX native{sizeof(native)};
    SendMessageW(hwnd,WM_GETTITLEBARINFOEX,0,LPARAM(&native));
    for (int role : {2,3,5})
        REQUIRE(IsRectEmpty(&native.rgrect[role]) &&
                native.rgstate[role]==(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE));
    auto light = [&](int i) { return qobject_cast<QAbstractButton *>(title->lights()->layout()->itemAt(i)->widget()); };
    auto *green = light(2);
    auto change = QObject::connect(green,&QAbstractButton::released,[&]{ window.setLayoutDirection(Qt::RightToLeft); });
    green->click();
    QObject::disconnect(change);
    flush();
    REQUIRE(!zooms && title->ready());
    SetWindowLongW(hwnd,GWL_STYLE,GetWindowLongW(hwnd,GWL_STYLE)|WS_DLGFRAME);
    flush();
    REQUIRE(!(GetWindowLongW(hwnd,GWL_STYLE)&WS_DLGFRAME) && title->ready());
    title->findChildren<PaperCaptionButton *>().front()->raise();
    light(2)->click();
    REQUIRE(zooms==1);
    auto *editor = new QPushButton("More",title);
    QObject::connect(editor,&QAbstractButton::clicked,[&]{ ++other; });
    editor->show();
    flush();
    REQUIRE(!title->layout() && editor->isVisible() && editor->isEnabled() && (GetWindowLongW(hwnd,GWL_STYLE)&WS_DLGFRAME));
    REQUIRE(!border());
    editor->click();
    delete editor;
    flush();
    REQUIRE(other==2 && title->ready());
    auto *next = makeTitle();
    auto *old = column->replaceWidget(title,next);
    delete old;
    title->hide();
    next->show();
    flush();
    REQUIRE(!title->layout() && next->ready() && body->selectedText()=="rigi");
    delete title;
    title=next;
    light(0)->click();
    REQUIRE(closes==1);
    REQUIRE(SendMessageW(hwnd,DetachMessage(),WPARAM(ctx.owner),0)==Acknowledged);
    flush();
    REQUIRE(!border() && !title->layout() && (GetWindowLongW(hwnd,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && column->count()==2);
    for(auto *key:title->findChildren<PaperCaptionButton *>()) REQUIRE(key->isEnabled() && key->isVisible());
    return 0;
}

// A frameless title can have a close command and a visually identical
// business control. No QAction, QAbstractButton or fixed button position.
class Tile final : public QWidget {
    Q_OBJECT
  public:
    explicit Tile(const char *name) {
        setObjectName(name);
        auto *content = new QHBoxLayout(this);
        content->addWidget(new QLabel("symbol"));
    }
  signals:
    void clicked();
};

static int compositeTest(styler::AdapterProbeV1 probe, styler::AdapterAttachV1 attach) {
    using namespace styler;
    QWidget owner;
    const bool automatic = !probe && !attach;
    QWidget window(automatic ? nullptr : &owner, Qt::Window | Qt::FramelessWindowHint | Qt::WindowCloseButtonHint);
    REQUIRE(window.windowFlags().testFlag(Qt::FramelessWindowHint));
    auto *column = new QVBoxLayout(&window);
    column->setContentsMargins(0, 0, 0, 0);
    auto *header = new QWidget;
    header->setObjectName("windowTitleBar");
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(0, 0, 0, 0);
    auto *options = new Tile("networkOptions");
    auto *close = new Tile("windowCloseButton");
    row->addWidget(new QLabel("Heading"), 1);
    row->addWidget(close);
    row->addWidget(options);
    column->addWidget(header);
    column->addWidget(new QLineEdit("Document"));
    column->addStretch();
    window.resize(480, 200);
    window.setWindowTitle("Composite caption contract");
    int reds{}, commands{};
    QObject::connect(options, &Tile::clicked, [&] { ++commands; });
    AdapterContextV1 ctx;
    if (!automatic)
        ctx.owner = reinterpret_cast<HWND>(owner.winId());
    ctx.window = reinterpret_cast<HWND>(window.winId());
    ctx.adapterId = QT_VERSION < QT_VERSION_CHECK(6, 0, 0) ? Qt5WidgetsAdapter : Qt6WidgetsAdapter;
    if (!automatic)
        REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED);
    auto link = QObject::connect(close, &Tile::clicked, [&] { ++reds; });
    if (!automatic) {
        close->setObjectName("closeButton");
        REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED);
        close->setObjectName("windowCloseButton");
        options->setObjectName("windowCloseButton");
        REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED);
        options->setObjectName("networkOptions");
        close->setProperty("checkable", true);
        REQUIRE(probe(&ctx) == ERROR_NOT_SUPPORTED);
        close->setProperty("checkable", false);
        std::printf("composite window style=%08lx Qt flags=%08x signal=%d declared=%d\n",
                    GetWindowLongW(ctx.window, GWL_STYLE), int(window.windowFlags()),
                    close->metaObject()->indexOfSignal("clicked()"), QWidget::staticMetaObject.methodCount());
        REQUIRE(probe(&ctx) == ERROR_SUCCESS);
        REQUIRE(attach(&ctx) == ERROR_SUCCESS);
    }
    auto lights = [&] { return header->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly); };
    if (!automatic)
        REQUIRE(lights() && close->isHidden() && !close->isEnabled() && options->isEnabled());
    window.show();
    const bool firstShow = lights() != nullptr;
    flush();
    if (automatic) {
        QElapsedTimer deadline;
        deadline.start();
        while (!lights() && deadline.elapsed() < 2500) {
            flush();
            QThread::msleep(10);
        }
        const auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(ctx.window, AdapterProperty));
        std::printf("automatic firstShow=%d adapter=%llu style=%08lx\n", firstShow, adapter,
                    GetWindowLongW(ctx.window, GWL_STYLE));
        REQUIRE(adapter == ctx.adapterId && GetPropW(ctx.window, OwnerLeaseProperty));
        REQUIRE(lights() && close->isHidden() && !close->isEnabled() && options->isEnabled());
    }
    REQUIRE(lights() && options->isVisible() && options->isEnabled());
    auto light = [&](int i) { return qobject_cast<QAbstractButton *>(lights()->layout()->itemAt(i)->widget()); };
    REQUIRE(light(0)->isVisible() && light(0)->mapTo(header, QPoint()).x() == 8 &&
            light(1)->isHidden() && light(2)->isHidden());
    light(0)->click();
    REQUIRE(reds == 1 && !commands && window.isVisible());
    options->clicked();
    REQUIRE(commands == 1 && reds == 1);
    if (automatic)
        return 0;
    window.setLayoutDirection(Qt::RightToLeft);
    flush();
    REQUIRE(light(0)->mapTo(header, QPoint()).x() == 8 && !close->isEnabled() && options->isVisible());
    auto change = QObject::connect(light(0), &QAbstractButton::released, [&] {
        close->setObjectName("other");
        close->setObjectName("windowCloseButton");
    });
    light(0)->click();
    QObject::disconnect(change);
    REQUIRE(reds == 1);
    flush();
    REQUIRE(lights());
    QObject::disconnect(link);
    light(0)->click();
    row->invalidate();
    flush();
    REQUIRE(!lights() && reds == 1 && close->isVisible() && close->isEnabled());
    QObject::connect(close, &Tile::clicked, [&] { ++reds; });
    row->invalidate();
    flush();
    REQUIRE(lights() && !close->isEnabled() && close->isHidden());
    light(0)->click();
    REQUIRE(reds == 2 && commands == 1);
    REQUIRE(SendMessageW(ctx.window, DetachMessage(), WPARAM(ctx.owner), 0) == Acknowledged);
    flush();
    REQUIRE(!lights() && close->isVisible() && close->isEnabled() && options->isVisible() && options->isEnabled());
    return 0;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    auto args = app.arguments();
    if (args.size() == 2 && args[1] == "--automatic-composite")
        return compositeTest(nullptr, nullptr);
    REQUIRE((args.size() == 3 || (args.size() == 4 && (args[3] == "--client" || args[3] == "--composite"))) &&
            !std::strcmp(qVersion(), args[2].toLatin1().constData()));
    std::printf("Qt runtime %s\n", qVersion());
    using namespace styler;
    auto module = LoadLibraryW(args[1].toStdWString().c_str());
    REQUIRE(module);
    auto attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(module, "MacdowsTitleLayoutAttachV1"));
    auto probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(module, "MacdowsTitleLayoutProbeV1"));
    REQUIRE(attach && probe);
    if (args.size() == 4 && args[3] == "--composite") return compositeTest(probe, attach);
    if (args.size() == 4) return clientTest(probe,attach);
    QWidget owner;
    QWidget window(&owner, Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint |
                           Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    auto *vertical = new QVBoxLayout(&window);
    vertical->setContentsMargins(0, 0, 0, 0);
    auto *title = new PaperTitleBar;
    auto *row = new QHBoxLayout(title);
    row->setContentsMargins(0, 0, 0, 0);
    auto *help = new QPushButton("Help");
    row->addWidget(help);
    row->addStretch();
    auto *max = new PaperCaptionButton;
    auto *close = new PaperCaptionButton;
    auto *min = new PaperCaptionButton;
    row->addWidget(max);
    row->addWidget(close);
    row->addWidget(min);
    title->setMinimumHeight(36);
    auto *input = new QLineEdit("preserved");
    vertical->addWidget(title);
    vertical->addWidget(input);
    vertical->addStretch();
    window.resize(720, 310);
    int reds{}, yellows{}, greens{}, helpers{};
    QObject::connect(max, &QPushButton::clicked, title, &PaperTitleBar::maxRestoreRequested);
    QObject::connect(min, &QPushButton::clicked, title, &PaperTitleBar::minimizeRequested);
    auto closeLink = QObject::connect(close, &QPushButton::clicked, title, &PaperTitleBar::closeRequested);
    QObject::connect(title, &PaperTitleBar::closeRequested, [&] { ++reds; });
    QObject::connect(title, &PaperTitleBar::minimizeRequested, [&] { ++yellows; });
    QObject::connect(help, &QPushButton::clicked, [&] { ++helpers; });
    AdapterContextV1 context;
    context.owner = reinterpret_cast<HWND>(owner.winId());
    context.window = reinterpret_cast<HWND>(window.winId());
    context.adapterId = QT_VERSION < QT_VERSION_CHECK(6, 0, 0) ? Qt5WidgetsAdapter : Qt6WidgetsAdapter;
    REQUIRE(probe(&context) == ERROR_NOT_SUPPORTED && !title->lights() && close->isEnabled());
    auto zoom = QObject::connect(title, &PaperTitleBar::maxRestoreRequested, [&] { ++greens; });
    row->insertWidget(3, new QPushButton("Inspect", title));
    auto *mixed = row->itemAt(3)->widget();
    REQUIRE(probe(&context) == ERROR_NOT_SUPPORTED && !title->lights() && mixed->isEnabled());
    delete mixed;
    close->setCheckable(true);
    REQUIRE(probe(&context) == ERROR_NOT_SUPPORTED);
    close->setCheckable(false);
    QObject::disconnect(closeLink);
    REQUIRE(probe(&context) == ERROR_NOT_SUPPORTED && !title->lights());
    QObject::connect(close, &QPushButton::clicked, title, &PaperTitleBar::closeRequested);
    REQUIRE(probe(&context) == ERROR_SUCCESS && !title->lights() && close->isEnabled());
    REQUIRE(attach(&context) == ERROR_SUCCESS);
    title->inspect = true;
    window.show();
    flush();
    title->repaint();
    REQUIRE(title->ready() && title->paints && !title->bad);
    QPointer<QWidget> strip = title->lights();
    auto light = [&](int i) { return qobject_cast<QAbstractButton *>(title->lights()->layout()->itemAt(i)->widget()); };
    input->setSelection(1, 4);
    light(0)->click();
    REQUIRE(reds == 1 && !yellows && !greens && !helpers);
    light(1)->click();
    light(2)->click();
    help->click();
    REQUIRE(reds == 1 && yellows == 1 && greens == 1 && helpers == 1 && input->selectedText() == "rese");
    // Restacking a hidden widget changes QObject::children(), not the
    // title layout, its signal wiring, or any command's identity.
    max->raise();
    light(0)->click();
    const bool restacked = reds == 2 && !title->bad && strip == title->lights();
    std::printf("restacked close total=%d\n", reds);
    REQUIRE(restacked);
    flush();
    window.setLayoutDirection(Qt::RightToLeft);
    title->repaint();
    flush();
    std::printf("mirrored ready=%d bad=%d retained=%d\n", title->ready(), title->bad, strip == title->lights());
    REQUIRE(title->ready() && !title->bad && strip == title->lights());
    auto *red = light(0);
    auto skin = QObject::connect(red, &QAbstractButton::released, [&] {
        int i = row->indexOf(min);
        row->removeWidget(min);
        min->setParent(nullptr);
        auto *fresh = new PaperCaptionButton;
        QObject::connect(fresh, &QPushButton::clicked, title, &PaperTitleBar::minimizeRequested);
        row->insertWidget(i, fresh);
        auto *retired = min;
        min = fresh;
        delete retired;
    });
    red->click();
    QObject::disconnect(skin);
    flush();
    REQUIRE(reds == 2 && title->ready() && !title->bad && strip == title->lights());
    light(1)->click();
    REQUIRE(yellows == 2 && !min->isEnabled());
    flush();
    title->inspect = false;
    QObject::disconnect(zoom);
    light(2)->click();
    REQUIRE(greens == 1);
    flush();
    REQUIRE(!title->lights() && close->isVisible() && close->isEnabled() && help->isEnabled());
    QObject::connect(title, &PaperTitleBar::maxRestoreRequested, [&] { ++greens; });
    row->invalidate();
    flush();
    REQUIRE(title->ready());
    min->setEnabled(false);
    light(0)->click();
    REQUIRE(reds == 2);
    flush();
    REQUIRE(!title->lights() && min->isVisible() && !min->isEnabled() && close->isEnabled());
    min->setEnabled(true);
    flush();
    REQUIRE(title->ready());
    max->hide();
    row->invalidate();
    flush();
    REQUIRE(!title->lights() && max->isHidden() && max->isEnabled() && close->isVisible());
    max->show();
    flush();
    REQUIRE(title->ready() && input->selectedText() == "rese");
    title->inspect = true;
    auto *green = light(2);
    auto flip = QObject::connect(green, &QAbstractButton::released, [&] {
        window.setLayoutDirection(Qt::LeftToRight);
        title->repaint();
    });
    green->click();
    QObject::disconnect(flip);
    flush();
    REQUIRE(greens == 1 && !title->bad && title->ready());
    title->inspect = false;
    REQUIRE(SendMessageW(context.window, DetachMessage(), WPARAM(context.owner), 0) == Acknowledged);
    flush();
    REQUIRE(!title->lights() && max->isVisible() && close->isVisible() && min->isVisible() &&
            max->isEnabled() && close->isEnabled() && min->isEnabled() && input->selectedText() == "rese");
    max->click(); close->click(); min->click(); help->click();
    REQUIRE(greens == 2 && reds == 3 && yellows == 3 && helpers == 2);
    return 0;
}
#include "signal-test.moc"
