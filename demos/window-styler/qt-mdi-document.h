#pragma once
#include "qt-mdi-title.h"
#include <QDockWidget>
#include <QDynamicPropertyChangeEvent>
#include <QVariant>
#include <QLabel>
#include <QMetaClassInfo>
#include <QRegularExpression>
#include <QVector>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QToolButton>
#include <QWhatsThis>
#include <QStyleOptionTitleBar>
#include <typeinfo>

namespace macdows {
// Normal QMdiSubWindow paints a complex style control in its top margin.
// Give that same band to the existing layout's menu slot. Keep Qt's frame,
// drag/resize machinery, window flags and all system actions.
class MdiDocument final : public QObject {
    using OwnedStyle = MdiTitle::OwnedStyle;
    class Frame final : public OwnedStyle {
      public:
        explicit Frame(QStyle *base) : OwnedStyle(base) {}
        bool replaced{};
        // A Qt stylesheet may wrap the document's explicit style. Record
        // only the actual wrapper delegating this document's polish to us.
        QPointer<QStyle> wrapper;
        mutable const QStyleOptionComplex *probe{};
        bool verified{};
        using OwnedStyle::polish;
        void polish(QWidget *widget) override {
            if (widget && widget == parent() && widget->style() != this &&
                widget->style()->inherits("QStyleSheetStyle"))
                wrapper = widget->style();
            if (widget == parent())
                verified = false;
            OwnedStyle::polish(widget);
        }
        void drawComplexControl(ComplexControl c, const QStyleOptionComplex *o, QPainter *p,
                                const QWidget *w = nullptr) const override {
            if (replaced && c == CC_TitleBar)
                return;
            QProxyStyle::drawComplexControl(c, o, p, w);
        }
        QRect subControlRect(ComplexControl c, const QStyleOptionComplex *o, SubControl sc,
                             const QWidget *w = nullptr) const override {
            if (probe && o == probe && c == CC_TitleBar && sc == SC_TitleBarCloseButton) {
                probe = nullptr;
                return {};
            }
            if (replaced && c == CC_TitleBar && sc != SC_TitleBarLabel)
                return {};
            return QProxyStyle::subControlRect(c, o, sc, w);
        }
        SubControl hitTestComplexControl(ComplexControl c, const QStyleOptionComplex *o, const QPoint &p,
                                         const QWidget *w = nullptr) const override {
            if (replaced && c == CC_TitleBar)
                return SC_None;
            return QProxyStyle::hitTestComplexControl(c, o, p, w);
        }
    };
    using Light = MdiTitle::Light;
    using SystemCommands = MdiTitle::SystemCommands;
    SystemCommands commands;
    QPointer<QMdiSubWindow> doc;
    QPointer<QVBoxLayout> layout;
    QPointer<Frame> frame;
    QPointer<QStyle> sourceStyle;
    using ProxyChain = QVector<QPointer<QProxyStyle>>;
    ProxyChain proxies;
    static constexpr auto stateKey = "MacdowsMdiTitleState";
    // Only declared stateful layers need a snapshot. Qt shares QByteArray
    // storage until a host changes its state.
    struct Snapshot {
        QPointer<QProxyStyle> source;
        QByteArray value;
    };
    QVector<Snapshot> snapshots;
    QPointer<QStyle> sourceBase;
    // QObject ownership follows each edge. QStyle::proxy() can instead
    // report the outermost proxy, including for a deeply nested leaf.
    static bool ownedBase(QStyle *base, QProxyStyle *owner, QStyle *root) {
        if (!base || base->parent() != owner)
            return false;
        const auto *delegate = base->proxy();
        return delegate == owner || delegate == root;
    }
    // Require an explicit contract on the concrete class. The constructor
    // receives a private base and, for StateV1, only immutable value data.
    enum class ProxyKind {
        Unsupported,
        Standard,
        Stateful
    };
    static ProxyKind proxyKind(QProxyStyle *proxy) {
        if (typeid(*proxy) == typeid(QProxyStyle))
            return ProxyKind::Standard;
        const auto *meta = proxy->metaObject();
        const int index = meta->indexOfClassInfo("MacdowsMdiTitle");
        if (index < meta->classInfoOffset())
            return ProxyKind::Unsupported;
        const auto value = meta->classInfo(index).value();
        if (!qstrcmp(value, "StandardV1"))
            return ProxyKind::Standard;
        if (!qstrcmp(value, "StateV1") && meta->indexOfProperty(stateKey) < 0)
            return ProxyKind::Stateful;
        return ProxyKind::Unsupported;
    }
    static bool matchesState(QProxyStyle *proxy, const QByteArray &state) {
        if (!proxy)
            return false;
        const auto current = proxy->property(stateKey);
        return current.userType() == QMetaType::QByteArray && current.toByteArray() == state;
    }
    static QStyle *copyProxies(const ProxyChain &chain, QStyle *base, QVector<Snapshot> &next) {
        for (auto i = chain.size(); i > 0; --i) {
            auto *source = chain.at(i - 1).data();
            if (!source) {
                delete base;
                return nullptr;
            }
            if (typeid(*source) == typeid(QProxyStyle)) {
                base = new OwnedStyle(base);
                continue;
            }
            QPointer<QStyle> child(base);
            const bool stateful = proxyKind(source) == ProxyKind::Stateful;
            if (stateful) {
                const auto state = source->property(stateKey);
                if (state.userType() != QMetaType::QByteArray) {
                    delete base;
                    return nullptr;
                }
                next.append(Snapshot{source, state.toByteArray()});
            }
            auto *object = stateful ? source->metaObject()->newInstance(Q_ARG(QStyle *, base),
                                                                        Q_ARG(QByteArray, next.last().value))
                                    : source->metaObject()->newInstance(Q_ARG(QStyle *, base));
            auto *copy = qobject_cast<QProxyStyle *>(object);
            if (!copy || !child || !chain.at(i - 1) || typeid(*copy) != typeid(*source) || copy->parent() ||
                (stateful && (!matchesState(source, next.last().value) || !matchesState(copy, next.last().value))) ||
                copy->baseStyle() != child || child->parent() != copy || child->proxy() != copy) {
                delete object;
                delete child.data();
                return nullptr;
            }
            base = copy;
        }
        // Qt 5 can forward DeferredDelete to the base. Only retire an
        // adapter-owned outer layer when the document changes styles.
        return !chain.isEmpty() && typeid(*base) != typeid(OwnedStyle) ? new OwnedStyle(base) : base;
    }
    bool baseChanged() const {
        if (proxies.isEmpty())
            return false;
        auto *root = proxies.first().data();
        // A global sheet owns the application's proxy, but is not part
        // of the proxy chain. Never copy or reparent the sheet itself.
        if (!root || !sourceStyle ||
            (root != sourceStyle &&
             (localStyle || root->parent() != sourceStyle || !sourceStyle->inherits("QStyleSheetStyle"))))
            return true;
        for (const auto &snapshot : snapshots)
            if (!matchesState(snapshot.source, snapshot.value))
                return true;
        QStyle *expected = root;
        for (const auto &proxy : proxies) {
            if (!proxy || proxy.data() != expected)
                return true;
            expected = proxy->baseStyle();
            if (!ownedBase(expected, proxy, root))
                return true;
        }
        return !sourceBase || expected != sourceBase;
    }
    QMetaObject::Connection styleDestroyed;
    bool localStyle{};
    QPointer<QWidget> row;
    QPointer<QLabel> label;
    QPointer<QToolButton> icon, shade, help;
    QPointer<QMenu> menu;
    QMetaObject::Connection menuDestroyed;
    std::array<QPointer<QAction>, 3> actions{};
    std::array<QPointer<Light>, 3> lights{};
    QMargins applied;
    bool busy{}, pending{};
    QPointer<QWidget> surface;
    // Qt merges into the top-level QMainWindow only. An inner frame's
    // menu belongs to the application, even when the document fills it.
    bool localMaximizedSurface(QWidget *top) const {
        if (!top || top->testAttribute(Qt::WA_CanHostQMdiSubWindowTitleBar) || doc->maximizedButtonsWidget() ||
            doc->maximizedSystemMenuIconWidget())
            return false;
        if (auto *panel = qobject_cast<QDockWidget *>(top))
            return panel->isFloating();
        auto *host = qobject_cast<QMainWindow *>(top);
        if (!host)
            return false;
        auto *bar = qobject_cast<QMenuBar *>(host->menuWidget());
        return !bar || bar->isHidden();
    }
    void watchSurface() {
        auto *next = doc->window();
        if (surface == next)
            return;
        cancel();
        if (surface && surface != doc)
            surface->removeEventFilter(this);
        surface = next;
        if (surface != doc)
            surface->installEventFilter(this);
        // Qt may start painting a local title while the layout still
        // reports the old, merged menu's zero margin. Request its own
        // geometry constraints once when the document changes surface.
        if (doc->isMaximized() && doc->mdiArea() && doc->mdiArea()->viewMode() == QMdiArea::SubWindowView &&
            !doc->contentsMargins().top() && localMaximizedSurface(next)) {
            QEvent request(QEvent::LayoutRequest);
            QCoreApplication::sendEvent(doc, &request);
        }
    }
    bool hasLocalTitle() const {
        if (!doc || doc->isHidden())
            return false;
        // Require Qt's own title band as well as the absence of a merge.
        if (doc->isMaximized() && (doc->contentsMargins().top() <= 0 || !localMaximizedSurface(doc->window())))
            return false;
        return (!doc->isMinimized() || frame) && doc->mdiArea() &&
               doc->mdiArea()->viewMode() == QMdiArea::SubWindowView &&
               doc->windowFlags().testFlag(Qt::WindowSystemMenuHint) &&
               !doc->windowFlags().testFlag(Qt::FramelessWindowHint);
    }
    bool restoreInPlace() const {
        return doc->isMinimized() && !doc->isShaded();
    }
    QAction *greenCommand() const {
        return commands[doc->isMaximized() ? SystemCommands::Restore : SystemCommands::Maximize];
    }
    bool installedFrame() const {
        return frame && doc && (doc->style() == frame || doc->style() == frame->wrapper);
    }
    // Apply the same contract at every level of the cascade. Even a local
    // wildcard or QAbstractButton selector could resize the title controls.
    // Match only classes that cannot select the title's label, tool buttons,
    // custom QAbstractButton lights or the subwindow frame itself.
    static bool compatiblePalette(const QString &sheet) {
        static const QRegularExpression colors([] {
            // Accept only complete color literals. In particular, a function
            // argument must not consume the next declaration or selector.
            const QString channel = R"((?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9]))";
            const QString color = QStringLiteral(R"((?:#(?:[0-9a-fA-F]{6}|[0-9a-fA-F]{3})|transparent|)"
                                                 R"(rgb\(\s*%1\s*,\s*%1\s*,\s*%1\s*\)|)"
                                                 R"(rgba\(\s*%1\s*,\s*%1\s*,\s*%1\s*,\s*%1\s*\)))")
                                      .arg(channel);
            // An ancestor may narrow the scope, never the final widget type.
            // Keep unqualified title labels, tool buttons and generic widgets out.
            const QString id = R"((?:#[A-Za-z_][A-Za-z0-9_-]*)?)";
            const QString scope = QStringLiteral(R"((?:Q[A-Za-z0-9_]+%1(?:\s*>\s*|\s+))*)").arg(id);
            const QString editor =
                R"(Q(?:LineEdit|TextEdit|PlainTextEdit|TextBrowser|KeySequenceEdit|DialogButtonBox|ComboBox|FontComboBox|)"
                R"(AbstractSpinBox|SpinBox|DoubleSpinBox|DateTimeEdit|DateEdit|TimeEdit|)"
                R"(PushButton|CommandLinkButton|CheckBox|RadioButton|GroupBox|Slider|Dial|ProgressBar))" +
                id + R"((?::!?(?:enabled|disabled|focus|hover|pressed|checked|unchecked|read-only|editable|default))*)";
            // Match a subcontrol only together with its specific body widget.
            // A group-box title is a form label, never the MDI caption.
            const QString parts =
                QStringLiteral(
                    R"(Q(?:(?:ComboBox|FontComboBox)%1::(?:drop-down|down-arrow)|)"
                    R"((?:AbstractSpinBox|SpinBox|DoubleSpinBox|DateTimeEdit|DateEdit|TimeEdit)%1::(?:up|down)-(?:button|arrow)|)"
                    R"((?:CheckBox|RadioButton)%1::indicator|GroupBox%1::(?:title|indicator)|)"
                    R"(Slider%1::(?:groove|handle|add-page|sub-page)|ProgressBar%1::chunk))"
                    R"((?::!?(?:horizontal|vertical|hover|pressed|enabled|disabled|active|focus|checked|unchecked|indeterminate|editable|read-only))*)")
                    .arg(id);
            const QString view = R"(Q(?:AbstractItemView|(?:Tree|List|Table)(?:View|Widget)))" + id +
                                 R"((?:::item)?(?::(?:selected|hover|active|disabled|focus))*)";
            // Branches, checks and sort arrows belong to the item view.
            // Keep the final class explicit so no title subcontrol matches.
            const QString viewParts =
                QStringLiteral(
                    R"(Q(?:Tree(?:View|Widget)%1::branch|(?:AbstractItemView|(?:Tree|List|Table)(?:View|Widget))%1::indicator|)"
                    R"(TableCornerButton%1::section|HeaderView%1::(?:up|down)-arrow))"
                    R"((?::!?(?:open|closed|has-children|has-siblings|adjoins-item|selected|hover|active|enabled|disabled|)"
                    R"(pressed|focus|checked|unchecked|indeterminate|horizontal|vertical|on|off))*)")
                    .arg(id);
            const QString page =
                QStringLiteral(
                    R"(Q(?:TabWidget%1|TabBar%1(?:::tab)?|HeaderView%1(?:::section)?))"
                    R"((?::!?(?:selected|hover|active|disabled|enabled|focus|pressed|first|last|middle|only-one))*)")
                    .arg(id);
            const QString navigation =
                QStringLiteral(
                    R"(Q(?:ScrollArea%1|ScrollBar%1(?:::(?:handle|add-line|sub-line|add-page|sub-page|up-arrow|down-arrow|left-arrow|right-arrow))?)"
                    R"(|Splitter%1(?:::handle)?|ToolBox%1(?:::tab)?)"
                    R"()(?::!?(?:horizontal|vertical|hover|pressed|enabled|disabled|active|selected|first|last|middle))*)")
                    .arg(id);
            // Title children are unnamed and their parent is the document row.
            // Only accept a named leaf or an immediate business-bar child.
            const QString bars =
                QStringLiteral(
                    R"((?:QToolBar%1(?:::(?:handle|separator))?|QStatusBar%1(?:::item)?|)"
                    R"(QToolBar%1\s*>\s*QToolButton%1|QStatusBar%1\s*>\s*QLabel%1|)"
                    R"(Q(?:ToolButton|Label)#[A-Za-z_][A-Za-z0-9_-]*))"
                    R"((?::!?(?:horizontal|vertical|hover|pressed|checked|unchecked|enabled|disabled|focus|active))*)")
                    .arg(id);
            // Menu style rules may also reach the document's system menu.
            // Only palette declarations are allowed, never metrics or icons.
            const QString menus =
                QStringLiteral(
                    R"(Q(?:MenuBar%1(?:::item)?|Menu%1(?:::(?:item|separator|indicator|icon|right-arrow))?))"
                    R"((?::!?(?:selected|hover|pressed|checked|unchecked|enabled|disabled|active|default|exclusive|non-exclusive))*)")
                    .arg(id);
            const QString body = scope + QStringLiteral(R"((?:%1|%2|%3|%4|%5|%6|%7|%8))")
                                             .arg(editor, view, page, navigation, bars, menus, parts, viewParts);
            const QString property = R"((?:(?:selection-)?(?:background-)?|alternate-background-)color\s*:\s*)" + color;
            return QStringLiteral(R"(\A\s*(?:(?:QMdiSubWindow\s*\{\s*color\s*:\s*%1\s*;?\s*\})"
                                  R"(|%2(?:\s*,\s*%2)*\s*\{\s*%3(?:\s*;\s*%3)*\s*;?\s*\})\s*)+\z)")
                .arg(color, body, property);
        }());
        if (!sheet.contains(QStringLiteral("/*")))
            return colors.match(sheet).hasMatch();
        // Keep the boundary between tokens. Unterminated comments fail the
        // same whole-sheet check as unknown declarations and title rules.
        static const QRegularExpression comment(QStringLiteral(R"(/\*.*?\*/)"),
                                                QRegularExpression::DotMatchesEverythingOption);
        return colors.match(QString(sheet).replace(comment, QStringLiteral(" "))).hasMatch();
    }
    bool compatibleSheet() const {
        if (!doc->style()->inherits("QStyleSheetStyle"))
            return false;
        const auto global = qApp->styleSheet();
        if (!global.isEmpty() && !compatiblePalette(global))
            return false;
        const auto sheet = doc->styleSheet();
        if (!sheet.isEmpty() && !compatiblePalette(sheet))
            return false;
        bool found = !sheet.isEmpty() || !global.isEmpty();
        for (auto *ancestor = doc->parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
            const auto inherited = ancestor->styleSheet();
            if (inherited.isEmpty())
                continue;
            if (!compatiblePalette(inherited))
                return false;
            found = true;
        }
        return found;
    }
    bool delegatesTitle() const {
        if (!installedFrame())
            return false;
        if (doc->style() == frame || frame->verified)
            return true;
        if (!compatibleSheet())
            return false;
        // Confirm delegation by the option identity, ignoring the returned
        // rectangle. All placement still belongs to the original layout.
        QStyleOptionTitleBar option;
        option.initFrom(doc);
        option.titleBarFlags = doc->windowFlags();
        QScopedValueRollback<const QStyleOptionComplex *> guard(frame->probe, &option);
        doc->style()->subControlRect(QStyle::CC_TitleBar, &option, QStyle::SC_TitleBarCloseButton, doc);
        frame->verified = !frame->probe;
        return frame->verified;
    }
    bool owns() const {
        if (!hasLocalTitle() || !layout || !row || !label || !icon || !shade || !frame || !menu || !sourceStyle ||
            !installedFrame() || baseChanged() ||
            bool(help) != doc->windowFlags().testFlag(Qt::WindowContextHelpButtonHint) || doc->layout() != layout ||
            layout->menuBar() != row || row->parentWidget() != doc || doc->systemMenu() != menu ||
            layout->count() != 1 || layout->itemAt(0)->widget() != doc->widget())
            return false;
        for (int i = 0; i < 3; ++i)
            if (bool(lights[i]) != bool(actions[i]))
                return false;
        return commands.present(menu) && actions[0] == commands[SystemCommands::Close] &&
               actions[1] == commands[restoreInPlace() ? SystemCommands::Restore : SystemCommands::Minimize] &&
               actions[2] == greenCommand();
    }
    void cancel() {
        for (auto &light : lights)
            if (light)
                light->cancelPress();
        if (icon)
            icon->setDown(false);
        if (shade)
            shade->setDown(false);
        if (help)
            help->setDown(false);
    }
    void suspend() {
        cancel();
        if (frame)
            frame->replaced = false;
        if (row) {
            row->hide();
            if (layout && layout->menuBar() == row)
                layout->setMenuBar(nullptr);
            if (doc)
                doc->setAttribute(Qt::WA_LayoutOnEntireRect, false);
            if (doc && doc->layout() == layout && layout) {
                if (layout->contentsMargins() == applied)
                    layout->setContentsMargins(QMargins());
                layout->invalidate();
                layout->activate();
            }
            row->deleteLater();
            row = nullptr;
        }
        actions = {};
        lights = {};
        label = nullptr;
        icon = nullptr;
        shade = nullptr;
        help = nullptr;
    }
    void refresh() {
        if (!owns())
            return;
        auto margins = doc->contentsMargins();
        if (row->height() != margins.top() || row->maximumHeight() != margins.top())
            row->setFixedHeight(margins.top());
        margins.setTop(0);
        applied = margins;
        if (layout->contentsMargins() != applied)
            layout->setContentsMargins(applied);
        auto inset = applied;
        inset.setLeft(applied.left() + Light::Leading);
        inset.setTop(applied.bottom());
        inset.setBottom(0);
        if (row->layout()->contentsMargins() != inset)
            row->layout()->setContentsMargins(inset);
        for (int i = 0; i < 3; ++i) {
            if (!lights[i] || !actions[i])
                continue;
            lights[i]->setVisible(actions[i]->isVisible() &&
                                  (i != 1 || doc->windowFlags().testFlag(Qt::WindowMinimizeButtonHint)) &&
                                  (i != 2 || (!doc->isMaximized() && !commands.custom()) ||
                                   doc->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)));
            lights[i]->setEnabled(actions[i]->isEnabled());
        }
        QString text = doc->windowTitle();
        text.replace("[*]", doc->isWindowModified() ? "*" : "");
        label->setText(text);
        icon->setIcon(doc->windowIcon().isNull()
                          ? doc->style()->standardIcon(QStyle::SP_TitleBarMenuButton, nullptr, doc)
                          : doc->windowIcon());
        if (shade) {
            shade->setIcon(doc->style()->standardIcon(
                doc->isShaded() ? QStyle::SP_TitleBarUnshadeButton : QStyle::SP_TitleBarShadeButton, nullptr, doc));
            shade->setAccessibleName(doc->isShaded() ? tr("Unshade") : tr("Shade"));
            shade->setVisible(doc->windowFlags().testFlag(Qt::WindowShadeButtonHint));
        }
        if (help)
            help->setIcon(doc->style()->standardIcon(QStyle::SP_TitleBarContextHelpButton, nullptr, doc));
        const bool active = doc->mdiArea()->activeSubWindow() == doc;
        row->setBackgroundRole(active ? QPalette::Highlight : QPalette::Window);
        label->setForegroundRole(active ? QPalette::HighlightedText : QPalette::WindowText);
    }
    void watchProxies(const ProxyChain &next) {
        if (proxies == next)
            return;
        for (const auto &proxy : proxies)
            if (proxy)
                proxy->removeEventFilter(this);
        proxies = next;
        for (const auto &proxy : proxies)
            proxy->installEventFilter(this);
    }
    // A document can opt out of the application style with QWidget::setStyle.
    // Keep the borrowed object with its owner. Only give a fresh factory
    // instance to QProxyStyle, which takes ownership of its base style.
    bool prepareFrame() {
        const bool installed = installedFrame();
        const bool local = installed ? localStyle && sourceStyle : doc->testAttribute(Qt::WA_SetStyle);
        // A pre-existing sheet can hide an unknown explicit host style.
        // Only the inherited application style is known at first contact.
        const bool inheritedSheet =
            !installed && !local && doc->testAttribute(Qt::WA_WState_Polished) && compatibleSheet();
        auto *style = installed ? (local ? sourceStyle.data() : QApplication::style())
                                : (inheritedSheet ? QApplication::style() : doc->style());
        if (!style || (!installed && !inheritedSheet && !doc->styleSheet().isEmpty()) ||
            (!local && style != QApplication::style()) || (local && style->proxy() != style)) {
            watchProxies({});
            return false;
        }
        // A host may reuse a previously borrowed style after a custom skin.
        // Rebuild its observer chain even if the root pointer is unchanged.
        if (installed && style == sourceStyle && local == localStyle && !baseChanged())
            return true;

        // Follow only owned links. A custom proxy can paint extra controls
        // even without Q_OBJECT. Keep observing its plain outer wrappers so
        // a later setBaseStyle can bring the document back into scope.
        ProxyChain chain;
        auto *skin = style;
        // QApplication reparents its current style to the sheet wrapper.
        // Only borrow the unique, directly owned style as a model.
        // The application wrapper itself stays in charge of the cascade.
        const bool globalSheet = !local && !qApp->styleSheet().isEmpty();
        if (globalSheet) {
            if (style->parent() != qApp || !style->inherits("QStyleSheetStyle") ||
                !compatiblePalette(qApp->styleSheet()))
                return false;
            const auto bases = style->findChildren<QStyle *>(QString(), Qt::FindDirectChildrenOnly);
            if (bases.size() != 1 || bases.first()->proxy() != bases.first())
                return false;
            skin = bases.first();
        }
        auto *root = skin;
        while (auto *proxy = qobject_cast<QProxyStyle *>(skin)) {
            if (proxyKind(proxy) == ProxyKind::Unsupported || chain.contains(proxy)) {
                watchProxies(chain);
                return false;
            }
            chain.append(proxy);
            skin = proxy->baseStyle();
            if (!ownedBase(skin, proxy, root)) {
                watchProxies(chain);
                return false;
            }
        }
        watchProxies(chain);
        if (local || globalSheet || !chain.isEmpty()) {
#if QT_VERSION < QT_VERSION_CHECK(6, 1, 0)
            const auto key = skin->objectName();
#else
            const auto key = skin->name();
#endif
            if (key.compare("Fusion", Qt::CaseInsensitive) && key.compare("Windows", Qt::CaseInsensitive) &&
                key.compare("WindowsVista", Qt::CaseInsensitive) && key.compare("Windows11", Qt::CaseInsensitive))
                return false;
        }
        auto *base = MdiTitle::copyStyle(skin);
        if (!base || base->metaObject() != skin->metaObject() || typeid(*base) != typeid(*skin)) {
            delete base;
            return false;
        }
        QVector<Snapshot> next;
        base = copyProxies(chain, base, next);
        if (!base)
            return false;
        snapshots.swap(next);
        sourceBase = chain.isEmpty() ? nullptr : skin;
        disconnect(styleDestroyed);
        sourceStyle = style;
        localStyle = local;
        if (local)
            styleDestroyed = connect(style, &QObject::destroyed, this, [this] {
                cancel();
                schedule();
            });
        if (frame)
            frame->setBaseStyle(base);
        else {
            frame = new Frame(base);
            frame->setParent(doc);
        }
        return true;
    }
    void updateStyle() {
        // Keep the existing title, buttons and editor during a style change.
        // Avoid publishing the zero margins Qt uses inside StyleChange.
        if (!prepareFrame()) {
            if (installedFrame() || (frame && frame->wrapper))
                resetFrame();
            else
                suspend();
            return;
        }
        auto saved = layout;
        const bool enabled = saved && saved->isEnabled();
        if (enabled)
            saved->setEnabled(false);
        // An explicit widget style opts out when QApplication installs
        // its first sheet. Let Qt wrap our frame exactly as at first attach.
        if (!installedFrame() || (!localStyle && doc->style() == frame && !qApp->styleSheet().isEmpty()))
            doc->setStyle(frame);
        else {
            QEvent change(QEvent::StyleChange);
            QCoreApplication::sendEvent(doc, &change);
        }
        if (!delegatesTitle())
            resetFrame();
        else if (owns())
            refresh();
        else
            suspend();
        if (saved && enabled) {
            saved->setEnabled(true);
            saved->invalidate();
            saved->activate();
            // A different frame inset can leave the row size unchanged. Qt
            // then defers its child layout past a synchronous host repaint.
            if (row && row->layout())
                row->layout()->activate();
        }
    }
    void watchMenu(QMenu *next) {
        if (menu)
            menu->removeEventFilter(this);
        disconnect(menuDestroyed);
        menu = next;
        if (menu) {
            menu->installEventFilter(this);
            menuDestroyed = connect(menu, &QObject::destroyed, this, [this] {
                cancel();
                schedule();
            });
        }
    }
    void sync() {
        if (!doc || busy)
            return;
        MdiMenuOrigins::Update operation(commands.registry());
        QScopedValueRollback<bool> guard(busy, true);
        watchSurface();
        if (!doc)
            return;
        // Return a non-delegating sheet to its original base. A new
        // wrapper installed by the host must keep its own choice of style.
        if (frame && frame->wrapper && doc->style() != frame && !delegatesTitle()) {
            resetFrame();
            return;
        }
        if (!menu || doc->systemMenu() != menu) {
            // Observe a replacement even while its actions are incomplete.
            // Publishing the final action can be the only later notification.
            const bool follow = commands.canFollow(doc);
            if (follow && menu != doc->systemMenu())
                watchMenu(doc->systemMenu());
            if (!follow || !commands.bind(doc)) {
                if (frame || row)
                    resetFrame();
                return;
            }
        }
        // A revoked or incomplete custom declaration returns the original
        // frame as well as its commands. Keep listening for a later rebind.
        if (frame && commands.custom() && !commands.present(menu))
            resetFrame();
        if (row && frame && hasLocalTitle() &&
            (!installedFrame() || !sourceStyle || baseChanged() ||
             (!localStyle && sourceStyle != QApplication::style()))) {
            updateStyle();
            return;
        }
        // Without a merge Qt can keep the same local title through
        // maximize/restore. Reuse the button and retire any prior gesture.
        if (row && lights[2] && hasLocalTitle() && greenCommand() && actions[2] != greenCommand()) {
            cancel();
            actions[2] = greenCommand();
            const auto name = actions[2]->iconText();
            lights[2]->setAccessibleName(name);
            lights[2]->setToolTip(name);
        }
        if (owns()) {
            refresh();
            return;
        }
        if (row)
            suspend();
        if (!hasLocalTitle() || !doc->widget() || doc->testAttribute(Qt::WA_LayoutOnEntireRect) ||
            doc->contentsMargins().top() <= 0)
            return;
        layout = qobject_cast<QVBoxLayout *>(doc->layout());
        if (!layout || !layout->isEnabled() || layout->menuBar() || layout->contentsMargins() != QMargins() ||
            layout->count() != 1 || layout->itemAt(0)->widget() != doc->widget() || !commands.bind(doc))
            return;
        if (!prepareFrame()) {
            if (installedFrame())
                resetFrame();
            return;
        }
        actions = {commands[SystemCommands::Close],
                   commands[restoreInPlace() ? SystemCommands::Restore : SystemCommands::Minimize], greenCommand()};
        row = new QWidget(doc);
        row->setMouseTracking(true);
        row->setAutoFillBackground(true);
        row->setLayoutDirection(Qt::LeftToRight);
        auto *line = new QHBoxLayout(row);
        line->setSpacing(0);
        for (int i = 0; i < 3; ++i) {
            if (!actions[i])
                continue;
            auto *light = new Light(row, QColor(macdows::QtTitleLight::Tints[i]), actions[i]);
            line->addWidget(light);
            lights[i] = light;
            connect(light, &QAbstractButton::clicked, this, [this, light, i] {
                if (!light->takePress() || busy || lights[i] != light || !attached() || !light->isVisible() ||
                    !light->isEnabled() || !actions[i]->isEnabled() || !actions[i]->isVisible() ||
                    !Light::inputAllowed(light))
                    return;
                actions[i]->trigger();
            });
        }
        icon = new QToolButton(row);
        icon->setAutoRaise(true);
        icon->installEventFilter(this);
        icon->setFocusPolicy(Qt::NoFocus);
        icon->setAccessibleName(tr("System menu"));
        icon->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
        line->addWidget(icon);
        connect(icon, &QToolButton::clicked, this, [this, source = icon] {
            if (source == icon && attached() && Light::inputAllowed(source))
                doc->showSystemMenu();
        });
        label = new QLabel(row);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setTextFormat(Qt::PlainText);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        line->addWidget(label, 1);
        shade = new QToolButton(row);
        shade->setAutoRaise(true);
        shade->setFocusPolicy(Qt::NoFocus);
        shade->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
        line->addWidget(shade);
        connect(shade, &QToolButton::clicked, this, [this, source = shade] {
            if (source != shade || !attached() || !source->isVisible() || !Light::inputAllowed(source) ||
                !doc->windowFlags().testFlag(Qt::WindowShadeButtonHint))
                return;
            if (doc->isShaded())
                doc->showNormal();
            else
                doc->showShaded();
            schedule();
        });
        if (doc->windowFlags().testFlag(Qt::WindowContextHelpButtonHint)) {
            help = new QToolButton(row);
            help->setAutoRaise(true);
            help->setFocusPolicy(Qt::NoFocus);
            help->setAccessibleName(tr("What's This?"));
            help->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
            line->addWidget(help);
            connect(help, &QToolButton::clicked, this, [this, source = help] {
                if (source == help && attached() && source->isVisible() && Light::inputAllowed(source))
                    QWhatsThis::enterWhatsThisMode();
            });
        }
        // Qt resets the frame margins to zero during StyleChange. Do not
        // let the body see a transient resize (editors may mark it dirty).
        layout->setEnabled(false);
        doc->setAttribute(Qt::WA_LayoutOnEntireRect);
        layout->setMenuBar(row);
        if (!installedFrame())
            doc->setStyle(frame);
        if (!delegatesTitle()) {
            if (layout)
                layout->setEnabled(true);
            resetFrame();
            return;
        }
        if (!owns()) {
            if (layout)
                layout->setEnabled(true);
            suspend();
            return;
        }
        refresh();
        row->show();
        layout->setEnabled(true);
        layout->invalidate();
        layout->activate();
        if (!row || row->isHidden() || !owns()) {
            suspend();
            return;
        }
        frame->replaced = true;
        doc->update();
    }
    void resetFrame() {
        QPointer<QLayout> saved = doc->layout();
        const bool enabled = saved && saved->isEnabled();
        if (enabled)
            saved->setEnabled(false);
        suspend();
        if (installedFrame() || (frame && frame->wrapper && frame->parent() == doc)) {
            if (installedFrame())
                doc->setStyle(localStyle ? sourceStyle.data() : nullptr);
            // Another widget can retain the same stylesheet object. Leave
            // its backing style alive until Qt releases the last reference.
            if (frame && frame->wrapper)
                connect(frame->wrapper, &QObject::destroyed, frame, &QObject::deleteLater);
            else if (frame)
                frame->deleteLater();
        }
        disconnect(styleDestroyed);
        // Only the current document style may trigger a later reattach.
        if (!proxies.isEmpty() && doc->style() != proxies.first() &&
            (!proxies.first() || doc->style() != qApp->style() || proxies.first()->parent() != doc->style()))
            watchProxies({});
        snapshots.clear();
        sourceBase = nullptr;
        frame = nullptr;
        sourceStyle = nullptr;
        localStyle = false;
        if (saved && enabled) {
            saved->setEnabled(true);
            saved->invalidate();
            saved->activate();
        }
    }
    void schedule() {
        if (pending || busy)
            return;
        pending = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                pending = false;
                sync();
            },
            Qt::QueuedConnection);
    }
    bool eventFilter(QObject *obj, QEvent *e) override {
        // A document can move inside the viewport without moving the host.
        if ((obj == doc || obj == surface) && (e->type() == QEvent::Move || e->type() == QEvent::Resize)) {
            cancel();
            return false;
        }
        if (busy || !doc)
            return false;
        if (e->type() == QEvent::ChildAdded || e->type() == QEvent::ChildRemoved ||
            (e->type() == QEvent::DynamicPropertyChange &&
             static_cast<QDynamicPropertyChangeEvent *>(e)->propertyName() == stateKey)) {
            // Do not inspect a child under construction in ChildAdded.
            for (const auto &proxy : proxies) {
                if (obj != proxy)
                    continue;
                cancel();
                schedule();
                return false;
            }
        }
        if (obj == icon && e->type() == QEvent::MouseButtonDblClick &&
            static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton && attached() && actions[0]->isEnabled() &&
            actions[0]->isVisible() && Light::inputAllowed(icon)) {
            icon->setDown(false);
            actions[0]->trigger();
            return true;
        }
        if (obj == doc && MdiTitleCommands::changed(e)) {
            cancel();
            schedule();
            return false;
        }
        switch (e->type()) {
        case QEvent::ParentAboutToChange:
        case QEvent::WindowStateChange:
            if (obj == doc && row && (!hasLocalTitle() || e->type() == QEvent::ParentAboutToChange)) {
                MdiMenuOrigins::Update operation(commands.registry());
                QScopedValueRollback<bool> guard(busy, true);
                suspend();
            }
            schedule();
            break;
        case QEvent::WindowBlocked:
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            cancel();
            break;
        case QEvent::StyleChange:
            cancel();
            // QWidget::setStyle has published its new style by this event.
            // A host can repaint synchronously before queued work runs.
            if (frame && ((obj == doc && (doc->style() != frame || baseChanged())) ||
                          (obj == surface && !localStyle && sourceStyle != QApplication::style()))) {
                frame->verified = false;
                sync();
            } else {
                schedule();
            }
            break;
        case QEvent::Show:
            if (obj == doc && doc->window() != surface) {
                sync();
                break;
            }
            Q_FALLTHROUGH();
        case QEvent::ActionChanged:
        case QEvent::ActionAdded:
        case QEvent::ActionRemoved:
        case QEvent::ParentChange:
        case QEvent::EnabledChange:
        case QEvent::ContentsRectChange:
            cancel();
            schedule();
            break;
        case QEvent::WindowTitleChange:
        case QEvent::WindowIconChange:
        case QEvent::ModifiedChange:
            if (obj == doc)
                schedule();
            break;
        case QEvent::LayoutRequest:
            if (obj == doc && ((row && !owns()) || (!row && hasLocalTitle() && doc->layout() &&
                                                    !doc->layout()->menuBar() && doc->widget() && !frame)))
                schedule();
            break;
        default:
            break;
        }
        return false;
    }

  public:
    void cancelInput() {
        cancel();
    }
    explicit MdiDocument(QMdiSubWindow *target, MdiMenuOrigins *registry = nullptr) : commands(registry), doc(target) {
        if (!doc)
            return;
        watchMenu(doc->systemMenu());
        doc->installEventFilter(this);
        connect(doc, &QMdiSubWindow::windowStateChanged, this, [this] {
            cancel();
            sync();
        });
        sync();
    }
    ~MdiDocument() override {
        busy = true;
        if (doc && (frame || row))
            resetFrame();
    }
    bool attached() const {
        return owns() && frame->replaced && row->isVisible();
    }
};
} // namespace macdows
