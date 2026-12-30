#include <windows.h>
#include "../../protocol.h"
#include <QPushButton>
#include <QComboBox>
#include <QSpinBox>
#include <QTextBrowser>
#include <QKeySequenceEdit>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QSlider>
#include <QDial>
#include <QProgressBar>
#include <QScrollBar>
#include <QSplitter>
#include <QToolBox>
#include <QToolBar>
#include <QStatusBar>
#include <QLabel>
#include <QCheckBox>
#include "../../qt-mdi-commands.h"
#include <QApplication>
#include <QAbstractButton>
#include <QCloseEvent>
#include <QDockWidget>
#include <QDialog>
#include <QTimer>
#include <QFileInfo>
#include <QLayout>
#include <QBoxLayout>
#include <QToolButton>
#include <QPointer>
#include <QLineEdit>
#include <QListWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTabBar>
#include <QHeaderView>
#include <QTreeWidget>
#include <QMainWindow>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QStyleOptionTitleBar>
#include <QStyleFactory>
#include <QProxyStyle>
#include <cstdio>

#define REQUIRE(x)                                                                                                     \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "FAILED %d %s\n", __LINE__, #x);                                                      \
            return 1;                                                                                                  \
        }                                                                                                              \
        std::printf("PASS %s\n", #x);                                                                                  \
        std::fflush(stdout);                                                                                           \
    } while (false)

class StatefulSkin final : public QProxyStyle {
    Q_OBJECT
    Q_CLASSINFO("MacdowsMdiTitle", "StateV1")
  public:
    Q_INVOKABLE StatefulSkin(QStyle *base, QByteArray state) : QProxyStyle(base) {
        setProperty("MacdowsMdiTitleState", state);
    }
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override {
        const auto extra = property("MacdowsMdiTitleState").toByteArray().toInt();
        return QProxyStyle::pixelMetric(metric, option, widget) + (metric == PM_TitleBarHeight ? extra : 0);
    }
};

class StandardSkin : public QProxyStyle {
    Q_OBJECT
    Q_CLASSINFO("MacdowsMdiTitle", "StandardV1")
  public:
    Q_INVOKABLE explicit StandardSkin(QStyle *base) : QProxyStyle(base) {}
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override {
        return QProxyStyle::pixelMetric(metric, option, widget) + (metric == PM_TitleBarHeight ? 7 : 0);
    }
};

namespace {
class Editor final : public QLineEdit {
  public:
    int requests{};
    void closeEvent(QCloseEvent *event) override {
        ++requests;
        event->ignore();
    }
};
void flush() {
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}
QAbstractButton *button(QWidget *row, int index = 0) {
    auto *layout = row ? row->layout() : nullptr;
    auto *item = layout ? layout->itemAt(index) : nullptr;
    return item ? qobject_cast<QAbstractButton *>(item->widget()) : nullptr;
}
bool first(QWidget *row, int frameInset = 0) {
    auto *key = button(row);
    auto *dock = row ? qobject_cast<QDockWidget *>(row->parentWidget()) : nullptr;
    const bool vertical = dock && dock->features().testFlag(QDockWidget::DockWidgetVerticalTitleBar);
    return key && key->isVisible() && key->isEnabled() && key->x() == frameInset + (vertical ? 0 : 8) &&
           row->childAt(key->mapTo(row, key->rect().center())) == key;
}
class PanelPaint final : public QObject {
  public:
    QDockWidget *dock{};
    QAbstractButton *oldClose{};
    int paints{}, invalid{}, nativePaints{}, hides{};
    bool checkStock{};
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == dock && event->type() == QEvent::Hide)
            ++hides;
        if (event->type() != QEvent::Paint)
            return false;
        if (object == oldClose)
            ++nativePaints;
        if (object == dock && checkStock) {
            ++paints;
            if (!first(dock->titleBarWidget()) || oldClose->isEnabled() || !oldClose->isHidden())
                ++invalid;
        }
        return false;
    }
};

class StylePaint final : public QObject {
  public:
    QPointer<QStyle> expected;
    int paints{}, bad{}, hides{};
    bool eventFilter(QObject *target, QEvent *event) override {
        if (!expected)
            return false;
        auto *doc = qobject_cast<QMdiSubWindow *>(target);
        if (!doc)
            return false;
        if (event->type() == QEvent::Hide)
            ++hides;
        if (event->type() != QEvent::Paint)
            return false;
        ++paints;
        auto *proxy = qobject_cast<QProxyStyle *>(doc->style());
        auto *row = doc->layout()->menuBar();
        QStyleOptionTitleBar options;
        options.initFrom(doc);
        options.titleBarFlags = doc->windowFlags();
        if (!proxy || proxy->baseStyle() == expected || proxy->baseStyle()->metaObject() != expected->metaObject() ||
            !row || !first(row, doc->contentsMargins().left()) || doc->widget()->geometry() != doc->contentsRect() ||
            !doc->style()->subControlRect(QStyle::CC_TitleBar, &options, QStyle::SC_TitleBarCloseButton, doc).isEmpty()) {
            ++bad;
            if (auto *key = button(row))
                std::printf("first left=%d frame=%d rowInset=%d enabled=%d hit=%d\n", key->x(),
                            doc->contentsMargins().left(), row->layout()->contentsMargins().left(), int(key->isEnabled()),
                            int(doc->childAt(key->mapTo(doc, key->rect().center())) == key));
            std::printf("paint style=%s wanted=%s row=%d first=%d fit=%d\n", doc->style()->metaObject()->className(),
                        expected->metaObject()->className(), int(row != nullptr),
                        int(first(row, doc->contentsMargins().left())), int(doc->widget()->geometry() == doc->contentsRect()));
        }
        return false;
    }
};

// No Q_OBJECT. Checking only the Qt meta-object would mistake this class
// for a plain QProxyStyle and drop its custom behavior.
class ApplicationSkin final : public QProxyStyle {
  public:
    using QProxyStyle::QProxyStyle;
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override {
        return QProxyStyle::pixelMetric(metric, option, widget) + (metric == PM_TitleBarHeight ? 5 : 0);
    }
};

int checkModalReturn() {
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    auto *bar = host.menuBar();
    auto *edit = bar->addMenu("File")->addAction("Edit");
    int edits{};
    QObject::connect(edit, &QAction::triggered, [&] { ++edits; });
    host.resize(800, 530);
    auto *body = new Editor;
    body->setText("preserve");
    auto *one = area->addSubWindow(body);
    host.show();
    one->showMaximized();
    flush();
    auto row = [&]() -> QWidget * {
        if (!bar->isRightToLeft())
            return bar->cornerWidget(Qt::TopLeftCorner);
        auto *group = bar->cornerWidget(Qt::TopRightCorner);
        auto *line = group ? group->layout() : nullptr;
        return line && line->count() == 1 ? line->itemAt(0)->widget() : nullptr;
    };
    auto *menu = one->systemMenu();
    const auto actions = menu->actions();
    for (auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        bar->setLayoutDirection(direction);
        flush();
        QPointer<QWidget> line = row(), group = one->maximizedButtonsWidget();
        QPointer<QAbstractButton> red = button(line);
        REQUIRE(group && red && first(line) && area->activeSubWindow() == one);
        body->selectAll();
        const int previous = body->requests;
        bool shown{};
        QDialog dialog(&host);
        dialog.setWindowModality(Qt::WindowModal);
        auto during = QObject::connect(red, &QAbstractButton::released, [&] {
            QTimer::singleShot(0, &dialog, [&] {
                shown = QApplication::activeModalWidget() == &dialog && line && row() == line;
                dialog.reject();
            });
            dialog.exec();
        });
        red->click();
        QObject::disconnect(during);
        flush();
        REQUIRE(shown && line && row() == line && red && red == button(line) && first(line));
        REQUIRE(group && group == one->maximizedButtonsWidget() && one->systemMenu() == menu &&
                menu->actions() == actions && body->requests == previous && one->isMaximized());
        if (direction == Qt::LeftToRight) {
            REQUIRE(group->isHidden() && !group->isEnabled());
        } else {
            QStyleOptionComplex opt;
            opt.initFrom(group);
            opt.subControls = QStyle::SC_MdiCloseButton;
            REQUIRE(group->isVisible() && group->style()->subControlRect(
                QStyle::CC_MdiControls, &opt, QStyle::SC_MdiCloseButton, group).isEmpty());
        }
        // Some Qt versions return to the same document before it is
        // active. Test the blocked command separately from the next click.
        std::printf("modal rtl=%d active=%d current=%d selected=%d\n", int(bar->isRightToLeft()),
                    int(area->activeSubWindow() == one), int(area->currentSubWindow() == one),
                    body->selectedText().size() == 8);
        if (!area->activeSubWindow()) {
            red->click();
            REQUIRE(body->requests == previous && area->currentSubWindow() == one);
            host.activateWindow();
            area->setActiveSubWindow(one);
            flush();
        }
        REQUIRE(area->activeSubWindow() == one && line && row() == line && red && red == button(line));
        red->click();
        edit->trigger();
        REQUIRE(body->requests == previous + 1);
        REQUIRE(body->selectedText() == "preserve" && body->isVisible());
    }
    REQUIRE(edits == 2);
    // A real document switch during release must still retire the old lights.
    auto *other = new Editor;
    auto *two = area->addSubWindow(other);
    flush();
    QPointer<QAbstractButton> old = button(row());
    REQUIRE(old && area->activeSubWindow() == one);
    auto replace = QObject::connect(old, &QAbstractButton::released, [&] {
        two->showMaximized();
        area->setActiveSubWindow(two);
    });
    old->click();
    QObject::disconnect(replace);
    flush();
    REQUIRE(first(row()) && button(row()) != old && area->activeSubWindow() == two);
    REQUIRE(body->requests == 2 && !other->requests);
    button(row())->click();
    REQUIRE(body->requests == 2 && other->requests == 1 && two->isMaximized());
    area->setActiveSubWindow(one);
    flush();
    REQUIRE(first(row()) && area->activeSubWindow() == one && one->systemMenu() == menu);
    return 0;
}

int checkViewSheet(bool form = false, bool ranges = false, bool pages = false, bool scoped = false, bool navigation = false, bool bars = false, bool menus = false) {
    const bool treeParts = qApp->arguments().contains("--tree-parts-sheet");
    const bool toolsPage = qApp->arguments().contains("--editor-tools-sheet");
    QString sheet = "QMdiSubWindow { color: #345678 } "
                          "QAbstractItemView { color: #123456; alternate-background-color: #def } "
                          "QMdiSubWindow QTreeView, QTableWidget, QListView { selection-background-color: #357 } "
                          "QTreeWidget::item:selected, QListWidget::item:hover { color: #fed }";
    if (treeParts)
        sheet += " QTreeView::branch:has-siblings:!adjoins-item, QTreeWidget::branch:closed:has-children { color: #134 } "
                 "QAbstractItemView::indicator:checked, QTreeView::branch:open { background-color: #eef } "
                 "QTableCornerButton::section, QHeaderView::up-arrow { color: #237 }";
    if (toolsPage)
        sheet += " QMdiSubWindow QTextBrowser#preview { color: #357; selection-background-color: #fed } "
                 "QKeySequenceEdit, QDialogButtonBox { background-color: #eee } "
                 "QComboBox::drop-down:!editable, QSpinBox::up-button:enabled { color: #234 } "
                 "QCheckBox::indicator:checked, QGroupBox::title { color: #425 } "
                 "QSlider::handle:horizontal:hover, QProgressBar::chunk { background-color: #392 }";
    if (form)
        sheet += " QMdiSubWindow QComboBox, QAbstractSpinBox { color: rgb(34, 85, 136) } "
                 "QCheckBox:checked, QPushButton { color: #813456 } QPushButton:hover { color: #333 }";
    if (ranges)
        sheet += " QMdiSubWindow QGroupBox:checked, QSlider, QDial { color: #357 } "
                 "QProgressBar { color: #456 }";
    if (pages)
        sheet += " QMdiSubWindow QTabWidget, QTabBar { color: #135 } "
                 "QTabBar::tab:selected, QHeaderView::section:hover { background-color: #cef }";
    if (navigation)
        sheet += " QMdiSubWindow QScrollBar:vertical, QToolBox { color: #153 } "
                 "QScrollBar::handle:vertical:hover, QSplitter::handle:horizontal { background-color: #abc } "
                 "QToolBox::tab:selected { color: #321 }";
    if (menus)
        sheet += " QMenuBar#mainMenu, QMenu { color: #153 } QMenuBar::item:selected { background-color: #def } "
                 "QMenu::item:disabled, QMenu::separator { color: #555 } "
                 "QMenu#view::indicator:checked { background-color: #bce }";
    if (bars)
        sheet += " QToolBar#edit:horizontal, QStatusBar { background-color: #def } "
                 "QToolBar::separator, QStatusBar::item { color: #357 } "
                 "QMdiSubWindow QToolBar#edit > QToolButton, QStatusBar > QLabel { color: #137 }";
    if (scoped)
        sheet += " /* Table defaults */ QMdiArea QMdiSubWindow QWidget#details > QTableWidget#records "
                 "{ selection-color: #cda; /* selected text */ } "
                 "QWidget#details > QListWidget#summary::item:hover { color: #345 }";
    qApp->setStyleSheet(sheet);
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(840, 480);
    auto *body = new QWidget;
    auto *stack = new QVBoxLayout(body);
    QTextBrowser *preview = nullptr;
    QKeySequenceEdit *shortcut = nullptr;
    QDialogButtonBox *buttons = nullptr;
    int accepted = 0;
    if (toolsPage) {
        stack->addWidget(preview = new QTextBrowser);
        preview->setObjectName("preview");
        preview->setPlainText("Document selection");
        preview->selectAll();
        stack->addWidget(shortcut = new QKeySequenceEdit(QKeySequence("Ctrl+J")));
        stack->addWidget(buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel));
        QObject::connect(buttons, &QDialogButtonBox::accepted, &host, [&] { ++accepted; });
    }
    QMenu *viewMenu = nullptr;
    QAction *details = nullptr;
    QAction *locked = nullptr;
    int commands = 0;
    if (menus) {
        host.menuBar()->setObjectName("mainMenu");
        viewMenu = host.menuBar()->addMenu("View");
        viewMenu->setObjectName("view");
        details = viewMenu->addAction("Details");
        details->setCheckable(true);
        viewMenu->addSeparator();
        locked = viewMenu->addAction("Locked");
        locked->setEnabled(false);
        QObject::connect(details, &QAction::triggered, &host, [&] { ++commands; });
    }
    QComboBox *choice = nullptr;
    QSpinBox *count = nullptr;
    QCheckBox *enabled = nullptr;
    QPushButton *apply = nullptr;
    int clicks = 0;
    if (form) {
        auto *fields = new QHBoxLayout;
        stack->addLayout(fields);
        fields->addWidget(choice = new QComboBox);
        fields->addWidget(count = new QSpinBox);
        fields->addWidget(enabled = new QCheckBox("Enabled"));
        fields->addWidget(apply = new QPushButton("Apply"));
        choice->addItems({"A", "B"});
        choice->setCurrentIndex(1);
        count->setValue(42);
        enabled->setChecked(true);
        QObject::connect(apply, &QAbstractButton::clicked, [&] { ++clicks; });
    }
    QGroupBox *group = nullptr;
    QSlider *slider = nullptr;
    QDial *dial = nullptr;
    QProgressBar *progress = nullptr;
    int updates = 0;
    if (ranges) {
        group = new QGroupBox("Output");
        group->setCheckable(true);
        stack->addWidget(group);
        auto *controls = new QHBoxLayout(group);
        controls->addWidget(slider = new QSlider(Qt::Horizontal));
        controls->addWidget(dial = new QDial);
        controls->addWidget(progress = new QProgressBar);
        QObject::connect(slider, &QSlider::valueChanged, progress, &QProgressBar::setValue);
        QObject::connect(dial, &QDial::valueChanged, slider, &QSlider::setValue);
        QObject::connect(progress, &QProgressBar::valueChanged, [&] { ++updates; });
        dial->setValue(42);
    }
    auto *tree = new QTreeWidget;
    auto *list = new QListWidget;
    auto *table = new QTableWidget(2, 2);
    if (scoped) {
        body->setObjectName("details");
        table->setObjectName("records");
        list->setObjectName("summary");
    }
    QTabWidget *tabs = nullptr;
    int switches = 0;
    if (pages) {
        tabs = new QTabWidget;
        tabs->addTab(new QWidget, "Data");
        tabs->addTab(new QWidget, "Options");
        tabs->setCurrentIndex(1);
        stack->addWidget(tabs);
        QObject::connect(tabs, &QTabWidget::currentChanged, [&] { ++switches; });
    }
    QToolButton *pin = nullptr;
    QLabel *state = nullptr;
    int toggles = 0;
    if (bars) {
        auto *tools = new QToolBar;
        tools->setObjectName("edit");
        auto *action = tools->addAction("Pin");
        action->setCheckable(true);
        tools->addSeparator();
        pin = qobject_cast<QToolButton *>(tools->widgetForAction(action));
        REQUIRE(pin);
        pin->setObjectName("businessPin");
        auto *status = new QStatusBar;
        state = new QLabel("Ready");
        state->setObjectName("businessState");
        status->addPermanentWidget(state);
        stack->addWidget(tools);
        stack->addWidget(status);
        QObject::connect(action, &QAction::toggled, state, [&, state](bool on) {
            ++toggles;
            state->setText(on ? "Pinned" : "Ready");
        });
    }
    QToolBox *box = nullptr;
    QSplitter *split = nullptr;
    if (navigation) {
        split = new QSplitter(Qt::Horizontal);
        box = new QToolBox;
        box->addItem(new QWidget, "Overview");
        box->addItem(new QWidget, "Details");
        box->setCurrentIndex(1);
        split->addWidget(box);
        split->addWidget(tree);
        stack->addWidget(split);
    } else stack->addWidget(tree);
    stack->addWidget(list);
    stack->addWidget(table);
    auto *node = new QTreeWidgetItem(tree, QStringList{"selected"});
    tree->setCurrentItem(node);
    if (treeParts) {
        node->setCheckState(0, Qt::Checked);
        new QTreeWidgetItem(node, QStringList{"leaf"});
        node->setExpanded(true);
        table->horizontalHeader()->setSortIndicator(1, Qt::DescendingOrder);
        table->horizontalHeader()->setSortIndicatorShown(true);
    }
    if (navigation)
        for (int i = 0; i < 100; ++i) list->addItem(QString::number(i));
    list->addItem("original");
    list->setCurrentRow(0);
    table->setItem(1, 1, new QTableWidgetItem("cell"));
    table->setCurrentCell(1, 1);
    auto *doc = area->addSubWindow(body);
    doc->resize(480, 360);
    auto *menu = doc->systemMenu();
    const auto actions = menu->actions();
    doc->show();
    host.show();
    flush();
    auto row = [&] { return doc->layout()->menuBar(); };
    QPointer<QWidget> line = row();
    REQUIRE(first(line, doc->contentsMargins().left()));
    QPointer<QAbstractButton> red = button(line);
    auto intact = [&] {
        QStyleOptionTitleBar opt;
        opt.initFrom(doc);
        opt.titleBarFlags = doc->windowFlags();
        return line && row() == line && red && red == button(line) && first(line, doc->contentsMargins().left()) &&
               doc->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, doc).isEmpty() &&
               menu == doc->systemMenu() && menu->actions() == actions && body->geometry() == doc->contentsRect();
    };
    REQUIRE(intact());
    for (QAbstractItemView *view : QList<QAbstractItemView *>{tree, list, table}) {
        REQUIRE(view->palette().color(QPalette::Text) == QColor("#123456"));
        REQUIRE(view->palette().color(QPalette::Highlight) == QColor("#335577"));
    }
    if (navigation) {
        REQUIRE(list->verticalScrollBar()->maximum() > 5);
        list->verticalScrollBar()->setValue(5);
    }
    if (menus) {
        REQUIRE(viewMenu != menu && host.menuBar()->actions().contains(viewMenu->menuAction()));
        REQUIRE(viewMenu->palette().color(QPalette::WindowText) == QColor("#115533"));
        details->trigger();
        REQUIRE(details->isChecked() && commands == 1 && !locked->isEnabled() && intact());
    }
    if (bars) {
        REQUIRE(pin->palette().color(QPalette::ButtonText) == QColor("#113377"));
        REQUIRE(state->palette().color(QPalette::WindowText) == QColor("#113377"));
        pin->click();
        REQUIRE(toggles == 1 && pin->isChecked() && state->text() == "Pinned" && intact());
    }
    auto change = QObject::connect(red, &QAbstractButton::released, [&] {
        QString changed = scoped ? "QWidget#details>QTableWidget#records { background-color: #abc }"
                                 : "QTableView { background-color: #abc; selection-color: #789 }";
        if (treeParts) changed += " QMdiSubWindow QTreeWidget::branch:open:adjoins-item { color: #264 } "
                                 "QTreeView::indicator:unchecked, QHeaderView::down-arrow { background-color: #efc }";
        if (menus) changed += " QMenu#view { color: #294 } QMenu::item:selected:!disabled { background-color: #123 }";
        if (bars) changed += " QToolButton#businessPin:checked, QLabel#businessState { color: #294 }";
        if (navigation) changed += " QScrollBar { color: #264 } QScrollBar::sub-page:vertical { background-color: #ccc }";
        if (toolsPage) changed += " QTextBrowser#preview { color: #254 } QDialogButtonBox > QPushButton:default { color: #469 } "
                                  "QSpinBox::down-arrow:!pressed, QSlider::groove:vertical { background-color: #ade }";
        if (pages) changed += " QHeaderView { color: #246 } QTabBar::tab:!selected { color: #579 }";
        if (ranges) changed += " QProgressBar { color: #248 } QSlider:disabled { color: #bbb }";
        if (form) changed += " QSpinBox { color: rgba(51,34,17,128) } QComboBox:disabled { background-color: transparent }";
        host.setStyleSheet(changed);
        doc->repaint();
    });
    red->click();
    QObject::disconnect(change);
    flush();
    REQUIRE(doc->isVisible() && intact() && table->palette().color(QPalette::Base) == QColor("#aabbcc"));
    if (treeParts) {
        REQUIRE(node->isSelected() && node->isExpanded() && node->checkState(0) == Qt::Checked);
        node->setExpanded(false);
        node->setCheckState(0, Qt::Unchecked);
        table->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder);
        REQUIRE(!node->isHidden() && !node->isExpanded() && node->checkState(0) == Qt::Unchecked &&
                table->horizontalHeader()->sortIndicatorSection() == 0 && intact());
    }
    if (menus) {
        REQUIRE(viewMenu->palette().color(QPalette::WindowText) == QColor("#229944"));
        REQUIRE(viewMenu->actions().size() == 3 && viewMenu->actions()[1]->isSeparator());
        REQUIRE(details->isChecked() && !locked->isEnabled() && commands == 1);
        details->trigger();
        REQUIRE(!details->isChecked() && commands == 2 && intact());
        doc->setStyleSheet("QMenu::item { padding: 8px }");
        flush();
        REQUIRE(!row() && !red && menu == doc->systemMenu() && menu->actions() == actions);
        doc->setStyleSheet({});
        flush();
        line = row();
        REQUIRE(line);
        red = button(line);
        REQUIRE(intact() && viewMenu->actions().first() == details);
    }
    if (bars) {
        REQUIRE(state->palette().color(QPalette::WindowText) == QColor("#229944"));
        REQUIRE(toggles == 1 && pin->isChecked() && state->text() == "Pinned");
        pin->click();
        REQUIRE(toggles == 2 && !pin->isChecked() && state->text() == "Ready" && intact());
        doc->setStyleSheet("QToolBar > QToolButton, QLabel { color: #567 }");
        flush();
        REQUIRE(!row() && !red);
        doc->setStyleSheet("QToolButton { color: #567 }");
        flush();
        REQUIRE(!row());
        doc->setStyleSheet({});
        flush();
        line = row();
        REQUIRE(line);
        red = button(line);
        REQUIRE(intact());
    }
    if (navigation) {
        REQUIRE(list->verticalScrollBar()->value() == 5 && box->currentIndex() == 1);
        REQUIRE(split->count() == 2 && split->widget(1) == tree);
        box->setCurrentIndex(0);
        list->verticalScrollBar()->triggerAction(QAbstractSlider::SliderSingleStepAdd);
        REQUIRE(box->currentIndex() == 0 && list->verticalScrollBar()->value() == 6 && intact());
    }
    if (scoped) {
        REQUIRE(table->palette().color(QPalette::HighlightedText) == QColor("#ccddaa"));
        REQUIRE(list->palette().color(QPalette::Base) != table->palette().color(QPalette::Base));
        table->setObjectName("other");
        doc->setStyleSheet("QTableWidget#other { color: #234 }");
        flush();
        REQUIRE(intact() && table->palette().color(QPalette::Text) == QColor("#223344"));
    }
    if (pages) {
        REQUIRE(tabs->currentIndex() == 1 && !switches &&
                tabs->tabBar()->palette().color(QPalette::WindowText) == QColor("#113355"));
        REQUIRE(table->horizontalHeader()->palette().color(QPalette::WindowText) == QColor("#224466"));
        tabs->setCurrentIndex(0);
        table->horizontalHeader()->moveSection(0, 1);
        REQUIRE(switches == 1 && table->horizontalHeader()->visualIndex(0) == 1 && intact());
    }
    if (form) {
        REQUIRE(choice->palette().color(QPalette::ButtonText) == QColor("#225588"));
        REQUIRE(count->palette().color(QPalette::Text) == QColor(51,34,17,128));
        REQUIRE(apply->palette().color(QPalette::ButtonText) == QColor("#813456"));
        apply->click();
        REQUIRE(clicks == 1 && enabled->isChecked() && choice->currentIndex() == 1 && count->value() == 42);
    }
    if (ranges) {
        REQUIRE(group->isChecked() && updates == 1 && progress->value() == 42);
        REQUIRE(progress->palette().color(QPalette::Text) == QColor("#224488"));
        group->setChecked(false);
        REQUIRE(!dial->isEnabled() && !slider->isEnabled() && intact());
        group->setChecked(true);
        dial->setValue(73);
        REQUIRE(slider->value() == 73 && progress->value() == 73 && updates == 2);
    }
    if (toolsPage) {
        REQUIRE(preview->textCursor().selectedText() == "Document selection" &&
                preview->palette().color(QPalette::Text) == QColor("#225544"));
        REQUIRE(shortcut->keySequence() == QKeySequence("Ctrl+J") && !accepted);
        buttons->button(QDialogButtonBox::Ok)->click();
        REQUIRE(accepted == 1 && intact() && doc->isVisible());
    }
    doc->setStyleSheet("QListWidget { color: #321 }");
    flush();
    REQUIRE(intact() && list->palette().color(QPalette::Text) == QColor("#332211"));
    doc->setStyleSheet(scoped ? "QTreeView { color: #456 } /* business */ QMdiSubWindow QToolButton { min-width: 300px }"
                              : "QTreeView { color: #456 } QToolButton { min-width: 300px }");
    flush();
    REQUIRE(!row() && !red && !doc->testAttribute(Qt::WA_SetStyle));
    doc->setStyleSheet({});
    flush();
    REQUIRE(first(row(), doc->contentsMargins().left()) && menu == doc->systemMenu() && menu->actions() == actions);
    if (form) {
        apply->click();
        REQUIRE(clicks == 2 && enabled->isChecked() && choice->currentIndex() == 1 && count->value() == 42);
    }
    REQUIRE(node->isSelected() && list->currentRow() == 0 && table->item(1, 1)->isSelected());
    if (pages)
        REQUIRE(tabs->currentIndex() == 0 && switches == 1 && table->horizontalHeader()->visualIndex(0) == 1);
    QPointer<QMdiSubWindow> remaining = doc;
    button(row())->click();
    flush();
    REQUIRE(!remaining || !remaining->isVisible());
    return 0;
}

int checkStatefulSkin() {
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(840, 540);
    auto *editor = new Editor;
    editor->setText("original selection");
    editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *doc = area->addSubWindow(editor);
    doc->resize(480, 240);
    auto *skin = new StatefulSkin(QStyleFactory::create("Fusion"), "7");
    auto *outer = new QProxyStyle(skin);
    outer->setParent(&host);
    QPushButton business(&host);
    business.setStyle(outer);
    int clicks = 0;
    QObject::connect(&business, &QPushButton::clicked, [&] { ++clicks; });
    doc->setStyle(outer);
    auto actions = doc->systemMenu()->actions();
    host.show();
    flush();
    editor->setSelection(0, 8);
    auto row = [&] { return doc->layout()->menuBar(); };
    auto ready = [&](int height) {
        QStyleOptionTitleBar opt;
        opt.initFrom(doc);
        opt.titleBarFlags = doc->windowFlags();
        return first(row(), doc->contentsMargins().left()) && editor->geometry() == doc->contentsRect() &&
            doc->style()->pixelMetric(QStyle::PM_TitleBarHeight, &opt, doc) ==
                skin->baseStyle()->pixelMetric(QStyle::PM_TitleBarHeight, &opt, doc) + height &&
            doc->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, doc).isEmpty() &&
            doc->systemMenu()->actions() == actions && business.style() == outer &&
            outer->parent() == &host && outer->baseStyle() == skin && skin->parent() == outer;
    };
    REQUIRE(ready(7));
    QPointer<QAbstractButton> red = button(row());
    auto update = QObject::connect(red, &QAbstractButton::released, [&] {
        skin->setProperty("MacdowsMdiTitleState", QByteArray("12"));
    });
    red->click();
    QObject::disconnect(update);
    flush();
    REQUIRE(ready(12) && red && red == button(row()) && editor->requests == 0);
    doc->setLayoutDirection(Qt::RightToLeft);
    skin->setBaseStyle(QStyleFactory::create("Windows"));
    skin->setProperty("MacdowsMdiTitleState", QByteArray("3"));
    flush();
    business.click();
    REQUIRE(ready(3) && button(row()) == red && clicks == 1 && editor->selectedText() == "original");
    skin->setProperty("MacdowsMdiTitleState", 42);
    flush();
    REQUIRE(!row() && doc->style() == outer && !doc->testAttribute(Qt::WA_LayoutOnEntireRect));
    skin->setProperty("MacdowsMdiTitleState", QByteArray("5"));
    flush();
    REQUIRE(ready(5));
    button(row())->click();
    flush();
    REQUIRE(ready(5) && editor->requests == 1 && clicks == 1);
    return 0;
}

int checkStandardSkin() {
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(780, 520);
    auto *editor = new Editor;
    editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    editor->setText("original selection");
    auto *doc = area->addSubWindow(editor);
    doc->resize(460, 240);
    auto *skin = new StandardSkin(QStyleFactory::create("Fusion"));
    skin->setParent(&host);
    doc->setStyle(skin);
    QPushButton business(&host);
    business.setStyle(skin);
    int clicks{};
    QObject::connect(&business, &QPushButton::clicked, [&] { ++clicks; });
    const auto actions = doc->systemMenu()->actions();
    host.show();
    flush();
    editor->setSelection(0, 8);
    auto row = [&] { return doc->layout()->menuBar(); };
    auto ready = [&] {
        QStyleOptionTitleBar opt;
        opt.initFrom(doc);
        opt.titleBarFlags = doc->windowFlags();
        return first(row(), doc->contentsMargins().left()) && editor->geometry() == doc->contentsRect() &&
               doc->style()->pixelMetric(QStyle::PM_TitleBarHeight, &opt, doc) ==
                   skin->baseStyle()->pixelMetric(QStyle::PM_TitleBarHeight, &opt, doc) + 7 &&
               doc->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, doc).isEmpty();
    };
    REQUIRE(ready() && skin->parent() == &host && business.style() == skin);
    QPointer<QAbstractButton> red = button(row());
    auto change = QObject::connect(red, &QAbstractButton::released, [&] {
        skin->setBaseStyle(QStyleFactory::create("Windows"));
    });
    red->click();
    QObject::disconnect(change);
    flush();
    REQUIRE(ready() && red && red == button(row()) && !editor->requests);
    doc->setLayoutDirection(Qt::RightToLeft);
    flush();
    business.click();
    REQUIRE(ready() && red == button(row()) && clicks == 1 && editor->selectedText() == "original");
    // This subclass inherits the meta-object but not the constructor's
    // exact C++ type. Never silently replace it with its declared parent.
    struct OtherSkin final : StandardSkin { using StandardSkin::StandardSkin; };
    auto *other = new OtherSkin(QStyleFactory::create("Windows"));
    other->setParent(&host);
    doc->setStyle(other);
    flush();
    REQUIRE(!row() && doc->style() == other && !doc->testAttribute(Qt::WA_LayoutOnEntireRect));
    auto *nested = new QProxyStyle(new StandardSkin(QStyleFactory::create("Windows")));
    nested->setParent(&host);
    doc->setStyle(nested);
    flush();
    REQUIRE(ready() && actions == doc->systemMenu()->actions() && business.style() == skin);
    button(row())->click();
    flush();
    REQUIRE(editor->requests == 1 && ready() && clicks == 1);
    return 0;
}

int checkApplicationProxy() {
    auto *inner = new QProxyStyle(QStyleFactory::create("Fusion"));
    auto *outer = new QProxyStyle(inner);
    QApplication::setStyle(outer);
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(840, 540);
    auto *editor = new Editor;
    editor->setText("preserve selection");
    editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *doc = area->addSubWindow(editor);
    doc->resize(420, 240);
    auto *other = area->addSubWindow(new Editor);
    other->widget()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    other->resize(340, 200);
    other->setLayoutDirection(Qt::RightToLeft);
    const auto actions = doc->systemMenu()->actions();
    StylePaint watch;
    watch.expected = outer;
    doc->installEventFilter(&watch);
    host.show();
    area->setActiveSubWindow(doc);
    flush();
    editor->setSelection(0, 8);
    auto ready = [](QMdiSubWindow *w) {
        QStyleOptionTitleBar opt;
        opt.initFrom(w);
        opt.titleBarFlags = w->windowFlags();
        return first(w->layout()->menuBar(), w->contentsMargins().left()) &&
               w->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, w).isEmpty() &&
               w->widget()->geometry() == w->contentsRect();
    };
    REQUIRE(ready(doc) && ready(other) && watch.paints && !watch.bad);
    QPointer<QWidget> row = doc->layout()->menuBar(), sibling = other->layout()->menuBar();
    QPointer<QAbstractButton> red = button(row);
    auto change = QObject::connect(red, &QAbstractButton::released, [&] {
        inner->setBaseStyle(QStyleFactory::create("Windows"));
        doc->repaint();
    });
    red->click();
    QObject::disconnect(change);
    flush();
    REQUIRE(!editor->requests && red && red == button(doc->layout()->menuBar()) && sibling &&
            sibling == other->layout()->menuBar() && ready(doc) && ready(other) && !watch.hides && !watch.bad);
    REQUIRE(outer == qApp->style() && outer->baseStyle() == inner && inner->parent() == outer &&
            inner->baseStyle()->parent() == inner && editor->style() == outer);
    auto *copy = qobject_cast<QProxyStyle *>(doc->style());
    auto *root = copy ? qobject_cast<QProxyStyle *>(copy->baseStyle()) : nullptr;
    auto *leaf = root ? qobject_cast<QProxyStyle *>(root->baseStyle()) : nullptr;
    REQUIRE(root && root != outer && leaf && leaf != inner && leaf->baseStyle() != inner->baseStyle() &&
            leaf->baseStyle()->metaObject() == inner->baseStyle()->metaObject());
    watch.expected = nullptr;
    qApp->setStyleSheet("QLineEdit { color: #537294 }");
    flush();
    REQUIRE(ready(doc) && ready(other) && editor->palette().color(QPalette::Text) == QColor("#537294"));
    inner->setBaseStyle(QStyleFactory::create("Fusion"));
    flush();
    REQUIRE(row && row == doc->layout()->menuBar() && sibling && sibling == other->layout()->menuBar() &&
            ready(doc) && ready(other) && outer->parent() == qApp->style());
    qApp->setStyleSheet({});
    flush();
    REQUIRE(qApp->style() == outer && ready(doc) && ready(other) && red && red == button(row));
    inner->setBaseStyle(new ApplicationSkin(QStyleFactory::create("Windows")));
    flush();
    REQUIRE(!doc->layout()->menuBar() && !other->layout()->menuBar() && doc->style() == outer &&
            !doc->testAttribute(Qt::WA_LayoutOnEntireRect) && !editor->requests);
    inner->setBaseStyle(QStyleFactory::create("Fusion"));
    flush();
    REQUIRE(ready(doc) && ready(other) && editor->selectedText() == "preserve" && actions == doc->systemMenu()->actions());
    button(doc->layout()->menuBar())->click();
    flush();
    REQUIRE(editor->requests == 1 && ready(other));
    return 0;
}

int checkDocumentSheet(bool ancestor, bool application = false, bool mixed = false) {
    QMainWindow host;
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(750, 500);
    auto *editor = new Editor;
    editor->setText("original selection");
    editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *doc = area->addSubWindow(editor);
    doc->resize(420, 300);
    auto *menu = doc->systemMenu();
    const auto actions = menu->actions();
    const QString firstSheet = mixed ? "QLineEdit { color: #164; }\nQMdiSubWindow { color: #345678; }"
                                     : "QMdiSubWindow { color: #345678; }";
    const QString secondSheet = mixed ? "QMdiSubWindow { color: #214365; } QMdiSubWindow QLineEdit { color: #614295 }"
                                        : "QMdiSubWindow { color: #214365; }";
    QWidget *scope = ancestor ? static_cast<QWidget *>(&host) : doc;
    auto setSheet = [&](const QString &sheet) {
        if (application)
            qApp->setStyleSheet(sheet);
        else
            scope->setStyleSheet(sheet);
    };
    setSheet(firstSheet);
    struct Paint final : QObject {
        int paints{}, bad{}, hides{}, resizes{};
        QPointer<QWidget> line, body;
        bool expected{true};
        bool eventFilter(QObject *obj, QEvent *e) override {
            if (obj == body && e->type() == QEvent::Resize)
                ++resizes;
            if (expected && obj == line && e->type() == QEvent::Hide)
                ++hides;
            auto *sub = qobject_cast<QMdiSubWindow *>(obj);
            if (!expected || !sub || e->type() != QEvent::Paint)
                return false;
            ++paints;
            auto *row = sub->layout()->menuBar();
            QStyleOptionTitleBar opt;
            opt.initFrom(sub);
            opt.titleBarFlags = sub->windowFlags();
            if (!row || (line && row != line) || !first(row, sub->contentsMargins().left()) ||
                sub->widget()->geometry() != sub->contentsRect() ||
                !sub->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, sub).isEmpty())
                ++bad;
            return false;
        }
    } check;
    doc->installEventFilter(&check);
    doc->show();
    host.show();
    flush();
    auto row = [&] { return doc->layout()->menuBar(); };
    check.line = row();
    REQUIRE(check.paints && !check.bad && first(row(), doc->contentsMargins().left()));
    if (mixed)
        REQUIRE(editor->palette().color(QPalette::Text) == QColor("#116644"));
    check.body = editor;
    editor->installEventFilter(&check);
    row()->installEventFilter(&check);
    QMdiSubWindow *other{};
    QPointer<QWidget> siblingRow;
    if (ancestor) {
        // Exercise precedence and wrapper lifetime across two documents.
        other = area->addSubWindow(new Editor);
        other->resize(280, 150);
        other->show();
        flush();
        siblingRow = other->layout()->menuBar();
        REQUIRE(first(siblingRow, other->contentsMargins().left()) && siblingRow != row());
        area->setActiveSubWindow(doc);
        flush();
    }
    editor->setSelection(0, 8);
    QPointer<QAbstractButton> red = button(row());
    auto before = editor->geometry();
    auto change = QObject::connect(red, &QAbstractButton::released, [&] {
        setSheet(secondSheet);
        doc->repaint();
    });
    red->click();
    QObject::disconnect(change);
    flush();
    REQUIRE(check.line && row() == check.line && red && red == button(row()) && !editor->requests);
    REQUIRE(doc->palette().color(QPalette::WindowText) == QColor("#214365"));
    if (mixed) {
        REQUIRE(editor->palette().color(QPalette::Text) == QColor("#614295"));
        setSheet("QLineEdit { color: #386492 }");
        doc->repaint();
        flush();
        REQUIRE(editor->palette().color(QPalette::Text) == QColor("#386492") && !check.bad &&
                row() == check.line && red == button(row()) && !editor->requests);
    }
    setSheet({});
    flush();
    REQUIRE(row() == check.line && red && red == button(row()) && !editor->requests);
    setSheet(firstSheet);
    if (application) {
        doc->repaint();
        const auto color = doc->palette().color(QPalette::WindowText);
        std::printf("global reapply color=%s style=%s\n", qPrintable(color.name()), doc->style()->metaObject()->className());
        REQUIRE(color == QColor("#345678") && other->palette().color(QPalette::WindowText) == color);
        REQUIRE(row() == check.line && !check.bad && !check.hides && !check.resizes);
    }
    flush();
    if (ancestor) {
        area->setStyleSheet(secondSheet);
        doc->setStyleSheet(firstSheet);
        flush();
        REQUIRE(doc->palette().color(QPalette::WindowText) == QColor("#345678") &&
                other->palette().color(QPalette::WindowText) == QColor("#214365") &&
                siblingRow && siblingRow == other->layout()->menuBar());
        doc->setStyleSheet({});
        flush();
        REQUIRE(doc->palette().color(QPalette::WindowText) == QColor("#214365") && row() == check.line);
        REQUIRE(editor->selectedText() == "original" && area->activeSubWindow() == doc);
        if (mixed)
            REQUIRE(editor->palette().color(QPalette::Text) == QColor("#614295") &&
                    other->widget()->palette().color(QPalette::Text) == QColor("#614295"));
        delete other;
        area->setStyleSheet({});
        flush();
        REQUIRE(!siblingRow && doc->palette().color(QPalette::WindowText) == QColor("#345678"));
    }
    std::printf("sheet paints=%d invalid=%d hides=%d bodyResizes=%d\n", check.paints, check.bad, check.hides, check.resizes);
    REQUIRE(!check.hides && !check.bad && !check.resizes && red && red == button(row()) && row() == check.line);
    REQUIRE(editor->selectedText() == "original" && editor->geometry() == before && !editor->requests);
    REQUIRE(menu == doc->systemMenu() && actions == menu->actions());
    red->click();
    REQUIRE(editor->requests == 1);
    doc->setWindowModified(true);
    setSheet(secondSheet);
    flush();
    REQUIRE(doc->isWindowModified() && red && red == button(row()) && !check.bad && !check.resizes);
    if (application) {
        check.body = nullptr; // A different native frame can have different margins.
        QPointer<QStyle> previous = qApp->style();
        auto *fusion = QStyleFactory::create("Fusion");
        REQUIRE(fusion);
        qApp->setStyle(fusion);
        doc->repaint();
        flush();
        REQUIRE(qApp->styleSheet() == secondSheet && qApp->style() != previous &&
                fusion->parent() == qApp->style() && !check.bad && !check.hides);
        REQUIRE(row() == check.line && red && red == button(row()) && editor->geometry() == doc->contentsRect());
        REQUIRE(editor->selectedText() == "original" && doc->isWindowModified() && editor->requests == 1);
    }
    check.expected = false;
    if (mixed) {
        // A local rule can match the newly inserted buttons, too.
        doc->setStyleSheet("QAbstractButton { min-width: 500px; }");
        doc->repaint();
        flush();
        REQUIRE(!row() && !red && !doc->testAttribute(Qt::WA_SetStyle) && editor->requests == 1);
        doc->setStyleSheet({});
        flush();
        REQUIRE(first(row(), doc->contentsMargins().left()) && editor->selectedText() == "original");
        red = button(row());
        check.line = row();
        check.expected = true;
        setSheet("QMdiSubWindow QLineEdit, QTextEdit, QPlainTextEdit { background-color: #fda; "
                 "color: #321; selection-background-color: #123456; selection-color: #fed }");
        doc->repaint();
        flush();
        const auto palette = editor->palette();
        REQUIRE(row() == check.line && red && red == button(row()) && !check.bad && !check.hides);
        REQUIRE(palette.color(QPalette::Base) == QColor("#ffddaa") &&
                palette.color(QPalette::Text) == QColor("#332211") &&
                palette.color(QPalette::Highlight) == QColor("#123456") &&
                palette.color(QPalette::HighlightedText) == QColor("#ffeedd"));
        REQUIRE(editor->selectedText() == "original" && editor->geometry() == doc->contentsRect());
        check.expected = false;
    }
    setSheet((mixed ? firstSheet : QString()) + "QMdiSubWindow::title { background: #123456; }");
    flush();
    REQUIRE(!row() && !red && !doc->testAttribute(Qt::WA_SetStyle) && editor->requests == 1);
    setSheet(secondSheet);
    flush();
    REQUIRE(first(row(), doc->contentsMargins().left()) && menu == doc->systemMenu() && actions == menu->actions());
    button(row())->click();
    REQUIRE(editor->requests == 2 && editor->selectedText() == "original");
    if (application) {
        setSheet({});
        flush();
        REQUIRE(qApp->styleSheet().isEmpty() && first(row(), doc->contentsMargins().left()) &&
                menu == doc->systemMenu() && actions == menu->actions() && editor->geometry() == doc->contentsRect());
        std::printf("PASS application sheet, shared precedence, base replacement and return\n");
    }
    return 0;
}

int checkDocumentStyle(bool wrapped, bool nested = false) {
    QMainWindow host;
    host.menuBar()->addMenu("File");
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    auto *editor = new Editor;
    editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    editor->setText("preserve selection");
    auto *doc = area->addSubWindow(editor);
    QStyle *fusion = QStyleFactory::create("Fusion");
    auto *windows = QStyleFactory::create("Windows");
    if (wrapped && fusion)
        fusion = new QProxyStyle(fusion);
    if (nested && fusion)
        fusion = new QProxyStyle(fusion);
    REQUIRE(fusion && windows);
    fusion->setParent(doc);
    windows->setParent(doc);
    if (nested) {
        auto *root = qobject_cast<QProxyStyle *>(fusion);
        auto *inner = qobject_cast<QProxyStyle *>(root->baseStyle());
        REQUIRE(inner);
        auto *skin = inner->baseStyle();
        std::printf("nested owner root=%d inner=%d leaf=%d proxy root=%d inner=%d leaf-inner=%d leaf-root=%d\n",
                    root->parent() == doc, inner->parent() == root, skin->parent() == inner, root->proxy() == root,
                    inner->proxy() == root, skin->proxy() == inner, skin->proxy() == root);
    }
    StylePaint watch;
    doc->installEventFilter(&watch);
    watch.expected = fusion;
    doc->setStyle(fusion);
    const auto actions = doc->systemMenu()->actions();
    host.resize(720, 480);
    doc->resize(380, 220);
    doc->show();
    host.show();
    flush();
    QPointer<QWidget> row = doc->layout()->menuBar();
    REQUIRE(row && first(row, doc->contentsMargins().left()) && watch.paints && !watch.bad);
    editor->setSelection(0, 8);
    auto *red = button(row);
    auto paints = watch.paints;
    auto change = QObject::connect(red, &QAbstractButton::released, [&] {
        watch.expected = windows;
        doc->setStyle(windows);
        doc->repaint(); // The host asks for a paint before the dispatcher returns.
    });
    red->click();
    QObject::disconnect(change);
    flush();
    std::printf("style paints=%d initial=%d invalid=%d hidden=%d\n", watch.paints, paints, watch.bad, watch.hides);
    REQUIRE(watch.paints > paints && !watch.bad && !watch.hides && !editor->requests);
    REQUIRE(row && doc->layout()->menuBar() == row && button(row) == red && doc->systemMenu()->actions() == actions);
    REQUIRE(fusion->parent() == doc && windows->parent() == doc && editor->selectedText() == "preserve");
    red->click();
    REQUIRE(editor->requests == 1 && doc->isVisible());
    watch.expected = nullptr;
    if (wrapped) {
        auto *outer = qobject_cast<QProxyStyle *>(fusion);
        auto *source = nested ? qobject_cast<QProxyStyle *>(outer->baseStyle()) : outer;
        auto cloneRoot = [&]() -> QProxyStyle * {
            auto *style = qobject_cast<QProxyStyle *>(doc->style());
            return style ? qobject_cast<QProxyStyle *>(style->baseStyle()) : nullptr;
        };
        auto clone = [&]() -> QProxyStyle * {
            auto *root = cloneRoot();
            return nested && root ? qobject_cast<QProxyStyle *>(root->baseStyle()) : root;
        };
        doc->setStyle(outer);
        flush();
        REQUIRE(source && clone() && clone() != source && clone()->baseStyle() != source->baseStyle() &&
                source->baseStyle()->parent() == source && source->proxy() == outer && outer->proxy() == outer &&
                source->baseStyle()->metaObject() == clone()->baseStyle()->metaObject());
        if (nested) {
            REQUIRE(outer->parent() == doc && source->parent() == outer && cloneRoot() != outer &&
                    clone()->parent() == cloneRoot() && clone()->baseStyle()->parent() == clone());
            watch.expected = outer;
        }
        auto *other = QStyleFactory::create("Windows");
        REQUIRE(other);
        auto swap = QObject::connect(red, &QAbstractButton::released, [&] {
            source->setBaseStyle(other);
            QEvent changed(QEvent::StyleChange);
            QCoreApplication::sendEvent(doc, &changed);
            doc->repaint();
        });
        red->click();
        QObject::disconnect(swap);
        flush();
        REQUIRE(clone() && clone()->baseStyle() != other && clone()->baseStyle()->metaObject() == other->metaObject() &&
                source->baseStyle() == other && other->parent() == source && editor->requests == 1);
        REQUIRE(doc->layout()->menuBar() == row && button(row) == red && editor->geometry() == doc->contentsRect());
        auto *back = QStyleFactory::create("Fusion");
        REQUIRE(back);
        source->setBaseStyle(back); // No StyleChange from the application.
        flush();
        REQUIRE(clone() && clone()->baseStyle() != back && clone()->baseStyle()->metaObject() == back->metaObject() &&
                source->baseStyle() == back && back->parent() == source && button(row) == red &&
                editor->geometry() == doc->contentsRect());
        int expectedRequests = 1;
        if (nested) {
            QPointer<QProxyStyle> retired = source, oldCopy = cloneRoot();
            source = new QProxyStyle(QStyleFactory::create("Windows"));
            outer->setBaseStyle(source);
            flush();
            std::printf("replacement oldAlive=%d active=%d copy=%d fit=%d sameRow=%d close=%d\n",
                        int(!retired.isNull()), outer->baseStyle() == source, int(clone() != nullptr),
                        editor->geometry() == doc->contentsRect(), doc->layout()->menuBar() == row, editor->requests);
            // Qt versions differ on disposal of the application's own base.
            // Only the active chain may invalidate input. The adapter owns
            // its copies and must not accumulate any of the previous ones.
            auto *activeFrame = qobject_cast<QProxyStyle *>(doc->style());
            REQUIRE(activeFrame && cloneRoot() && oldCopy != cloneRoot());
            const auto copies = activeFrame->findChildren<QStyle *>(QString(), Qt::FindDirectChildrenOnly);
            std::printf("replacement hostOwnsOld=%d copyAlive=%d copyParent=%d copies=%d\n",
                        int(retired && retired->parent() == outer), int(!oldCopy.isNull()),
                        int(oldCopy && oldCopy->parent() == activeFrame), int(copies.size()));
            if (retired) {
                REQUIRE(outer->baseStyle() != retired);
                QPointer<QProxyStyle> keep = cloneRoot();
                auto fresh = QObject::connect(red, &QAbstractButton::released, [&] {
                    // Generate a child event without querying the retired base.
                    new QObject(retired);
                });
                red->click();
                QObject::disconnect(fresh);
                flush();
                REQUIRE(keep && keep == cloneRoot() && editor->requests == 2 && editor->isVisible());
                ++expectedRequests;
            }
            REQUIRE(!oldCopy && copies.size() == 1);
            REQUIRE(outer->baseStyle() == source && source->parent() == outer && clone() && clone() != source &&
                    clone()->baseStyle()->metaObject() == source->baseStyle()->metaObject());
            REQUIRE(doc->layout()->menuBar() == row && button(row) == red && editor->requests == expectedRequests);
            REQUIRE(!watch.bad && !watch.hides && doc->systemMenu()->actions() == actions);
            watch.expected = nullptr;
        }
        QPointer<QStyle> retiredFrame = doc->style();
        auto *foreign = new ApplicationSkin(QStyleFactory::create("Fusion"));
        source->setBaseStyle(foreign);
        flush();
        REQUIRE(!retiredFrame);
        REQUIRE(!doc->layout()->menuBar() && doc->style() == outer && source->baseStyle() == foreign &&
                !doc->testAttribute(Qt::WA_LayoutOnEntireRect) && editor->geometry() == doc->contentsRect());
        source->setBaseStyle(QStyleFactory::create("Windows"));
        flush();
        REQUIRE(!row && clone() && first(doc->layout()->menuBar(), doc->contentsMargins().left()) &&
                editor->selectedText() == "preserve" && editor->requests == expectedRequests);
        row = doc->layout()->menuBar();
        red = button(row);
        if (nested) {
            auto *customRoot = new ApplicationSkin(QStyleFactory::create("Windows"));
            customRoot->setParent(doc);
            doc->setStyle(customRoot);
            flush();
            REQUIRE(!doc->layout()->menuBar() && doc->style() == customRoot);
            source->setBaseStyle(QStyleFactory::create("Fusion"));
            doc->setStyle(outer);
            flush();
            REQUIRE(clone() && clone()->baseStyle()->metaObject() == source->baseStyle()->metaObject() &&
                    first(doc->layout()->menuBar(), doc->contentsMargins().left()));
            row = doc->layout()->menuBar();
            red = button(row);
            source->setBaseStyle(QStyleFactory::create("Windows"));
            flush();
            REQUIRE(clone() && clone()->baseStyle()->metaObject() == source->baseStyle()->metaObject() &&
                    doc->layout()->menuBar() == row && button(row) == red && editor->requests == expectedRequests);
        }
        const auto keys = QStyleFactory::keys();
        for (auto key : {"WindowsVista", "Windows11"}) {
            if (!keys.contains(key, Qt::CaseInsensitive))
                continue;
            auto *native = QStyleFactory::create(key);
            REQUIRE(native);
            std::printf("local factory style=%s class=%s\n", key, native->metaObject()->className());
            native->setParent(doc);
            watch.expected = native;
            doc->setStyle(native);
            doc->repaint();
            flush();
            REQUIRE(!watch.bad && !watch.hides && row && button(row) == red && doc->layout()->menuBar() == row &&
                    editor->geometry() == doc->contentsRect() && editor->selectedText() == "preserve");
            watch.expected = nullptr;
        }
    }
    auto *custom = new ApplicationSkin(QStyleFactory::create("Fusion"));
    custom->setParent(doc);
    doc->setStyle(custom);
    flush();
    REQUIRE(!doc->layout()->menuBar() && doc->style() == custom && !doc->testAttribute(Qt::WA_LayoutOnEntireRect));
    REQUIRE(editor->geometry() == doc->contentsRect() && editor->selectedText() == "preserve");
    doc->setStyle(fusion);
    flush();
    REQUIRE(first(doc->layout()->menuBar(), doc->contentsMargins().left()) && !row);
    doc->setStyle(nullptr);
    flush();
    auto *inherited = qobject_cast<QProxyStyle *>(doc->style());
    REQUIRE(inherited && inherited->baseStyle()->metaObject() == QApplication::style()->metaObject() &&
            first(doc->layout()->menuBar(), doc->contentsMargins().left()));
    return 0;
}

// Use a menu containing exactly the available roles and a lookalike. The
// window hints determine which state commands cannot safely be omitted.
int checkPartialMenu() {
    using Roles = macdows::MdiTitleCommands;
    QMainWindow host;
    auto *bar = host.menuBar();
    bar->addMenu("File");
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(770, 510);
    host.show();
    for (int mode : {0, 1, 2}) {
        auto *body = new Editor;
        auto flags = Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint;
        if (mode == 1) flags |= Qt::WindowMinimizeButtonHint;
        if (mode == 2) flags |= Qt::WindowMaximizeButtonHint;
        auto *doc = area->addSubWindow(body, flags);
        doc->resize(420, 230);
        int business{}, changes{}, restores{};
        auto *custom = new QMenu(doc);
        auto *other = custom->addAction("Close");
        auto *close = custom->addAction("Close");
        QObject::connect(other, &QAction::triggered, [&] { ++business; });
        QObject::connect(close, &QAction::triggered, doc, &QWidget::close);
        doc->setSystemMenu(custom);
        std::printf("partial mode=%d min=%d max=%d\n", mode,
                    int(doc->windowFlags().testFlag(Qt::WindowMinimizeButtonHint)),
                    int(doc->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)));
        Roles roles{close};
        if (mode) {
            REQUIRE(!roles.install(doc));
            auto *change = custom->addAction("State");
            if (mode == 1) roles.minimize = change;
            else roles.maximize = change;
            REQUIRE(!roles.install(doc));
            roles.restore = custom->addAction("Restore");
            QObject::connect(change, &QAction::triggered, [&] {
                ++changes;
                if (mode == 1) doc->showMinimized();
                else doc->showMaximized();
            });
            QObject::connect(roles.restore, &QAction::triggered, [&] { ++restores; doc->showNormal(); });
        }
        REQUIRE(roles.install(doc));
        doc->showNormal();
        area->setActiveSubWindow(doc);
        flush();
        auto row = [&] { return doc->isMaximized() ? bar->cornerWidget(Qt::TopLeftCorner) : doc->layout()->menuBar(); };
        const int count = mode ? 2 : 1;
        REQUIRE(first(row(), doc->contentsMargins().left()) && row()->layout()->count() == count + 3);
        REQUIRE(qobject_cast<QToolButton *>(button(row(), count)) && button(row(), count)->isVisible());
        if (mode) {
            button(row(), 1)->click();
            flush();
            REQUIRE(changes == 1 && (mode == 1 ? doc->isMinimized() : doc->isMaximized()));
            REQUIRE(first(row(), mode == 1 ? doc->contentsMargins().left() : 0) && button(row(), 1) &&
                    button(row(), 1)->isVisible() && button(row(), 1)->isEnabled());
            button(row(), 1)->click();
            flush();
            REQUIRE(restores == 1 && !doc->isMinimized() && !doc->isMaximized() && first(row(), doc->contentsMargins().left()));
        }
        auto *red = button(row());
        auto deactivate = QObject::connect(red, &QAbstractButton::released, [&] {
            Roles::clear(doc);
            roles.install(doc);
        });
        red->click();
        QObject::disconnect(deactivate);
        flush();
        REQUIRE(!body->requests && !business && button(row()) == red);
        red->click();
        flush();
        REQUIRE(body->requests == 1 && !business && doc->isVisible());
        other->trigger();
        REQUIRE(body->requests == 1 && business == 1);
        // Destroy a formerly registered object: a null guarded reference
        // is not an intentionally omitted role.
        if (mode) delete roles.restore.data();
        else delete close;
        custom->addAction(mode ? "Restore" : "Close");
        flush();
        REQUIRE(!row() && !doc->testAttribute(Qt::WA_LayoutOnEntireRect) && doc->style() == QApplication::style());
        delete doc;
        flush();
    }
    return 0;
}

// Transfer Qt's own actions twice. There is no application declaration,
// even when the original menu and all of its unrelated items are gone.
int checkTransferredMenu() {
    QMainWindow host;
    auto *bar = host.menuBar();
    auto *file = bar->addMenu("File");
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(760, 520);
    auto *body = new Editor;
    auto *doc = area->addSubWindow(body);
    doc->resize(420, 230);
    auto original = doc->systemMenu()->actions();
    REQUIRE(original.size() == 8);
    const std::array<QPointer<QAction>, 4> commands{original[7], original[4], original[0], original[3]};
    int business{};
    QPointer<QAction> other;
    auto replace = [&] {
        auto *custom = new QMenu(doc);
        other = custom->addAction(commands[0]->icon(), commands[0]->text());
        QObject::connect(other, &QAction::triggered, [&] { ++business; });
        for (const auto &action : commands) {
            action->setParent(custom);
            custom->addAction(action);
        }
        doc->setSystemMenu(custom);
    };
    doc->showNormal();
    host.show();
    area->setActiveSubWindow(doc);
    flush();
    auto row = [&] { return doc->isMaximized() ? bar->cornerWidget(Qt::TopLeftCorner) : doc->layout()->menuBar(); };
    for (bool maximized : {false, true}) {
        if (maximized) {
            button(row(), 2)->click();
            flush();
            REQUIRE(doc->isMaximized());
        }
        const auto count = body->requests;
        REQUIRE(first(row(), maximized ? 0 : doc->contentsMargins().left()));
        QPointer<QAbstractButton> red = button(row());
        const auto hook = QObject::connect(red, &QAbstractButton::released, replace);
        red->click();
        QObject::disconnect(hook);
        flush();
        REQUIRE(red && red == button(row()) && !business && body->requests == count);
        REQUIRE(doc->systemMenu()->actions().size() == 5 && bar->actions().first() == file->menuAction());
        REQUIRE(!maximized || (doc->maximizedButtonsWidget()->isHidden() && !doc->maximizedButtonsWidget()->isEnabled()));
        red->click();
        flush();
        REQUIRE(body->requests == count + 1 && !business && doc->isVisible());
        other->trigger();
        REQUIRE(business == 1);
        business = 0;
        // Leave one role missing until a later event-loop iteration. The
        // identical-looking application action cannot fill the empty slot.
        replace();
        auto *partial = doc->systemMenu();
        partial->removeAction(commands[0]);
        flush();
        REQUIRE(!button(row()) && !business && body->requests == count + 1);
        REQUIRE(maximized ? doc->maximizedButtonsWidget()->isEnabled() && doc->maximizedButtonsWidget()->isVisible()
                          : doc->style() == QApplication::style() && !doc->testAttribute(Qt::WA_LayoutOnEntireRect));
        partial->addAction(commands[0]);
        flush();
        REQUIRE(first(row(), maximized ? 0 : doc->contentsMargins().left()) && !business);
    }
    button(row(), 2)->click();
    flush();
    REQUIRE(!doc->isMaximized() && first(row(), doc->contentsMargins().left()));
    auto *current = doc->systemMenu();
    current->removeAction(commands[0]);
    button(row())->click();
    flush();
    REQUIRE(!row() && !business && body->requests == 2);
    current->addAction(commands[0]);
    flush();
    REQUIRE(first(row(), doc->contentsMargins().left()));
    // Action identity must not travel between two different documents.
    auto *second = area->addSubWindow(new Editor);
    auto *foreign = new QMenu(second);
    for (const auto &action : commands) {
        current->removeAction(action);
        action->setParent(foreign);
        foreign->addAction(action);
    }
    second->setSystemMenu(foreign);
    second->showNormal();
    flush();
    REQUIRE(!second->layout()->menuBar() && !row() && !business && body->requests == 2);
    return 0;
}

int checkCustomMenu(bool baseline = false) {
    using Roles = macdows::MdiTitleCommands;
    QMainWindow host;
    auto *bar = host.menuBar();
    bar->addMenu("Tools");
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(760, 520);
    auto *body = new Editor;
    // Make the editor consume the entire client area so the paint check
    // can compare it with the document's content rectangle.
    body->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    body->setText("keep input");
    body->setSelection(0, 4);
    auto *doc = area->addSubWindow(body);
    doc->resize(420, 220);
    int business{}, closes{}, minima{}, maxima{}, restores{};
    QAction *extra{};
    auto replace = [&] {
        auto *menu = new QMenu(doc);
        extra = menu->addAction("Close");
        QObject::connect(extra, &QAction::triggered, [&] { ++business; });
        auto *maximize = menu->addAction("Maximize");
        auto *restore = menu->addAction("Restore");
        menu->addSeparator();
        auto *close = menu->addAction("Close");
        auto *minimize = menu->addAction("Minimize");
        QObject::connect(maximize, &QAction::triggered, [&] { ++maxima; doc->showMaximized(); });
        QObject::connect(minimize, &QAction::triggered, [&] { ++minima; doc->showMinimized(); });
        QObject::connect(restore, &QAction::triggered, [&] { ++restores; doc->showNormal(); });
        QObject::connect(close, &QAction::triggered, [&] { ++closes; doc->close(); });
        doc->setSystemMenu(menu);
        return Roles{close, minimize, maximize, restore};
    };
    auto roles = replace();
    auto bad = roles;
    bad.restore = bad.close;
    REQUIRE(!bad.install(doc));
    bad.restore = bar->actions().first();
    REQUIRE(!bad.install(doc));
    if (!baseline)
        REQUIRE(roles.install(doc));
    StylePaint firstPaint;
    if (!baseline) {
        firstPaint.expected = doc->style();
        doc->installEventFilter(&firstPaint);
    }
    const char *stage = "first show";
    QObject::connect(body, &QLineEdit::selectionChanged, [&] {
        std::printf("selection stage=%s count=%d focused=%d\n", stage, int(body->selectedText().size()), body->hasFocus());
    });
    auto row = [&] { return doc->isMaximized() ? bar->cornerWidget(Qt::TopLeftCorner) : doc->layout()->menuBar(); };
    auto ready = [&] {
        if (!first(row(), doc->isMaximized() ? 0 : doc->contentsMargins().left()))
            return false;
        if (!doc->isMaximized()) {
            QStyleOptionTitleBar opt;
            opt.initFrom(doc);
            opt.titleBarFlags = doc->windowFlags();
            return doc->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, doc).isEmpty();
        }
        auto *controls = doc->maximizedButtonsWidget();
        return controls && controls->isHidden() && !controls->isEnabled();
    };
    doc->showNormal();
    host.show();
    area->setActiveSubWindow(doc);
    flush();
    if (baseline) {
        REQUIRE(!row() && body->selectedText() == "keep");
        stage = "minimize";
        roles.minimize->trigger();
        flush();
        REQUIRE(doc->isMinimized());
        stage = "restore";
        roles.restore->trigger();
        flush();
        REQUIRE(!doc->isMinimized() && body->text() == "keep input");
        std::printf("original restored selection=%d\n", int(body->selectedText().size()));
        return 0;
    }
    REQUIRE(ready() && body->selectedText() == "keep");
    doc->repaint();
    doc->removeEventFilter(&firstPaint);
    REQUIRE(firstPaint.paints > 0 && !firstPaint.bad);
    stage = "minimize";
    button(row(), 1)->click();
    flush();
    REQUIRE(doc->isMinimized() && minima == 1 && ready());
    stage = "restore";
    button(row(), 1)->click();
    flush();
    REQUIRE(!doc->isMinimized() && restores == 1 && ready());
    std::printf("adapted restored selection=%d\n", int(body->selectedText().size()));
    stage = "select again";
    body->setSelection(0, 4);
    for (bool maximized : {false, true}) {
        if (maximized) {
            button(row(), 2)->click();
            flush();
            REQUIRE(doc->isMaximized() && maxima == 1 && ready());
        }
        stage = maximized ? "maximized handoff" : "normal handoff";
        const int before = body->requests;
        auto *old = button(row());
        bool rebound{};
        auto hook = QObject::connect(old, &QAbstractButton::released, [&] {
            roles = replace();
            rebound = roles.install(doc);
        });
        old->click();
        QObject::disconnect(hook);
        flush();
        REQUIRE(rebound && ready() && body->requests == before && closes == before && !business);
        auto *menu = doc->systemMenu();
        auto *red = button(row());
        menu->insertAction(menu->actions().first(), roles.close);
        flush();
        REQUIRE(ready() && button(row()) == red && menu->actions().first() == roles.close);
        roles.close->setEnabled(false);
        flush();
        REQUIRE(!red->isEnabled() && extra->isEnabled());
        roles.close->setEnabled(true);
        flush();
        REQUIRE(ready() && button(row()) == red);
        red->click();
        flush();
        REQUIRE(ready() && body->requests == before + 1 && closes == before + 1 && !business);
        extra->trigger();
        REQUIRE(business == 1 && body->requests == before + 1);
        business = 0;
        menu->removeAction(roles.close);
        red->click();
        flush();
        REQUIRE(!button(row()) && closes == before + 1 && !business);
        menu->addAction(roles.close);
        flush();
        REQUIRE(ready());
        Roles::clear(doc);
        flush();
        REQUIRE(!button(row()) && (maximized ? doc->maximizedButtonsWidget()->isEnabled() &&
            doc->maximizedButtonsWidget()->isVisible() : !doc->testAttribute(Qt::WA_LayoutOnEntireRect) &&
            doc->style() == QApplication::style()));
        REQUIRE(body->selectedText() == "keep");
        REQUIRE(roles.install(doc));
        flush();
        REQUIRE(ready());
    }
    bar->setLayoutDirection(Qt::RightToLeft);
    flush();
    auto *mirror = doc->maximizedButtonsWidget();
    auto *box = mirror ? mirror->layout() : nullptr;
    auto *line = box && box->count() == 1 ? box->itemAt(0)->widget() : nullptr;
    REQUIRE(first(line) && line->parentWidget() == mirror && bar->cornerWidget(Qt::TopRightCorner) == mirror);
    QPointer<QStyle> mirrorFrame = mirror->style();
    button(line, 2)->click();
    flush();
    REQUIRE(!mirrorFrame);
    REQUIRE(!doc->isMaximized() && restores == 2 && ready());
    delete roles.close.data();
    auto *lookalike = doc->systemMenu()->addAction("Close");
    QObject::connect(lookalike, &QAction::triggered, [&] { ++business; });
    flush();
    REQUIRE(!roles.close && !roles.install(doc) && !button(row()) && !business);
    REQUIRE(body->selectedText() == "keep" && body->requests == 2 && doc->isVisible());
    return 0;
}

int checkEarlyMenu() {
    QMainWindow host;
    host.menuBar()->addMenu("Tools");
    auto *area = new QMdiArea;
    host.setCentralWidget(area);
    host.resize(760, 520);
    for (bool maximized : {false, true}) {
        int copies{};
        auto *body = new Editor;
        auto *doc = area->addSubWindow(body);
        REQUIRE(!doc->isVisible());
        auto *copy = new QMenu(doc);
        for (auto *item : doc->systemMenu()->actions()) {
            auto *twin = copy->addAction(item->icon(), item->text());
            twin->setSeparator(item->isSeparator());
            twin->setCheckable(item->isCheckable());
            QObject::connect(twin, &QAction::triggered, [&] { ++copies; });
        }
        doc->setSystemMenu(copy);
        doc->resize(420, 220);
        if (maximized)
            doc->showMaximized();
        else
            doc->showNormal();
        host.show();
        area->setActiveSubWindow(doc);
        flush();
        auto *line = maximized ? host.menuBar()->cornerWidget(Qt::TopLeftCorner) : doc->layout()->menuBar();
        if (button(line))
            button(line)->click();
        flush();
        REQUIRE(doc->isMaximized() == maximized && doc->systemMenu() == copy && !copies && !body->requests);
        REQUIRE(!doc->layout()->menuBar() && !doc->testAttribute(Qt::WA_LayoutOnEntireRect));
        REQUIRE(!maximized || (doc->maximizedButtonsWidget() && doc->maximizedButtonsWidget()->isEnabled() &&
                              doc->maximizedButtonsWidget()->isVisible() && line == doc->maximizedSystemMenuIconWidget()));
        copy->actions().last()->trigger();
        REQUIRE(copies == 1 && !body->requests);
        delete doc;
        flush();
    }
    // Reskin the original actions before either title gets its first show.
    auto *body = new Editor;
    auto *doc = area->addSubWindow(body);
    auto *menu = doc->systemMenu();
    const auto items = menu->actions();
    REQUIRE(items.size() == 8);
    for (auto *item : items)
        item->setIcon(QIcon());
    int business{};
    auto *extra = menu->addAction(items.last()->text());
    QObject::connect(extra, &QAction::triggered, [&] { ++business; });
    menu->insertAction(items.first(), items.last());
    doc->resize(420, 220);
    doc->showNormal();
    area->setActiveSubWindow(doc);
    flush();
    auto *line = doc->layout()->menuBar();
    REQUIRE(first(line, doc->contentsMargins().left()));
    button(line)->click();
    REQUIRE(body->requests == 1 && !business);
    button(line, 2)->click();
    flush();
    auto *corner = host.menuBar()->cornerWidget(Qt::TopLeftCorner);
    REQUIRE(doc->isMaximized() && first(corner) && doc->maximizedButtonsWidget()->isHidden() &&
            !doc->maximizedButtonsWidget()->isEnabled());
    button(corner)->click();
    REQUIRE(body->requests == 2 && !business);
    extra->trigger();
    REQUIRE(business == 1 && body->requests == 2 && menu->actions().first() == items.last());
    button(corner, 2)->click();
    flush();
    REQUIRE(!doc->isMaximized() && first(doc->layout()->menuBar(), doc->contentsMargins().left()));
    return 0;
}

int checkPanelState(bool refreshKeys) {
    QMainWindow main;
    main.setAnimated(false);
    auto *dock = new QDockWidget("Tools", &main);
    auto *field = new QLineEdit("preserve");
    dock->setWidget(field);
    main.setCentralWidget(new QWidget);
    main.addDockWidget(Qt::RightDockWidgetArea, dock);
    main.resize(720, 450);
    auto *old = dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
    REQUIRE(old);
    PanelPaint probe;
    probe.dock = dock;
    probe.oldClose = old;
    probe.checkStock = true;
    dock->installEventFilter(&probe);
    old->installEventFilter(&probe);
    main.show();
    flush();
    QPointer<QWidget> row = dock->titleBarWidget();
    QPointer<QAbstractButton> red = button(row), tool = button(row, 2);
    REQUIRE(first(row) && tool && probe.paints && !probe.invalid);
    int closes{}, moves{};
    QObject::connect(dock, &QDockWidget::visibilityChanged, &probe, [&](bool shown) {
        if (!shown) ++closes;
    });
    QObject::connect(dock, &QDockWidget::topLevelChanged, &probe, [&](bool) { ++moves; });
    auto *originalTool = dock->findChild<QAbstractButton *>("qt_dockwidget_floatbutton", Qt::FindDirectChildrenOnly);
    REQUIRE(originalTool && originalTool->isHidden() && originalTool->isEnabled());
    for (bool floating : {false, true}) {
        QWidget *window = dock->window();
        REQUIRE(window == (floating ? static_cast<QWidget *>(dock) : &main));
        field->selectAll();
        for (auto key : {red, tool}) {
            const int before = closes, transfers = moves, hidden = probe.hides;
            bool changed{}, restored{};
            auto change = QObject::connect(key, &QAbstractButton::released, dock, [&] {
                if (refreshKeys) {
                    if (key == red) {
                        old->setEnabled(true);
                        changed = !old->isEnabled();
                        old->show();
                        restored = old->isHidden() && !old->isEnabled();
                    } else {
                        originalTool->setEnabled(false);
                        changed = !tool->isEnabled();
                        originalTool->setEnabled(true);
                        restored = originalTool->isHidden() && tool->isEnabled();
                    }
                    return;
                }
                window->showMaximized();
                changed = window->isMaximized();
                window->showNormal();
                restored = !window->isMaximized();
            });
            key->click();
            QObject::disconnect(change);
            flush();
            std::printf("floating=%d red=%d changed=%d restored=%d hides=%d transfers=%d paints=%d invalid=%d old=%d\n",
                        int(floating), int(key == red), int(changed), int(restored), probe.hides - hidden,
                        moves - transfers, probe.paints, probe.invalid, probe.nativePaints);
            REQUIRE(changed && restored && closes == before && moves == transfers && probe.hides == hidden);
            REQUIRE(dock->isVisible() && dock->isFloating() == floating && row && row == dock->titleBarWidget());
            REQUIRE(first(row) && button(row) == red && tool && button(row, 2) == tool && field->selectedText() == "preserve");
            REQUIRE(!probe.invalid && !probe.nativePaints && old->isHidden() && !old->isEnabled());
        }
        tool->click();
        flush();
        REQUIRE(dock->isFloating() != floating && dock->isVisible() && dock->titleBarWidget() == row);
    }
    REQUIRE(moves == 2 && red && first(row));
    red->click();
    flush();
    REQUIRE(dock->isHidden() && !dock->toggleViewAction()->isChecked());
    dock->toggleViewAction()->trigger();
    flush();
    REQUIRE(dock->isVisible() && row && dock->titleBarWidget() == row && first(row) && !probe.invalid && !probe.nativePaints);
    return 0;
}

int checkPanelTabs(bool baseline = false) {
    QMainWindow main;
    main.setAnimated(false);
    auto *dock = new QDockWidget("Editor", &main);
    auto *peer = new QDockWidget("Properties", &main);
    auto *field = new QLineEdit("preserve");
    dock->setWidget(field);
    peer->setWidget(new QLineEdit("peer"));
    main.setCentralWidget(new QWidget);
    main.addDockWidget(Qt::RightDockWidgetArea, dock);
    main.tabifyDockWidget(dock, peer);
    main.resize(720, 450);
    auto *old = dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
    REQUIRE(old);
    int left{}, returned{};
    PanelPaint probe;
    probe.dock = dock;
    probe.oldClose = old;
    probe.checkStock = true;
    dock->installEventFilter(&probe);
    old->installEventFilter(&probe);
    main.show();
    dock->raise();
    flush();
    field->selectAll();
    auto *row = dock->titleBarWidget();
    if (baseline) {
        REQUIRE(!row && old->isVisible() && old->isEnabled());
        for (int i = 0; i < 2; ++i) {
            peer->raise();
            flush();
            dock->raise();
            flush();
        }
        REQUIRE(field->selectedText() == "preserve");
        old->click();
        flush();
        REQUIRE(dock->isHidden());
        dock->toggleViewAction()->trigger();
        dock->raise();
        flush();
        std::printf("baseline reopened selection=%d\n", field->hasSelectedText());
        REQUIRE(dock->isVisible() && field->text() == "preserve");
        return 0;
    }
    REQUIRE(first(row) && button(row, 2) && main.tabifiedDockWidgets(dock).contains(peer));
    REQUIRE(probe.paints && !probe.invalid && !probe.nativePaints);
    QObject::connect(dock, &QDockWidget::visibilityChanged, &probe, [&](bool visible) {
        if (visible)
            ++returned;
        else
            ++left;
    });
    auto switchTabs = [&] {
        peer->raise();
        flush();
        dock->raise();
        flush();
    };
    for (int index : {0, 2}) {
        auto *key = button(row, index);
        const int before = probe.paints;
        const int visits = left;
        auto connection = QObject::connect(key, &QAbstractButton::released, dock, switchTabs);
        key->click();
        QObject::disconnect(connection);
        flush();
        std::printf("tab exits=%d returns=%d hides=%d paints=%d invalid=%d old=%d\n", left, returned, probe.hides,
                    probe.paints, probe.invalid, probe.nativePaints);
        REQUIRE(left > visits && returned >= left);
        REQUIRE(!dock->isHidden() && !dock->isFloating() && dock->toggleViewAction()->isChecked());
        REQUIRE(probe.paints > before && !probe.invalid && !probe.nativePaints && !probe.hides);
        REQUIRE(dock->titleBarWidget() == row && first(row) && old->isHidden() && !old->isEnabled());
        REQUIRE(field->selectedText() == "preserve" && main.tabifiedDockWidgets(peer).contains(dock));
    }
    button(row)->click();
    flush();
    REQUIRE(dock->isHidden() && !dock->toggleViewAction()->isChecked() && first(peer->titleBarWidget()));
    dock->toggleViewAction()->trigger();
    dock->raise();
    flush();
    std::printf("reopened selection=%d invalid=%d old=%d\n", field->hasSelectedText(), probe.invalid, probe.nativePaints);
    REQUIRE(first(dock->titleBarWidget()) && !probe.invalid && !probe.nativePaints);
    REQUIRE(field->text() == "preserve");
    return 0;
}

int checkPanelSkin() {
    QMainWindow main;
    auto *dock = new QDockWidget("Panel", &main);
    auto *input = new QLineEdit("preserve");
    dock->setWidget(input);
    auto *own = new QWidget(dock);
    auto *layout = new QHBoxLayout(own);
    auto *action = new QToolButton(own);
    action->setText("Inspect");
    layout->addWidget(action);
    int clicks{};
    QObject::connect(action, &QToolButton::clicked, [&] { ++clicks; });
    dock->setTitleBarWidget(own);
    main.addDockWidget(Qt::RightDockWidgetArea, dock);
    main.setCentralWidget(new QWidget);
    main.resize(720, 450);
    auto *old = dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
    REQUIRE(old);
    PanelPaint probe;
    probe.dock = dock;
    probe.oldClose = old;
    dock->installEventFilter(&probe);
    old->installEventFilter(&probe);
    main.show();
    flush();
    input->selectAll();
    REQUIRE(dock->titleBarWidget() == own && own->isVisible() && layout->count() == 1 && button(own) == action);
    action->click();
    REQUIRE(clicks == 1 && input->selectedText() == "preserve");
    probe.checkStock = true;
    dock->setTitleBarWidget(nullptr);
    flush();
    std::printf("stock paints=%d invalid=%d old=%d hides=%d\n", probe.paints, probe.invalid, probe.nativePaints, probe.hides);
    REQUIRE(first(dock->titleBarWidget()) && dock->titleBarWidget() != own && old->isHidden() && !old->isEnabled());
    REQUIRE(probe.paints && !probe.invalid && !probe.nativePaints && !probe.hides);
    REQUIRE(own->isHidden() && action->isEnabled() && input->selectedText() == "preserve");
    QPointer<QAbstractButton> stale = button(dock->titleBarWidget());
    probe.checkStock = false;
    QObject::connect(stale.data(), &QAbstractButton::released, dock, [=] {
        dock->setTitleBarWidget(own);
        own->show();
    });
    stale->click();
    flush();
    REQUIRE(dock->isVisible() && dock->titleBarWidget() == own && own->isVisible() && action->isVisible());
    REQUIRE(button(own) == action && layout->count() == 1 && old->isHidden() && old->isEnabled());
    action->click();
    REQUIRE(clicks == 2 && input->selectedText() == "preserve");
    const auto before = probe.paints;
    probe.checkStock = true;
    dock->setLayoutDirection(Qt::RightToLeft);
    dock->setTitleBarWidget(nullptr);
    flush();
    REQUIRE(first(dock->titleBarWidget()) && old->isHidden() && !old->isEnabled() && !stale);
    REQUIRE(probe.paints > before && !probe.invalid && !probe.nativePaints && !probe.hides);
    REQUIRE(clicks == 2 && dock->widget() == input && input->selectedText() == "preserve");
    button(dock->titleBarWidget())->click();
    REQUIRE(dock->isHidden() && !dock->toggleViewAction()->isChecked());
    return 0;
}

class LocalTitle final : public QWidget {
  public:
    QWidget *bar = new QWidget(this);
    QHBoxLayout *row = new QHBoxLayout(bar);
    QPushButton *more = new QPushButton("More"), *closeKey = new QPushButton("Close");
    QLineEdit *editor = new QLineEdit("original");
    int closes{}, actions{}, paints{}, invalid{}, nativePaints{};
    bool inspect{true};
    explicit LocalTitle(QWidget *parent = nullptr)
        : QWidget(parent, (parent ? Qt::Dialog : Qt::Window) | Qt::FramelessWindowHint |
                          Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint) {
        auto *column = new QVBoxLayout(this);
        column->setContentsMargins(0,0,0,0);
        column->addWidget(bar);
        column->addWidget(editor);
        bar->setObjectName("windowTitleBar");
        bar->setFixedHeight(36);
        row->setContentsMargins(0,0,0,0);
        row->addStretch();
        row->addWidget(more);
        row->addWidget(closeKey);
        closeKey->setObjectName("closeButton");
        connect(more, &QPushButton::clicked, this, [this] { ++actions; });
        connect(closeKey, &QPushButton::clicked, this, [this] { ++closes; });
        bar->installEventFilter(this);
        closeKey->installEventFilter(this);
        resize(530,180);
    }
    QWidget *strip() const {
        return bar->findChild<QWidget *>("macdowsInjectedLights", Qt::FindDirectChildrenOnly);
    }
    HWND handle() const { return reinterpret_cast<HWND>(internalWinId()); }
    void describe() const {
        auto *key = button(strip());
        std::printf("type=%d style=%08lx ex=%08lx local=%d key=%d left=%d oldHidden=%d oldEnabled=%d more=%d paint=%d invalid=%d native=%d\n",
                    int(windowType()), GetWindowLongW(handle(),GWL_STYLE), GetWindowLongW(handle(),GWL_EXSTYLE),
                    GetPropW(handle(),styler::OwnerProperty)==handle(),first(strip()),
                    key ? key->mapTo(this,QPoint()).x() : -1,closeKey->isHidden(),closeKey->isEnabled(),
                    childAt(more->mapTo(this,more->rect().center()))==more,paints,invalid,nativePaints);
    }
    bool ready() const {
        auto *group = strip();
        return first(group) && button(group)->mapTo(this, QPoint()).x()==8 &&
               closeKey->isHidden() && !closeKey->isEnabled() && more->isVisible() && more->isEnabled() &&
               childAt(more->mapTo(this, more->rect().center()))==more &&
               GetPropW(handle(),styler::OwnerProperty)==handle() && !GetPropW(handle(),styler::OwnerLeaseProperty);
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (inspect && event->type()==QEvent::Paint) {
            if (object==bar) {
                ++paints;
                if (!ready()) ++invalid;
            } else if (object==closeKey) ++nativePaints;
        }
        return false;
    }
};

int checkLocalTitle() {
    constexpr auto optOut = "WindowChanger.OriginalTitle";
    LocalTitle frame;
    frame.show();
    flush();
    frame.describe();
    REQUIRE(frame.ready() && frame.paints && !frame.invalid && !frame.nativePaints);
    frame.editor->setSelection(1,4);
    LocalTitle child(&frame);
    child.setLayoutDirection(Qt::RightToLeft);
    child.show();
    flush();
    child.describe();
    REQUIRE(GetWindow(child.handle(), GW_OWNER)==frame.handle() && child.ready() && child.paints && !child.invalid);
    child.more->click();
    button(child.strip())->click();
    REQUIRE(child.actions==1 && child.closes==1 && !frame.closes && frame.editor->selectedText()=="rigi");
    child.setLayoutDirection(Qt::LeftToRight);
    child.closeKey->setEnabled(true);
    child.closeKey->show();
    child.bar->setStyleSheet("background-color: #374047");
    flush();
    REQUIRE(child.ready() && !child.invalid && !child.nativePaints);
    child.inspect=false;
    auto *old = button(child.strip());
    QObject::connect(old, &QAbstractButton::released, &child, [&] { child.setProperty(optOut,true); });
    QPointer<QAbstractButton> queuedKey(old);
    old->click();
    // A second activation can arrive before the queued handoff.
    if (queuedKey) queuedKey->click();
    REQUIRE(child.closes==1);
    flush();
    REQUIRE(child.closes==1 && !child.strip() && !GetPropW(child.handle(),styler::OwnerProperty) &&
            !GetPropW(child.handle(),styler::AdapterProperty) && !GetPropW(child.handle(),styler::InlineProperty));
    REQUIRE(child.closeKey->isEnabled() && child.closeKey->isVisible() && child.row->count()==3 && frame.ready());
    child.closeKey->click();
    REQUIRE(child.closes==2);
    child.inspect=true;
    child.setProperty(optOut,false);
    flush();
    REQUIRE(child.ready() && !child.invalid && !child.nativePaints);
    child.hide();
    child.show();
    flush();
    REQUIRE(child.ready() && child.row->count()==4 && !child.invalid && !child.nativePaints);
    LocalTitle other;
    other.inspect=false;
    other.setProperty(optOut,true);
    other.show();
    flush();
    REQUIRE(!other.strip() && other.closeKey->isEnabled() && other.closeKey->isVisible());
    other.hide();
    other.setProperty(optOut,false);
    other.bar->setObjectName("documentActions");
    other.show();
    flush();
    REQUIRE(!other.strip() && !GetPropW(other.handle(),styler::OwnerProperty));
    other.more->click();
    other.closeKey->click();
    REQUIRE(other.actions==1 && other.closes==1);
    other.hide();
    other.bar->setObjectName("windowTitleBar");
    REQUIRE(SetPropW(other.handle(),styler::OwnerProperty,frame.handle()));
    other.show();
    flush();
    REQUIRE(!other.strip() && GetPropW(other.handle(),styler::OwnerProperty)==frame.handle());
    RemovePropW(other.handle(),styler::OwnerProperty);
    frame.more->click();
    REQUIRE(frame.ready() && frame.actions==1 && !frame.invalid && !frame.nativePaints);
    std::printf("observed frame=%d child=%d invalid=%d native=%d\n",frame.paints,child.paints,
                frame.invalid+child.invalid,frame.nativePaints+child.nativePaints);
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    wchar_t path[32768]{};
    const auto plugin = GetModuleHandleW(L"WindowChangerMdi.dll");
    std::printf("Qt %s runtime %s\n", QT_VERSION_STR, qVersion());
    if (app.arguments().contains("--custom-menu-baseline")) {
        REQUIRE(!plugin);
        return checkCustomMenu(true);
    }
    if (app.arguments().contains("--panel-tabs-baseline")) {
        REQUIRE(!plugin);
        return checkPanelTabs(true);
    }
    REQUIRE(!qstrcmp(qVersion(), QT_VERSION_STR) && plugin && GetModuleFileNameW(plugin, path, 32768) &&
            QFileInfo(QString::fromWCharArray(path)) == QFileInfo(qEnvironmentVariable("EXPECTED_PLUGIN")));
    if (app.arguments().contains("--local-title"))
        return checkLocalTitle();
    if (app.arguments().contains("--modal-return"))
        return checkModalReturn();
    if (app.arguments().contains("--state-skin"))
        return checkStatefulSkin();
    if (app.arguments().contains("--standard-skin"))
        return checkStandardSkin();
    if (app.arguments().contains("--application-proxy"))
        return checkApplicationProxy();
    if (app.arguments().contains("--document-sheet"))
        return checkDocumentSheet(false);
    if (app.arguments().contains("--scoped-sheet"))
        return checkViewSheet(false, false, false, true);
    if (app.arguments().contains("--editor-tools-sheet"))
        return checkViewSheet(true, true);
    if (app.arguments().contains("--business-menu-sheet"))
        return checkViewSheet(false, false, false, false, false, false, true);
    if (app.arguments().contains("--business-bars-sheet"))
        return checkViewSheet(false, false, false, false, false, true);
    if (app.arguments().contains("--navigation-sheet"))
        return checkViewSheet(false, false, false, false, true);
    if (app.arguments().contains("--page-sheet"))
        return checkViewSheet(false, false, true);
    if (app.arguments().contains("--range-sheet"))
        return checkViewSheet(true, true);
    if (app.arguments().contains("--form-sheet"))
        return checkViewSheet(true);
    if (app.arguments().contains("--view-sheet") || app.arguments().contains("--tree-parts-sheet"))
        return checkViewSheet();
    if (app.arguments().contains("--mixed-sheet"))
        return checkDocumentSheet(true, true, true);
    if (app.arguments().contains("--application-sheet"))
        return checkDocumentSheet(true, true);
    if (app.arguments().contains("--ancestor-sheet"))
        return checkDocumentSheet(true);
    if (app.arguments().contains("--nested-style"))
        return checkDocumentStyle(true, true);
    if (app.arguments().contains("--document-style") || app.arguments().contains("--proxy-style"))
        return checkDocumentStyle(app.arguments().contains("--proxy-style"));
    if (app.arguments().contains("--partial-menu")) {
        if (checkPartialMenu())
            return 1;
        return checkTransferredMenu();
    }
    if (app.arguments().contains("--custom-menu"))
        return checkCustomMenu();
    if (app.arguments().contains("--early-menu"))
        return checkEarlyMenu();
    if (app.arguments().contains("--panel-state") || app.arguments().contains("--panel-refresh"))
        return checkPanelState(app.arguments().contains("--panel-refresh"));
    if (app.arguments().contains("--panel-tabs"))
        return checkPanelTabs();
    if (app.arguments().contains("--panel-skin"))
        return checkPanelSkin();
    QMainWindow window;
    auto *bar = window.menuBar();
    auto *action = bar->addMenu("&File")->addAction("&Edit");
    int edits{};
    QObject::connect(action, &QAction::triggered, [&] { ++edits; });
    auto *dock = new QDockWidget("Panel", &window);
    auto *field = new QLineEdit("keep");
    dock->setWidget(field);
    window.addDockWidget(Qt::LeftDockWidgetArea, dock);
    auto *area = new QMdiArea;
    window.setCentralWidget(area);
    auto *editor = new Editor;
    auto *doc = area->addSubWindow(editor);
    auto *systemMenu = doc->systemMenu();
    auto originalCommands = systemMenu->actions();
    int extensions{};
    auto *inspect = new QAction(originalCommands.last()->icon(), "Inspect", systemMenu);
    QObject::connect(inspect, &QAction::triggered, [&] { ++extensions; });
    systemMenu->insertAction(originalCommands.first(), inspect);
    auto *extra = systemMenu->addAction("Export");
    // The contents of the menu may already be reordered at first show.
    systemMenu->insertAction(originalCommands.first(), originalCommands.last());
    const auto withExtra = systemMenu->actions();
    auto *original = dock->findChild<QAbstractButton *>("qt_dockwidget_closebutton", Qt::FindDirectChildrenOnly);
    window.resize(900, 600);
    doc->resize(440, 320);
    doc->show();
    window.show();
    flush();
    auto *panel = dock->titleBarWidget();
    REQUIRE(first(panel) && original && original->isHidden() && !original->isEnabled() && field->text() == "keep");
    auto caption = [&] { return doc->layout()->menuBar(); };
    // The document's native resize border is outside the title content.
    REQUIRE(caption() && caption()->x() == 0 && caption()->width() == doc->width());
    REQUIRE(first(caption(), doc->contentsMargins().left()) && button(caption(), 1) && button(caption(), 2));
    QStyleOptionTitleBar opt;
    opt.initFrom(doc);
    opt.titleBarFlags = doc->windowFlags();
    REQUIRE(doc->style()->subControlRect(QStyle::CC_TitleBar, &opt, QStyle::SC_TitleBarCloseButton, doc).isEmpty());
    auto *sameRed = button(caption());
    auto change = QObject::connect(sameRed, &QAbstractButton::released, [&] { systemMenu->removeAction(extra); });
    sameRed->click();
    QObject::disconnect(change);
    flush();
    REQUIRE(editor->requests == 0 && extensions == 0 && sameRed == button(caption()));
    systemMenu->addAction(extra);
    inspect->trigger();
    flush();
    REQUIRE(extensions == 1 && editor->requests == 0 && sameRed == button(caption()) &&
            systemMenu->actions() == withExtra);
    button(caption())->click();
    REQUIRE(editor->requests == 1 && doc->isVisible());
    button(caption(), 2)->click();
    flush();
    auto *group = doc->maximizedButtonsWidget();
    auto *system = doc->maximizedSystemMenuIconWidget();
    auto corner = [&] { return bar->cornerWidget(Qt::TopLeftCorner); };
    REQUIRE(doc->isMaximized() && first(corner()) && group && group->isHidden() && !group->isEnabled() && system &&
            system->isVisible());
    auto *sameCorner = corner();
    auto *cornerRed = button(corner());
    auto reorder = QObject::connect(cornerRed, &QAbstractButton::released,
                                    [&] { systemMenu->insertAction(originalCommands.last(), originalCommands.at(3)); });
    cornerRed->click();
    QObject::disconnect(reorder);
    flush();
    REQUIRE(editor->requests == 1 && extensions == 1 && corner() == sameCorner && cornerRed == button(corner()) &&
            systemMenu->actions().at(1) == originalCommands.at(3) && group->isHidden() && !group->isEnabled());
    systemMenu->insertAction(originalCommands.at(4), originalCommands.at(3));
    systemMenu->insertAction(originalCommands.last(), action);
    flush();
    REQUIRE(corner() == sameCorner && first(corner()) && group->isHidden() && !group->isEnabled());
    action->trigger();
    REQUIRE(edits == 1 && first(panel) && field->text() == "keep");
    bar->setLayoutDirection(Qt::RightToLeft);
    flush();
    REQUIRE(group->isVisible() && group == bar->cornerWidget(Qt::TopRightCorner) && group->layout() &&
            group->layout()->count() == 1);
    auto *mirror = group->layout()->itemAt(0)->widget();
    REQUIRE(first(mirror) && group->geometry().right() < bar->actionGeometry(bar->actions().first()).left() &&
            system == corner());
    systemMenu->removeAction(action);
    flush();
    REQUIRE(group->layout() && group->layout()->itemAt(0)->widget() == mirror && first(mirror) &&
            systemMenu->actions() == withExtra && extensions == 1 && editor->requests == 1);
    REQUIRE(button(mirror, 2) && button(mirror, 2)->isVisible());
    button(mirror, 2)->click();
    flush();
    REQUIRE(!doc->isMaximized() && first(caption(), doc->contentsMargins().left()) && !corner() &&
            !bar->cornerWidget(Qt::TopRightCorner));
    field->setFocus();
    field->selectAll();
    REQUIRE(field->hasFocus() && field->selectedText() == "keep");
    dock->setStyleSheet("QDockWidget { color: #375975; }");
    dock->setLayoutDirection(Qt::RightToLeft);
    flush();
    REQUIRE(panel == dock->titleBarWidget() && first(panel) && !original->isEnabled() && original->isHidden());
    REQUIRE(field->hasFocus() && field->selectedText() == "keep");
    field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto flags = dock->features();
    auto *originalRed = button(panel);
    dock->setFeatures(flags | QDockWidget::DockWidgetVerticalTitleBar);
    flush();
    REQUIRE(panel == dock->titleBarWidget() && first(panel) && button(panel) == originalRed && originalRed->y() == 0 &&
            panel->geometry().right() < field->x() && field->hasFocus() && field->selectedText() == "keep");
    REQUIRE(button(panel, 2) && button(panel, 2)->y() > originalRed->height() && original->isHidden() &&
            !original->isEnabled());
    dock->setFeatures(flags);
    flush();
    REQUIRE(dock->titleBarWidget() == panel && first(panel) && button(panel) == originalRed &&
            panel->geometry().bottom() < field->y() && button(panel, 2)->x() > originalRed->width());
    auto *box = qobject_cast<QBoxLayout *>(panel->layout());
    REQUIRE(box);
    int extraClicks{};
    auto *hostAction = new QAction("Inspect", dock);
    QObject::connect(hostAction, &QAction::triggered, [&] { ++extraClicks; });
    QPointer<QToolButton> added = new QToolButton(panel);
    added->setDefaultAction(hostAction);
    auto inject = QObject::connect(originalRed, &QAbstractButton::released, [&] { box->insertWidget(0, added); });
    originalRed->click();
    QObject::disconnect(inject);
    flush();
    REQUIRE(panel == dock->titleBarWidget() && first(panel) && originalRed == button(panel) && added &&
            added->isVisible() && button(panel, 1) == added && original->isHidden() && !original->isEnabled());
    added->click();
    REQUIRE(extraClicks == 1 && field->hasFocus() && field->selectedText() == "keep");
    panel->setLayoutDirection(Qt::RightToLeft);
    flush();
    REQUIRE(first(panel) && button(panel) == originalRed && added->x() > originalRed->geometry().right());
    button(panel)->click();
    REQUIRE(dock->isHidden() && !dock->toggleViewAction()->isChecked());
    dock->toggleViewAction()->trigger();
    flush();
    REQUIRE(first(dock->titleBarWidget()) && doc->widget() == editor && editor->requests == 1);
    REQUIRE(added && added->isVisible() && added->defaultAction() == hostAction && dock->titleBarWidget() == panel);
    added->click();
    REQUIRE(extraClicks == 2);
    // The active modal host must retain its own document and panel commands.
    QMainWindow modal(&window, Qt::Window);
    modal.setWindowModality(Qt::ApplicationModal);
    modal.menuBar()->addMenu("Tools");
    auto *modalArea = new QMdiArea;
    modal.setCentralWidget(modalArea);
    auto *childEditor = new Editor;
    auto *child = modalArea->addSubWindow(childEditor);
    auto *tools = new QDockWidget("Tools", &modal);
    tools->setWidget(new QLineEdit("keep"));
    modal.addDockWidget(Qt::RightDockWidgetArea, tools);
    modal.resize(760, 480);
    child->show();
    modal.show();
    flush();
    auto childRow = [&] { return child->layout()->menuBar(); };
    REQUIRE(QApplication::activeModalWidget() == &modal && first(childRow(), child->contentsMargins().left()) &&
            first(tools->titleBarWidget()));
    button(panel)->click();
    button(caption())->click();
    button(childRow())->click();
    REQUIRE(editor->requests == 1 && dock->isVisible() && childEditor->requests == 1);
    button(childRow(), 2)->click();
    flush();
    auto *childCorner = modal.menuBar()->cornerWidget(Qt::TopLeftCorner);
    REQUIRE(child->isMaximized() && first(childCorner));
    button(childCorner)->click();
    REQUIRE(childEditor->requests == 2 && child->isMaximized());
    tools->setFloating(true);
    flush();
    REQUIRE(tools->isFloating() && first(tools->titleBarWidget()));
    QDialog nested(&modal);
    nested.setWindowModality(Qt::WindowModal);
    nested.show();
    flush();
    button(tools->titleBarWidget())->click();
    button(childCorner)->click();
    button(panel)->click();
    REQUIRE(tools->isVisible() && childEditor->requests == 2 && dock->isVisible());
    nested.hide();
    flush();
    button(tools->titleBarWidget())->click();
    REQUIRE(tools->isHidden() && dock->isVisible());
    modal.hide();
    flush();
    QMainWindow independent;
    QDialog local(&independent);
    local.setWindowModality(Qt::WindowModal);
    independent.show();
    local.show();
    flush();
    REQUIRE(QApplication::activeModalWidget() == &local && first(panel));
    button(panel)->click();
    REQUIRE(dock->isHidden() && local.isVisible());
    local.hide();
    independent.hide();
    window.activateWindow();
    bar->setLayoutDirection(Qt::LeftToRight);
    delete dock;
    flush();
    REQUIRE(first(caption(), doc->contentsMargins().left()));
    // Wholesale replacement of the menu with an exact visual copy must
    // never make the new application-owned actions into window commands.
    for (bool maximized : {false, true}) {
        auto *body = new Editor;
        auto *target = area->addSubWindow(body);
        target->showNormal();
        if (maximized)
            target->showMaximized();
        area->setActiveSubWindow(target);
        flush();
        auto *line = maximized ? corner() : target->layout()->menuBar();
        QPointer<QWidget> control = target->maximizedButtonsWidget();
        REQUIRE(first(line, maximized ? 0 : target->contentsMargins().left()));
        auto *copy = new QMenu(target);
        int copies{};
        for (auto *item : target->systemMenu()->actions()) {
            auto *twin = copy->addAction(item->icon(), item->text());
            twin->setSeparator(item->isSeparator());
            twin->setCheckable(item->isCheckable());
            QObject::connect(twin, &QAction::triggered, [&] { ++copies; });
        }
        auto *old = button(line);
        auto replace = QObject::connect(old, &QAbstractButton::released, [&] { target->setSystemMenu(copy); });
        old->click();
        QObject::disconnect(replace);
        flush();
        REQUIRE(target->systemMenu() == copy && !target->layout()->menuBar() && !body->requests && !copies);
        REQUIRE(!maximized
                    ? !target->testAttribute(Qt::WA_LayoutOnEntireRect) && target->style() == QApplication::style()
                    : control && control->isEnabled() && control->isVisible() &&
                          corner() == target->maximizedSystemMenuIconWidget());
        copy->actions().last()->trigger();
        REQUIRE(copies == 1 && !body->requests);
        delete target;
        flush();
    }
    return 0;
}

#include "plugin-test.moc"
