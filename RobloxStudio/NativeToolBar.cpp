/**
 * NativeToolBar.cpp
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 *
 * Implementation of the native Qt toolbar that replaces
 * RobloxRibbonMainWindow on the RBX_STUDIO_RIBBON=native / Qt 6
 * path (Phase 70 step 6). The XML schema, element names, attribute
 * names and handler semantics mirror RobloxRibbonMainWindow.cpp so
 * RobloxStudioRibbon.xml drives both windows unchanged; where the
 * native mapping deliberately differs from the ribbon (group labels
 * instead of ribbon groups, radio state synced instead of toggled,
 * selectChangesText honoured instead of dead-coded), the site says
 * so. See NativeToolBar.h and docs/linux-native-toolbar.md.
 */

#include "NativeToolBar.h"

#include <QAbstractButton>
#include <QAction>
#include <QActionEvent>
#include <QActionGroup>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QIcon>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QRadioButton>
#include <QSet>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>

#include <memory>

namespace {

// Element and attribute names from RobloxRibbonMainWindow.cpp.
// Tag comparison is case-insensitive because the shipped XML mixes
// <TabPage>/<Group>/<MenuButton> with <addaction>/<addseparator>.
const char* kElemQuickAccessBar = "quickaccessbar";
const char* kElemSystemButton = "systembutton";
const char* kElemSystemPopup = "systempopup";
const char* kElemRibbonBar = "ribbonbar";
const char* kElemTabPage = "tabpage";
const char* kElemGroup = "group";
const char* kElemAddAction = "addaction";
const char* kElemAddRadioButton = "addradiobutton";
const char* kElemAddCheckBox = "addcheckbox";
const char* kElemAddComboBox = "addcombobox";
const char* kElemAddSeparator = "addseparator";
const char* kElemActionGroup = "actiongroup";
const char* kElemSubMenu = "submenu";
const char* kElemMenuButton = "menubutton";
const char* kElemMenuPopupButton = "menupopupbutton";
const char* kElemColorPicker = "colorpicker";
const char* kElemButtonGroup = "buttongroup";
const char* kElemSplitButton = "splitbutton";
const char* kElemRibbonGallery = "ribbongallery";
const char* kElemGalleryItem = "galleryitem";
const char* kElemComboBoxItem = "comboboxitem";
const char* kElemGroupOptionsMenu = "groupoptionsmenu";

const int kMaxRecentFiles = 6; // RobloxRibbonMainWindow::MAX_RECENT_FILES

QString attr(const QDomElement& el, const char* name)
{
    return el.attribute(QString::fromLatin1(name));
}

bool boolAttr(const QDomElement& el, const char* name)
{
    return attr(el, name) == QStringLiteral("true");
}

QString elemName(const QDomElement& el)
{
    return attr(el, "name");
}

// getText/getToolTip parity: text falls back to name, tooltip to
// text then name.
QString elemText(const QDomElement& el)
{
    const QString text = attr(el, "text");
    return text.isEmpty() ? elemName(el) : text;
}

QString elemToolTip(const QDomElement& el)
{
    const QString tip = attr(el, "tooltip");
    return tip.isEmpty() ? elemText(el) : tip;
}

Qt::ToolButtonStyle elemStyle(const QDomElement& el, Qt::ToolButtonStyle fallback)
{
    const QString style = attr(el, "style");
    if (style == QStringLiteral("icononly"))
        return Qt::ToolButtonIconOnly;
    if (style == QStringLiteral("textonly"))
        return Qt::ToolButtonTextOnly;
    if (style == QStringLiteral("textbesideicon"))
        return Qt::ToolButtonTextBesideIcon;
    if (style == QStringLiteral("textundericon"))
        return Qt::ToolButtonTextUnderIcon;
    return fallback;
}

QToolButton::ToolButtonPopupMode elemPopupStyle(const QDomElement& el)
{
    const QString style = attr(el, "popupStyle");
    if (style == QStringLiteral("delayed"))
        return QToolButton::DelayedPopup;
    if (style == QStringLiteral("menubutton"))
        return QToolButton::MenuButtonPopup;
    return QToolButton::InstantPopup;
}

} // namespace

struct NativeToolBar::Impl
{
    // Where parsed children land: a toolbar, a menu, or both plus
    // an action/button group that owns their grouping semantics.
    struct Container
    {
        QToolBar* bar = nullptr;
        QMenu* menu = nullptr;
        QActionGroup* actionGroup = nullptr;
        QButtonGroup* buttonGroup = nullptr;
        Qt::ToolButtonStyle defaultStyle = Qt::ToolButtonFollowStyle;
        int added = 0;
    };

    NativeToolBar* self = nullptr;
    QMap<QString, QToolBar*> pageBars;
    QMap<QString, QAction*> pageSelectorActions;
    QMap<QString, QAction*> proxyActions;
    QMap<QAction*, QWidget*> corollaryWidgets;
    QSet<QActionGroup*> connectedActionGroups;
    QSet<QAction*> commonSlotWired;
    QSet<QString> warnedOnce;
    QMenu* recentFilesMenu = nullptr;
    bool building = false;

    QMainWindow* window() const { return self->m_hostWindow; }
    const NativeToolBarHost& host() const { return self->m_host; }

    void warn(const QString& message)
    {
        self->m_warnings.append(message);
    }

    void warnOnce(const QString& key, const QString& message)
    {
        if (!warnedOnce.contains(key)) {
            warnedOnce.insert(key);
            warn(message);
        }
    }

    void handleNamed(const QString& objectName, bool checked)
    {
        if (host().handleNamedAction) {
            host().handleNamedAction(objectName, checked);
        } else {
            warnOnce(QStringLiteral("handleNamedAction"),
                     QStringLiteral("no handleNamedAction host hook: named actions "
                                    "(iscommonslot, groups, menus, checkboxes) toggle "
                                    "but do not execute"));
        }
    }

    void setStoreValue(const QString& storeId, const QString& key, const QVariant& value)
    {
        if (host().setNameValue) {
            host().setNameValue(storeId, key, value);
        } else {
            warnOnce(QStringLiteral("setNameValue"),
                     QStringLiteral("no setNameValue host hook: name/value store "
                                    "writes are dropped"));
        }
    }

    void clearStore(const QString& storeId)
    {
        if (host().clearNameValue) {
            host().clearNameValue(storeId);
        } else {
            warnOnce(QStringLiteral("clearNameValue"),
                     QStringLiteral("no clearNameValue host hook: name/value store "
                                    "clears are dropped"));
        }
    }

    // populateNameValueStore parity: clear, then objectName plus
    // every dynamic property; an object with no dynamic properties
    // leaves the store cleared.
    void populateStore(const QString& storeId, const QObject* object)
    {
        clearStore(storeId);
        if (!object || object->dynamicPropertyNames().isEmpty())
            return;
        setStoreValue(storeId, QStringLiteral("objectName"), object->objectName());
        for (const QByteArray& prop : object->dynamicPropertyNames()) {
            if (!prop.isEmpty())
                setStoreValue(storeId, QString::fromLatin1(prop),
                              object->property(prop.constData()));
        }
    }

    QIcon elemIcon(const QDomElement& el)
    {
        const QString path = attr(el, "icon");
        if (path.isEmpty())
            return QIcon();
        QPixmap pixmap(path);
        if (pixmap.isNull()) {
            warnOnce(QStringLiteral("icon:") + path,
                     QStringLiteral("icon not found for '%1': %2")
                         .arg(elemName(el), path));
            return QIcon();
        }
        int width = attr(el, "width").toInt();
        int height = attr(el, "height").toInt();
        if (width <= 0)
            width = 16;
        if (height <= 0)
            height = 16;
        return QIcon(pixmap.scaled(QSize(width, height)));
    }

    QAction* findExistingAction(const QString& objectName) const
    {
        if (objectName.isEmpty())
            return nullptr;
        if (host().findAction)
            return host().findAction(objectName);
        return window()->findChild<QAction*>(objectName);
    }

    // getAction parity: reuse the host action of that name, else
    // create (plugin actions through the host factory), name it,
    // and add it to the main window so shortcuts and customization
    // see it. XML text/icon/tooltip/checkable/instancename are
    // applied either way, as the ribbon applied them.
    QAction* getOrCreateAction(const QDomElement& el, bool* created = nullptr)
    {
        const QString objectName = elemName(el);
        if (objectName.isEmpty())
            return nullptr;
        QAction* action = findExistingAction(objectName);
        const bool isNew = !action;
        if (isNew) {
            if (attr(el, "type") == QStringLiteral("plugin")) {
                if (host().createPluginAction) {
                    action = host().createPluginAction(elemText(el), window());
                }
                if (!action) {
                    warnOnce(QStringLiteral("createPluginAction"),
                             QStringLiteral("no createPluginAction host hook: "
                                            "type=\"plugin\" actions are plain "
                                            "QActions without plugin activation"));
                    action = new QAction(elemText(el), window());
                }
            } else {
                action = new QAction(elemText(el), window());
            }
            action->setObjectName(objectName);
            action->setEnabled(true);
            action->setVisible(true);
            window()->addAction(action);
            self->m_createdActions.append(action);
            if (boolAttr(el, "isProxy")) {
                // Bound to the real source action when a plugin
                // registers it (see NativeToolBar::eventFilter).
                action->setProperty("disableForQuickAccess", true);
                proxyActions.insert(objectName, action);
            }
        }
        if (created)
            *created = isNew;
        if (!attr(el, "text").isEmpty())
            action->setText(attr(el, "text"));
        if (!attr(el, "icon").isEmpty()) {
            action->setProperty("iconPath", attr(el, "icon"));
            const QIcon icon = elemIcon(el);
            if (!icon.isNull())
                action->setIcon(icon);
        }
        if (!attr(el, "tooltip").isEmpty())
            action->setToolTip(attr(el, "tooltip"));
        if (!attr(el, "instancename").isEmpty())
            action->setData(attr(el, "instancename"));
        if (!attr(el, "ischeckable").isEmpty())
            action->setCheckable(boolAttr(el, "ischeckable"));
        return action;
    }

    // Dynamic properties the ribbon stamped on every created
    // element for UpdateUIManager and the name/value store.
    void applyDynamicProperties(QObject* object, const QDomElement& el)
    {
        if (!object)
            return;
        if (!attr(el, "value").isEmpty())
            object->setProperty("user_value", attr(el, "value"));
        if (!attr(el, "visible").isEmpty())
            object->setProperty("visible", boolAttr(el, "visible"));
        if (!attr(el, "enabled").isEmpty())
            object->setProperty("enabled", boolAttr(el, "enabled"));
        if (!attr(el, "requiresauthentication").isEmpty())
            object->setProperty("requiresauthentication",
                                boolAttr(el, "requiresauthentication"));
    }

    bool shouldSkip(const QDomElement& el)
    {
        const QString tag = el.tagName().toLower();
        if (boolAttr(el, "iswinonly") || boolAttr(el, "ismaconly")) {
            warn(QStringLiteral("skipped %1 '%2': platform-only element on Linux")
                     .arg(tag, elemName(el)));
            return true;
        }
        QString flag = attr(el, "fflag");
        if (!flag.isEmpty()) {
            bool negate = flag.startsWith(QLatin1Char('!'));
            if (negate)
                flag = flag.mid(1);
            if (!host().fflagEnabled) {
                warn(QStringLiteral("skipped %1 '%2': fflag '%3' with no "
                                    "fflagEnabled host hook")
                         .arg(tag, elemName(el), flag));
                return true;
            }
            bool keep = host().fflagEnabled(flag);
            if (negate)
                keep = !keep;
            if (!keep)
                return true; // flag off is a normal configuration
        }
        return false;
    }

    void addActionToContainer(QAction* action, Container& container,
                              const QDomElement& el)
    {
        if (container.actionGroup)
            container.actionGroup->addAction(action);
        if (container.bar) {
            container.bar->addAction(action);
            if (QToolButton* button =
                    qobject_cast<QToolButton*>(container.bar->widgetForAction(action))) {
                button->setToolButtonStyle(
                    elemStyle(el, container.defaultStyle));
                if (action->menu())
                    button->setPopupMode(QToolButton::InstantPopup);
            }
        } else if (container.menu) {
            container.menu->addAction(action);
        }
        ++container.added;
    }

    QAction* addWidgetToContainer(QWidget* widget, Container& container)
    {
        QAction* widgetAction = nullptr;
        if (container.bar)
            widgetAction = container.bar->addWidget(widget);
        ++container.added;
        return widgetAction;
    }

    void wireMenuAboutToShow(QMenu* menu)
    {
        if (!host().menuAboutToShow)
            return;
        QObject::connect(menu, &QMenu::aboutToShow, self,
                         [this, menu]() { host().menuAboutToShow(menu); });
    }

    // handleMenuActionTrigger parity.
    void wireMenuTrigger(QMenu* menu)
    {
        QObject::connect(menu, &QMenu::triggered, self,
                         [this, menu](QAction* action) {
                             if (menu->property("useActionName").toBool()) {
                                 handleNamed(action->objectName(),
                                             action->isChecked());
                             } else {
                                 populateStore(menu->objectName(), action);
                                 handleNamed(menu->objectName(),
                                             action->isChecked());
                             }
                         });
    }

    void parseChildren(const QDomElement& parent, Container& container)
    {
        for (QDomElement el = parent.firstChildElement(); !el.isNull();
             el = el.nextSiblingElement()) {
            if (shouldSkip(el))
                continue;
            QObject* created = parseElement(el, container);
            applyDynamicProperties(created, el);
        }
    }

    QObject* parseElement(const QDomElement& el, Container& container);
    QObject* parseTabPage(const QDomElement& el);
    QObject* parseGroup(const QDomElement& el, Container& container);
    QObject* parseAddAction(const QDomElement& el, Container& container);
    QObject* parseCheckBox(const QDomElement& el, Container& container,
                           bool actionMode);
    QObject* parseRadioButton(const QDomElement& el, Container& container);
    QObject* parseComboBox(const QDomElement& el, Container& container);
    QObject* parseActionGroup(const QDomElement& el, Container& container);
    QObject* parseButtonGroup(const QDomElement& el, Container& container);
    QObject* parseMenuButton(const QDomElement& el, Container& container);
    QObject* parseMenuPopupButton(const QDomElement& el, Container& container);
    QObject* parseSplitButton(const QDomElement& el, Container& container);
    QObject* parseColorPicker(const QDomElement& el, Container& container);
    QObject* parseRibbonGallery(const QDomElement& el, Container& container);
    QObject* parseGroupOptionsMenu(const QDomElement& el, Container& container);
    QObject* parseSubMenu(const QDomElement& el, Container& container);
    void parseSystemButton(const QDomElement& el);
    void parseQuickAccessBar(const QDomElement& el);
    void parseRibbonBar(const QDomElement& el);
};

QObject* NativeToolBar::Impl::parseElement(const QDomElement& el, Container& container)
{
    const QString tag = el.tagName().toLower();
    if (tag == QString::fromLatin1(kElemTabPage))
        return parseTabPage(el);
    if (tag == QString::fromLatin1(kElemGroup))
        return parseGroup(el, container);
    if (tag == QString::fromLatin1(kElemAddAction))
        return parseAddAction(el, container);
    if (tag == QString::fromLatin1(kElemAddCheckBox))
        return parseCheckBox(el, container, false);
    if (tag == QString::fromLatin1(kElemAddRadioButton))
        return parseRadioButton(el, container);
    if (tag == QString::fromLatin1(kElemAddComboBox))
        return parseComboBox(el, container);
    if (tag == QString::fromLatin1(kElemAddSeparator)) {
        // visible="false" separators were layout spacers in the
        // ribbon groups; a native toolbar needs no spacer action.
        if (attr(el, "visible") == QStringLiteral("false"))
            return nullptr;
        QAction* separator = nullptr;
        if (container.bar)
            separator = container.bar->addSeparator();
        else if (container.menu)
            separator = container.menu->addSeparator();
        if (separator)
            ++container.added;
        return separator;
    }
    if (tag == QString::fromLatin1(kElemActionGroup))
        return parseActionGroup(el, container);
    if (tag == QString::fromLatin1(kElemButtonGroup))
        return parseButtonGroup(el, container);
    if (tag == QString::fromLatin1(kElemMenuButton))
        return parseMenuButton(el, container);
    if (tag == QString::fromLatin1(kElemMenuPopupButton))
        return parseMenuPopupButton(el, container);
    if (tag == QString::fromLatin1(kElemSplitButton))
        return parseSplitButton(el, container);
    if (tag == QString::fromLatin1(kElemColorPicker))
        return parseColorPicker(el, container);
    if (tag == QString::fromLatin1(kElemRibbonGallery))
        return parseRibbonGallery(el, container);
    if (tag == QString::fromLatin1(kElemGroupOptionsMenu))
        return parseGroupOptionsMenu(el, container);
    if (tag == QString::fromLatin1(kElemSubMenu))
        return parseSubMenu(el, container);
    warn(QStringLiteral("unsupported element <%1 name=\"%2\"> skipped")
             .arg(tag, elemName(el)));
    return nullptr;
}

QObject* NativeToolBar::Impl::parseTabPage(const QDomElement& el)
{
    const QString objectName = elemName(el);
    if (objectName.isEmpty()) {
        warn(QStringLiteral("tabpage without a name skipped"));
        return nullptr;
    }
    if (!attr(el, "contexttitle").isEmpty()) {
        warn(QStringLiteral("tabpage '%1': context tab title/color ('%2') has no "
                            "native toolbar equivalent; page is shown/hidden "
                            "through setPageVisible instead")
                 .arg(objectName, attr(el, "contexttitle")));
    }
    QToolBar* bar = new QToolBar(elemText(el), window());
    bar->setObjectName(objectName);
    bar->setIconSize(QSize(32, 32));
    bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    window()->addToolBar(Qt::TopToolBarArea, bar);
    self->m_pageToolBars.append(bar);
    pageBars.insert(objectName, bar);

    Container container;
    container.bar = bar;
    container.defaultStyle = Qt::ToolButtonTextUnderIcon;
    parseChildren(el, container);

    // Page selector: one exclusive checkable action per page, so
    // the page row stays a single toolbar row (familiarity: the
    // ribbon tab strip, as native toolbar buttons).
    QAction* selector = new QAction(elemText(el), self);
    selector->setObjectName(objectName + QStringLiteral("PageSelectorAction"));
    selector->setCheckable(true);
    selector->setToolTip(elemToolTip(el));
    if (attr(el, "visible") == QStringLiteral("false"))
        selector->setVisible(false);
    self->m_selectorToolBar->addAction(selector);
    pageSelectorActions.insert(objectName, selector);
    QObject::connect(selector, &QAction::triggered, self,
                     [this, objectName]() { self->setCurrentPage(objectName); });

    if (container.added == 0) {
        // Every group was flag-gated away: keep the page reachable
        // in name only would be a dead tab, so hide both.
        selector->setVisible(false);
        bar->setVisible(false);
        warn(QStringLiteral("tabpage '%1' has no visible elements; page hidden")
                 .arg(objectName));
    }
    return bar;
}

QObject* NativeToolBar::Impl::parseGroup(const QDomElement& el, Container& container)
{
    if (!container.bar) {
        warn(QStringLiteral("group '%1' outside a tabpage skipped")
                 .arg(elemName(el)));
        return nullptr;
    }
    // Grouping stays legible without ribbon chrome: separator plus
    // a plain label naming the group, actions after it. The label
    // is removed again if every child is gated away, so an empty
    // group never leaves an orphan heading.
    QAction* separator = nullptr;
    if (!container.bar->actions().isEmpty())
        separator = container.bar->addSeparator();
    QLabel* label = new QLabel(elemText(el), container.bar);
    label->setObjectName(elemName(el) + QStringLiteral("GroupLabel"));
    label->setAccessibleName(elemText(el));
    QAction* labelAction = container.bar->addWidget(label);

    const int addedBefore = container.added;
    Container groupContainer = container;
    parseChildren(el, groupContainer);
    container.added = groupContainer.added;
    if (groupContainer.added == addedBefore) {
        container.bar->removeAction(labelAction);
        if (separator)
            container.bar->removeAction(separator);
        delete label;
        return nullptr;
    }
    if (boolAttr(el, "options") &&
        el.firstChildElement(QString::fromLatin1(kElemGroupOptionsMenu)).isNull()) {
        warn(QStringLiteral("group '%1' declares options=\"true\" but has no "
                            "groupoptionsmenu element")
                 .arg(elemName(el)));
    }
    return label;
}

QObject* NativeToolBar::Impl::parseAddAction(const QDomElement& el, Container& container)
{
    const QString type = attr(el, "type");
    if (type == QStringLiteral("checkbox"))
        return parseCheckBox(el, container, true);
    if (type == QStringLiteral("radio"))
        return parseRadioButton(el, container);
    if (!type.isEmpty() && type != QStringLiteral("plugin")) {
        warn(QStringLiteral("addaction '%1' has unknown type '%2'; skipped")
                 .arg(elemName(el), type));
        return nullptr;
    }
    QAction* action = getOrCreateAction(el);
    if (!action) {
        warn(QStringLiteral("addaction without a name skipped"));
        return nullptr;
    }
    addActionToContainer(action, container, el);
    // iscommonslot wiring, once per action even when the XML lists
    // it on several pages (the ribbon connected per occurrence and
    // relied on the doc to absorb repeats; a native QAction in
    // three toolbars is still one action, so one connection).
    if (boolAttr(el, "iscommonslot") &&
        !host().separateActionByActivationMethod &&
        !commonSlotWired.contains(action)) {
        commonSlotWired.insert(action);
        const QString objectName = action->objectName();
        QObject::connect(action, &QAction::triggered, self,
                         [this, objectName](bool checked) {
                             handleNamed(objectName, checked);
                         });
    }
    return action;
}

QObject* NativeToolBar::Impl::parseCheckBox(const QDomElement& el,
                                            Container& container, bool actionMode)
{
    const QString objectName = elemName(el);
    if (objectName.isEmpty()) {
        warn(QStringLiteral("checkbox without a name skipped"));
        return nullptr;
    }
    if (!container.bar) {
        // In a menu the native equivalent is a checkable action.
        QAction* action = getOrCreateAction(el);
        if (!action)
            return nullptr;
        action->setCheckable(true);
        action->setChecked(boolAttr(el, "checked"));
        addActionToContainer(action, container, el);
        return action;
    }
    QCheckBox* checkBox = new QCheckBox(elemText(el), container.bar);
    checkBox->setObjectName(objectName);
    checkBox->setToolTip(elemToolTip(el));
    checkBox->setChecked(boolAttr(el, "checked"));
    addWidgetToContainer(checkBox, container);
    if (container.buttonGroup)
        container.buttonGroup->addButton(checkBox);

    // addWidgetToRibbonGroup parity: clicking mirrors into the
    // existing action of the same name when there is one, and the
    // widget follows that action's state.
    QAction* action = findExistingAction(objectName);
    if (action) {
        corollaryWidgets.insert(action, checkBox);
        checkBox->setEnabled(action->isEnabled());
        if (action->isCheckable())
            checkBox->setChecked(action->isChecked());
        QObject::connect(action, &QAction::changed, checkBox, [action, checkBox]() {
            checkBox->setEnabled(action->isEnabled());
            if (action->isCheckable())
                checkBox->setChecked(action->isChecked());
        });
    }
    QObject::connect(checkBox, &QCheckBox::clicked, self,
                     [this, checkBox, action, actionMode, objectName](bool) {
                         if (action)
                             action->trigger();
                         if (!actionMode) {
                             // handleCheckBoxClicked parity.
                             setStoreValue(objectName, QStringLiteral("enabled"),
                                           checkBox->isEnabled());
                             setStoreValue(objectName, QStringLiteral("checked"),
                                           checkBox->isChecked());
                             handleNamed(objectName, false);
                         }
                     });
    return checkBox;
}

QObject* NativeToolBar::Impl::parseRadioButton(const QDomElement& el,
                                               Container& container)
{
    const QString objectName = elemName(el);
    if (objectName.isEmpty()) {
        warn(QStringLiteral("radio button without a name skipped"));
        return nullptr;
    }
    QAction* action = getOrCreateAction(el);
    if (!container.bar) {
        if (!action)
            return nullptr;
        action->setCheckable(true);
        addActionToContainer(action, container, el);
        return action;
    }
    QRadioButton* radio = new QRadioButton(elemText(el), container.bar);
    radio->setObjectName(objectName);
    radio->setToolTip(elemToolTip(el));
    radio->setChecked(boolAttr(el, "checked"));
    addWidgetToContainer(radio, container);
    if (container.buttonGroup)
        container.buttonGroup->addButton(radio);
    if (action) {
        corollaryWidgets.insert(action, radio);
        radio->setEnabled(action->isEnabled());
        if (action->isCheckable())
            radio->setChecked(action->isChecked());
        // Deliberate deviation: the ribbon toggled the radio on
        // every action trigger, which unchecked the button the
        // user had just clicked. Native syncs to the action state.
        QObject::connect(action, &QAction::changed, radio, [action, radio]() {
            radio->setEnabled(action->isEnabled());
            if (action->isCheckable())
                radio->setChecked(action->isChecked());
        });
        QObject::connect(radio, &QRadioButton::clicked, self,
                         [action]() { action->trigger(); });
    }
    return radio;
}

QObject* NativeToolBar::Impl::parseComboBox(const QDomElement& el,
                                            Container& container)
{
    const QString objectName = elemName(el);
    if (objectName.isEmpty()) {
        warn(QStringLiteral("combobox without a name skipped"));
        return nullptr;
    }
    struct Item { QString text; QString value; bool isDefault; };
    QList<Item> items;
    for (QDomElement child = el.firstChildElement(); !child.isNull();
         child = child.nextSiblingElement()) {
        if (child.tagName().toLower() != QString::fromLatin1(kElemComboBoxItem))
            continue;
        items.append({elemText(child), attr(child, "value"),
                      boolAttr(child, "defaultvalue")});
    }
    if (!container.bar) {
        QMenu* menu = new QMenu(elemText(el), window());
        menu->setObjectName(objectName);
        QActionGroup* group = new QActionGroup(menu);
        for (const Item& item : items) {
            QAction* action = menu->addAction(item.text);
            action->setCheckable(true);
            action->setChecked(item.isDefault);
            action->setData(item.value);
            group->addAction(action);
        }
        QObject::connect(group, &QActionGroup::triggered, self,
                         [this, objectName, menu](QAction* action) {
                             const int index = menu->actions().indexOf(action);
                             setStoreValue(objectName, QStringLiteral("index"), index);
                             setStoreValue(objectName, QStringLiteral("user_value"),
                                           action->data());
                         });
        if (container.menu)
            container.menu->addMenu(menu);
        ++container.added;
        return menu;
    }
    QComboBox* combo = new QComboBox(container.bar);
    combo->setObjectName(objectName);
    combo->setToolTip(elemToolTip(el));
    combo->setAccessibleName(elemText(el));
    for (const Item& item : items) {
        combo->addItem(item.text, item.value);
        if (item.isDefault)
            combo->setCurrentIndex(combo->count() - 1);
    }
    addWidgetToContainer(combo, container);
    // handleComboBoxActivated parity: store keys only, no named
    // dispatch (the doc reads the store when it needs the value).
    QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), self,
                     [this, combo, objectName](int index) {
                         if (index < 0) {
                             clearStore(objectName);
                         } else {
                             setStoreValue(objectName, QStringLiteral("index"), index);
                             setStoreValue(objectName, QStringLiteral("user_value"),
                                           combo->itemData(index));
                         }
                     });
    return combo;
}

QObject* NativeToolBar::Impl::parseActionGroup(const QDomElement& el,
                                               Container& container)
{
    const QString objectName = elemName(el);
    if (objectName.isEmpty()) {
        warn(QStringLiteral("actiongroup without a name skipped"));
        return nullptr;
    }
    // Reused by name, as the ribbon reused it: the shipped XML
    // lists insertBasicObject in four places and expects one group.
    QActionGroup* group = window()->findChild<QActionGroup*>(objectName);
    if (!group) {
        group = new QActionGroup(window());
        group->setObjectName(objectName);
        // Preserved quirk: type="singleselect" makes the group
        // non-exclusive and the handler unchecks the others by
        // hand, so a checked action can be unchecked by clicking
        // it again. Flipping this would change tool behaviour.
        const bool singleSelect = attr(el, "type") == QStringLiteral("singleselect");
        group->setExclusive(!singleSelect);
        group->setProperty("singleselect", singleSelect);
    }
    if (!connectedActionGroups.contains(group)) {
        connectedActionGroups.insert(group);
        QObject::connect(group, &QActionGroup::triggered, self,
                         [this, group](QAction* action) {
                             // handleActionGroupSelected parity.
                             if (group->property("singleselect").toBool()) {
                                 for (QAction* other : group->actions()) {
                                     if (other != action)
                                         other->setChecked(false);
                                 }
                             }
                             if (!action->isCheckable() || action->isChecked())
                                 populateStore(group->objectName(), action);
                             else
                                 clearStore(group->objectName());
                             handleNamed(group->objectName(),
                                         action->isChecked());
                         });
    }
    const QList<QAction*> actionsBefore = group->actions();
    const QSet<QAction*> before(actionsBefore.begin(), actionsBefore.end());
    Container groupContainer = container;
    groupContainer.actionGroup = group;
    groupContainer.defaultStyle = elemStyle(el, container.defaultStyle);
    parseChildren(el, groupContainer);
    container.added = groupContainer.added;
    const bool checkable = boolAttr(el, "ischeckable");
    for (QAction* action : group->actions()) {
        if (!before.contains(action))
            action->setCheckable(checkable);
    }
    return group;
}

QObject* NativeToolBar::Impl::parseButtonGroup(const QDomElement& el,
                                               Container& container)
{
    const QString objectName = elemName(el);
    if (objectName.isEmpty() || !container.bar) {
        warn(QStringLiteral("buttongroup '%1' needs a name and a toolbar parent; "
                            "skipped").arg(objectName));
        return nullptr;
    }
    QButtonGroup* group = new QButtonGroup(window());
    group->setObjectName(objectName);
    Container groupContainer = container;
    groupContainer.buttonGroup = group;
    parseChildren(el, groupContainer);
    container.added = groupContainer.added;
    for (QAbstractButton* button : group->buttons()) {
        if (button->isChecked())
            populateStore(objectName, button);
    }
    QObject::connect(group, &QButtonGroup::buttonClicked, self,
                     [this, group](QAbstractButton* button) {
                         // handleButtonGroupSelected parity.
                         populateStore(group->objectName(), button);
                         handleNamed(group->objectName(), button->isChecked());
                     });
    return group;
}

QObject* NativeToolBar::Impl::parseMenuButton(const QDomElement& el,
                                              Container& container)
{
    const QString objectName = elemName(el);
    QMenu* menu = new QMenu(elemText(el), window());
    menu->setObjectName(objectName);
    menu->menuAction()->setObjectName(objectName);
    menu->menuAction()->setText(elemText(el));
    menu->menuAction()->setToolTip(elemToolTip(el));
    const QIcon icon = elemIcon(el);
    if (!icon.isNull())
        menu->menuAction()->setIcon(icon);
    if (!attr(el, "ischeckable").isEmpty())
        menu->menuAction()->setCheckable(boolAttr(el, "ischeckable"));
    wireMenuAboutToShow(menu);
    if (host().populateMenu)
        host().populateMenu(menu, objectName);
    else if (objectName == QStringLiteral("emulateDeviceAction"))
        warn(QStringLiteral("menubutton 'emulateDeviceAction' has no "
                            "populateMenu host hook: device emulation entries "
                            "are missing"));
    Container menuContainer;
    menuContainer.menu = menu;
    parseChildren(el, menuContainer);
    if (attr(el, "iconvisibleinmenu") == QStringLiteral("false")) {
        for (QAction* action : menu->actions())
            action->setIconVisibleInMenu(false);
    }
    if (boolAttr(el, "handleMenuTrigger"))
        wireMenuTrigger(menu);
    if (container.menu) {
        container.menu->addMenu(menu);
        ++container.added;
    } else {
        addActionToContainer(menu->menuAction(), container, el);
    }
    return menu;
}

QObject* NativeToolBar::Impl::parseSubMenu(const QDomElement& el, Container& container)
{
    QMenu* menu = new QMenu(attr(el, "name"), window());
    menu->setObjectName(attr(el, "name"));
    wireMenuAboutToShow(menu);
    Container menuContainer;
    menuContainer.menu = menu;
    parseChildren(el, menuContainer);
    if (container.menu) {
        container.menu->addMenu(menu);
        ++container.added;
    } else if (container.bar) {
        menu->menuAction()->setText(attr(el, "name"));
        addActionToContainer(menu->menuAction(), container, el);
    }
    return menu;
}

QObject* NativeToolBar::Impl::parseMenuPopupButton(const QDomElement& el,
                                                   Container& container)
{
    const QString objectName = elemName(el);
    if (!container.bar) {
        warn(QStringLiteral("menupopupbutton '%1' outside a toolbar skipped")
                 .arg(objectName));
        return nullptr;
    }
    // ToolButtonProxyMenu parity, as a native split button: the
    // button face runs the bound action, the arrow opens the menu,
    // choosing from the menu rebinds (when handleMenuTrigger).
    struct State {
        QToolButton* button = nullptr;
        QMenu* menu = nullptr;
        QAction* bound = nullptr;
        QString name;
        QString settingName;
        bool selectChangesText = false;
    };
    auto state = std::make_shared<State>();
    state->name = objectName;
    // Deliberate deviation: the ribbon tested
    // menu->selectChangesText (always false) before reading the
    // attribute, so selectChangesText="true" never took effect.
    // The native button honours the attribute as written.
    state->selectChangesText = boolAttr(el, "selectChangesText");
    if (boolAttr(el, "setting"))
        state->settingName = objectName + QStringLiteral("_RibbonSetting");

    QMenu* menu = new QMenu(elemText(el), window());
    menu->setObjectName(objectName);
    wireMenuAboutToShow(menu);
    state->menu = menu;
    Container menuContainer;
    menuContainer.menu = menu;
    parseChildren(el, menuContainer);

    QToolButton* button = new QToolButton(container.bar);
    button->setObjectName(objectName);
    button->setText(elemText(el));
    button->setToolTip(elemToolTip(el));
    const QIcon icon = elemIcon(el);
    if (!icon.isNull())
        button->setIcon(icon);
    button->setToolButtonStyle(elemStyle(el, container.defaultStyle));
    button->setPopupMode(elemPopupStyle(el));
    button->setMenu(menu);
    if (!attr(el, "ischeckable").isEmpty())
        button->setCheckable(boolAttr(el, "ischeckable"));
    state->button = button;
    addWidgetToContainer(button, container);

    QString value = attr(el, "value");
    if (!state->settingName.isEmpty() && host().loadSetting)
        value = host().loadSetting(state->settingName, value);
    button->setProperty("selectedItem", value);
    for (QAction* action : menu->actions()) {
        if (action->objectName() == value)
            state->bound = action;
    }
    if (!value.isEmpty() && !state->bound) {
        warn(QStringLiteral("menupopupbutton '%1': bound action '%2' is not in "
                            "its menu; button face does nothing until a menu "
                            "item is chosen").arg(objectName, value));
    }

    if (boolAttr(el, "handleMenuTrigger")) {
        QObject::connect(menu, &QMenu::triggered, self,
                         [this, state](QAction* action) {
                             // handleActionSelected parity.
                             state->bound = action;
                             if (!state->settingName.isEmpty() &&
                                 host().saveSetting)
                                 host().saveSetting(state->settingName,
                                                    action->objectName());
                             const QString iconPath =
                                 action->property("iconPath").toString();
                             if (!iconPath.isEmpty() &&
                                 !state->button->icon().isNull()) {
                                 QPixmap pixmap(iconPath);
                                 if (!pixmap.isNull()) {
                                     const QSize size = state->button->icon()
                                                            .availableSizes()
                                                            .value(0, QSize(32, 32));
                                     state->button->setIcon(
                                         QIcon(pixmap.scaled(size)));
                                 }
                             }
                             if (state->selectChangesText)
                                 state->button->setText(action->text());
                             populateStore(state->name, action);
                             handleNamed(state->name, action->isChecked());
                         });
    }
    QObject::connect(button, &QToolButton::clicked, self, [this, state]() {
        // handleToolButtonClicked/handleItemSelected first, then
        // the bound action, matching the ribbon's connection order.
        const QString selected =
            state->button->property("selectedItem").toString();
        setStoreValue(state->name, QStringLiteral("user_value"), selected);
        handleNamed(state->name, false);
        if (state->bound)
            state->bound->trigger();
    });
    return button;
}

QObject* NativeToolBar::Impl::parseSplitButton(const QDomElement& el,
                                               Container& container)
{
    const QString objectName = elemName(el);
    QAction* action = new QAction(elemText(el), window());
    action->setObjectName(objectName);
    action->setToolTip(elemToolTip(el));
    const QIcon icon = elemIcon(el);
    if (!icon.isNull())
        action->setIcon(icon);
    window()->addAction(action);
    self->m_createdActions.append(action);

    QMenu* menu = new QMenu(elemText(el), window());
    menu->setObjectName(objectName);
    wireMenuAboutToShow(menu);
    Container menuContainer;
    menuContainer.menu = menu;
    parseChildren(el, menuContainer);
    action->setMenu(menu);
    addActionToContainer(action, container, el);
    if (container.bar) {
        if (QToolButton* button =
                qobject_cast<QToolButton*>(container.bar->widgetForAction(action)))
            button->setPopupMode(QToolButton::MenuButtonPopup);
    }
    if (!host().separateActionByActivationMethod) {
        QObject::connect(action, &QAction::triggered, self,
                         [this, objectName](bool checked) {
                             handleNamed(objectName, checked);
                         });
    }
    return action;
}

QObject* NativeToolBar::Impl::parseColorPicker(const QDomElement& el,
                                               Container& container)
{
    const QString objectName = elemName(el);
    if (!container.bar) {
        warn(QStringLiteral("colorpicker '%1' outside a toolbar skipped")
                 .arg(objectName));
        return nullptr;
    }
    QToolButton* button = new QToolButton(container.bar);
    button->setObjectName(objectName);
    button->setText(elemText(el));
    button->setToolTip(elemToolTip(el));
    const QIcon icon = elemIcon(el);
    if (!icon.isNull())
        button->setIcon(icon);
    button->setToolButtonStyle(elemStyle(el, container.defaultStyle));
    if (!attr(el, "ischeckable").isEmpty())
        button->setCheckable(boolAttr(el, "ischeckable"));
    addWidgetToContainer(button, container);
    if (QAction* action = findExistingAction(objectName))
        corollaryWidgets.insert(action, button);

    if (!host().pickColor) {
        // No fake picker: ColorPickerFrame and its BrickColor table
        // stay host-side, so without the hook this is disabled and
        // named, not a QColorDialog with invented values.
        button->setEnabled(false);
        button->setToolTip(elemToolTip(el) +
                           QStringLiteral(" (color picker not wired in the "
                                          "native toolbar)"));
        warn(QStringLiteral("colorpicker '%1' disabled: no pickColor host hook")
                 .arg(objectName));
        return button;
    }
    QObject::connect(button, &QToolButton::clicked, self,
                     [this, button, objectName]() {
                         // handleColorPickMenu parity.
                         int selectedColor = -1;
                         int selectedIndex =
                             button->property("selectedIndex").toInt();
                         if (!host().pickColor(objectName, &selectedColor,
                                               &selectedIndex) ||
                             selectedColor == -1)
                             return;
                         setStoreValue(objectName, QStringLiteral("user_value"),
                                       selectedColor);
                         button->setProperty("selectedItem", selectedColor);
                         button->setProperty("selectedIndex", selectedIndex);
                         handleNamed(objectName, false);
                     });
    return button;
}

QObject* NativeToolBar::Impl::parseRibbonGallery(const QDomElement& el,
                                                 Container& container)
{
    const QString objectName = elemName(el);
    if (!container.bar) {
        warn(QStringLiteral("ribbongallery '%1' outside a toolbar skipped")
                 .arg(objectName));
        return nullptr;
    }
    QToolButton* button = new QToolButton(container.bar);
    button->setObjectName(objectName);
    button->setText(elemText(el));
    button->setToolTip(elemToolTip(el));
    const QIcon icon = elemIcon(el);
    if (!icon.isNull())
        button->setIcon(icon);
    button->setToolButtonStyle(elemStyle(el, container.defaultStyle));
    button->setPopupMode(QToolButton::InstantPopup);
    addWidgetToContainer(button, container);

    if (attr(el, "type") == QStringLiteral("color")) {
        button->setEnabled(false);
        warn(QStringLiteral("ribbongallery '%1' type=\"color\" disabled: the "
                            "standard color table (GalleryItemColor) is "
                            "host-side and not wired").arg(objectName));
        return button;
    }
    // Gallery items as a menu: same caption/icon/user_value, same
    // store key and named dispatch on selection, first item
    // checked as the ribbon's setCheckedIndex(0).
    QMenu* menu = new QMenu(elemText(el), window());
    menu->setObjectName(objectName);
    wireMenuAboutToShow(menu);
    QActionGroup* group = new QActionGroup(menu);
    group->setExclusive(true);
    for (QDomElement child = el.firstChildElement(); !child.isNull();
         child = child.nextSiblingElement()) {
        if (shouldSkip(child))
            continue;
        if (child.tagName().toLower() != QString::fromLatin1(kElemGalleryItem)) {
            warn(QStringLiteral("ribbongallery '%1': unsupported child <%2> "
                                "skipped").arg(objectName, child.tagName().toLower()));
            continue;
        }
        QAction* action = menu->addAction(elemText(child));
        action->setObjectName(elemName(child));
        action->setToolTip(elemToolTip(child));
        const QIcon itemIcon = elemIcon(child);
        if (!itemIcon.isNull())
            action->setIcon(itemIcon);
        action->setData(attr(child, "value"));
        action->setCheckable(true);
        group->addAction(action);
        applyDynamicProperties(action, child);
    }
    if (!menu->actions().isEmpty())
        menu->actions().first()->setChecked(true);
    button->setMenu(menu);
    QObject::connect(menu, &QMenu::triggered, self,
                     [this, objectName](QAction* action) {
                         // handleBasicObjectsGalleryItemClicked parity.
                         setStoreValue(objectName, QStringLiteral("user_value"),
                                       action->data());
                         handleNamed(objectName, false);
                     });
    return button;
}

QObject* NativeToolBar::Impl::parseGroupOptionsMenu(const QDomElement& el,
                                                    Container& container)
{
    if (!container.bar) {
        warn(QStringLiteral("groupoptionsmenu outside a toolbar skipped"));
        return nullptr;
    }
    QMenu* menu = new QMenu(window());
    menu->setObjectName(elemName(el));
    menu->setProperty("useActionName", true);
    wireMenuAboutToShow(menu);
    Container menuContainer;
    menuContainer.menu = menu;
    parseChildren(el, menuContainer);

    QToolButton* button = new QToolButton(container.bar);
    button->setObjectName(elemName(el));
    button->setText(QStringLiteral("Options"));
    button->setToolTip(elemToolTip(el));
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setPopupMode(QToolButton::InstantPopup);
    button->setMenu(menu);
    addWidgetToContainer(button, container);
    if (boolAttr(el, "handleMenuTrigger"))
        wireMenuTrigger(menu);
    return button;
}

void NativeToolBar::Impl::parseSystemButton(const QDomElement& el)
{
    // The ribbon system button becomes a plain menu in the menu
    // bar: same popup children, then Recent Files, then Exit.
    QMenu* menu = window()->menuBar()->addMenu(elemText(el));
    menu->setObjectName(elemName(el));
    menu->menuAction()->setToolTip(elemToolTip(el));
    const QIcon icon = elemIcon(el);
    if (!icon.isNull())
        menu->menuAction()->setIcon(icon);
    self->m_systemMenu = menu;
    wireMenuAboutToShow(menu);

    for (QDomElement child = el.firstChildElement(); !child.isNull();
         child = child.nextSiblingElement()) {
        if (child.tagName().toLower() != QString::fromLatin1(kElemSystemPopup))
            continue;
        Container container;
        container.menu = menu;
        parseChildren(child, container);
    }
    menu->addSeparator();
    recentFilesMenu = menu->addMenu(QStringLiteral("Recent Files"));
    recentFilesMenu->setObjectName(QStringLiteral("recentFileList"));
    if (!host().openRecentFile) {
        recentFilesMenu->setEnabled(false);
        warn(QStringLiteral("Recent Files submenu disabled: no openRecentFile "
                            "host hook"));
    }
    QAction* exitAction = menu->addAction(QStringLiteral("Exit"));
    exitAction->setObjectName(QStringLiteral("exitAction"));
    QObject::connect(exitAction, &QAction::triggered, window(),
                     &QMainWindow::close);
}

void NativeToolBar::Impl::parseQuickAccessBar(const QDomElement& el)
{
    QToolBar* bar = self->m_quickAccessToolBar;
    if (attr(el, "visible") == QStringLiteral("false"))
        bar->setVisible(false);
    for (QDomElement child = el.firstChildElement(); !child.isNull();
         child = child.nextSiblingElement()) {
        if (child.tagName().toLower() != QString::fromLatin1(kElemAddAction))
            continue;
        if (shouldSkip(child))
            continue;
        const QString objectName = elemName(child);
        QAction* action = findExistingAction(objectName);
        if (!action) {
            warn(QStringLiteral("quickaccessbar action '%1' not found on the "
                                "host window; skipped").arg(objectName));
            continue;
        }
        bool visible = boolAttr(child, "visible");
        if (host().quickAccessVisible)
            visible = host().quickAccessVisible(objectName, visible);
        if (visible)
            bar->addAction(action);
    }
    // The ribbon connected customizeQuickAccessAction to its
    // dialog. Here the host hook owns that connection: with it,
    // triggering the action runs the host's customize flow;
    // without it the action is disabled and named in warnings()
    // rather than clickable and dead (the dialog apply/save
    // retarget at this toolbar is still outstanding host-side).
    if (QAction* customize = findExistingAction(
            QStringLiteral("customizeQuickAccessAction"))) {
        bar->addSeparator();
        bar->addAction(customize);
        if (host().customizeQuickAccess) {
            QObject::connect(customize, &QAction::triggered, self,
                             [this]() { host().customizeQuickAccess(); });
        } else {
            customize->setEnabled(false);
            warn(QStringLiteral("customizeQuickAccessAction has no "
                                "customizeQuickAccess host hook: "
                                "quick-access customization is "
                                "unavailable and the action is "
                                "disabled"));
        }
    }
}

void NativeToolBar::Impl::parseRibbonBar(const QDomElement& el)
{
    if (boolAttr(el, "minimizeButton")) {
        warn(QStringLiteral("ribbonbar minimizeButton has no native toolbar "
                            "equivalent; the page toolbars use the standard "
                            "toolbar visibility menu instead"));
    }
    if (boolAttr(el, "themeoptions")) {
        warn(QStringLiteral("ribbonbar themeoptions has no native toolbar "
                            "equivalent; the platform Qt style is used"));
    }
    if (!attr(el, "font").isEmpty()) {
        warn(QStringLiteral("ribbonbar font '%1' ignored; the application "
                            "font is used").arg(attr(el, "font")));
    }
    Container container;
    parseChildren(el, container);
    // Online help sat at the right end of the ribbon bar; it goes
    // at the right end of the selector toolbar.
    if (QAction* help = findExistingAction(QStringLiteral("onlineHelpAction"))) {
        QWidget* spacer = new QWidget(self->m_selectorToolBar);
        spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        self->m_selectorToolBar->addWidget(spacer);
        self->m_selectorToolBar->addAction(help);
    }
}

NativeToolBar::NativeToolBar(QMainWindow* hostWindow, NativeToolBarHost host,
                             QObject* parent)
    : QObject(parent)
    , m_impl(new Impl)
    , m_hostWindow(hostWindow)
    , m_host(std::move(host))
{
    m_impl->self = this;
    if (m_hostWindow)
        m_hostWindow->installEventFilter(this);
}

NativeToolBar::~NativeToolBar()
{
    if (m_hostWindow)
        m_hostWindow->removeEventFilter(this);
    delete m_impl;
}

bool NativeToolBar::buildFromXmlFile(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("failed to open configuration XML file: %1")
                         .arg(path);
        return false;
    }
    return buildFromXmlData(file.readAll(), error);
}

bool NativeToolBar::buildFromXmlData(const QByteArray& xml, QString* error)
{
    if (!m_hostWindow) {
        if (error)
            *error = QStringLiteral("NativeToolBar has no host window");
        return false;
    }
    if (m_built || m_impl->building) {
        if (error)
            *error = QStringLiteral("native toolbar already built");
        return false;
    }
    QDomDocument doc(QStringLiteral("appRibbonBar"));
    QString parseError;
    int errorLine = 0;
    int errorColumn = 0;
    if (!doc.setContent(xml, &parseError, &errorLine, &errorColumn)) {
        if (error) {
            *error = QStringLiteral("failed to parse configuration XML file: "
                                    "%1 at line %2, column %3")
                         .arg(parseError)
                         .arg(errorLine)
                         .arg(errorColumn);
        }
        return false;
    }
    const QDomElement root = doc.documentElement();
    if (root.tagName() != QStringLiteral("MainWindow")) {
        if (error) {
            *error = QStringLiteral("configuration XML file must start with "
                                    "MainWindow element");
        }
        return false;
    }

    m_impl->building = true;
    // initialize() parity: every action already on the window is
    // added to it so accelerators work even when the action is not
    // visible in any toolbar.
    for (QAction* action : m_hostWindow->findChildren<QAction*>()) {
        if (!m_hostWindow->actions().contains(action))
            m_hostWindow->addAction(action);
    }

    m_selectorToolBar = new QToolBar(QStringLiteral("Studio Pages"), m_hostWindow);
    m_selectorToolBar->setObjectName(QStringLiteral("nativePageSelectorToolBar"));
    m_selectorToolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_hostWindow->addToolBar(Qt::TopToolBarArea, m_selectorToolBar);

    m_quickAccessToolBar = new QToolBar(QStringLiteral("Quick Access"), m_hostWindow);
    m_quickAccessToolBar->setObjectName(QStringLiteral("quickAccessToolBar"));
    m_quickAccessToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_hostWindow->addToolBar(Qt::TopToolBarArea, m_quickAccessToolBar);
    m_hostWindow->addToolBarBreak(Qt::TopToolBarArea);

    // Ribbon order: system button, ribbon bar, quick access last
    // (it references actions the other two may have created).
    for (QDomElement el = root.firstChildElement(); !el.isNull();
         el = el.nextSiblingElement()) {
        if (el.tagName().toLower() == QString::fromLatin1(kElemSystemButton) &&
            !m_impl->shouldSkip(el))
            m_impl->parseSystemButton(el);
    }
    for (QDomElement el = root.firstChildElement(); !el.isNull();
         el = el.nextSiblingElement()) {
        if (el.tagName().toLower() == QString::fromLatin1(kElemRibbonBar) &&
            !m_impl->shouldSkip(el))
            m_impl->parseRibbonBar(el);
    }
    for (QDomElement el = root.firstChildElement(); !el.isNull();
         el = el.nextSiblingElement()) {
        if (el.tagName().toLower() == QString::fromLatin1(kElemQuickAccessBar) &&
            !m_impl->shouldSkip(el))
            m_impl->parseQuickAccessBar(el);
    }

    m_impl->building = false;
    m_built = true;

    // First page with a visible selector becomes current; the rest
    // start hidden so the page row is one toolbar high.
    for (QToolBar* bar : m_pageToolBars)
        bar->setVisible(false);
    for (QToolBar* bar : m_pageToolBars) {
        QAction* selector = m_impl->pageSelectorActions.value(bar->objectName());
        if (selector && selector->isVisible()) {
            setCurrentPage(bar->objectName());
            break;
        }
    }
    return true;
}

void NativeToolBar::setCurrentPage(const QString& pageName)
{
    if (!m_impl->pageBars.contains(pageName))
        return;
    m_currentPage = pageName;
    for (auto it = m_impl->pageBars.constBegin();
         it != m_impl->pageBars.constEnd(); ++it) {
        it.value()->setVisible(it.key() == pageName);
    }
    for (auto it = m_impl->pageSelectorActions.constBegin();
         it != m_impl->pageSelectorActions.constEnd(); ++it) {
        it.value()->setChecked(it.key() == pageName);
    }
}

void NativeToolBar::setPageVisible(const QString& pageName, bool visible)
{
    if (QAction* selector = m_impl->pageSelectorActions.value(pageName))
        selector->setVisible(visible);
    if (!visible && m_currentPage == pageName) {
        if (QToolBar* bar = m_impl->pageBars.value(pageName))
            bar->setVisible(false);
    }
}

void NativeToolBar::setRecentFiles(const QStringList& files)
{
    QMenu* menu = m_impl->recentFilesMenu;
    if (!menu)
        return;
    menu->clear();
    const int count = qMin(files.size(), kMaxRecentFiles);
    for (int i = 0; i < count; ++i) {
        const QString fileName = files.at(i);
        QAction* action = menu->addAction(fileName);
        action->setToolTip(fileName);
        QObject::connect(action, &QAction::triggered, this, [this, fileName]() {
            if (m_host.openRecentFile)
                m_host.openRecentFile(fileName);
        });
    }
    menu->setEnabled(m_host.openRecentFile && count > 0);
}

void NativeToolBar::updateInternalWidgetsState(QAction* action, bool enabled,
                                               bool checked)
{
    QWidget* widget = m_impl->corollaryWidgets.value(action);
    QAbstractButton* button = qobject_cast<QAbstractButton*>(widget);
    if (!button)
        return;
    if (QThread::currentThread() == button->thread()) {
        button->setEnabled(enabled);
        button->setChecked(checked);
    } else {
        QMetaObject::invokeMethod(button, "setEnabled", Qt::QueuedConnection,
                                  Q_ARG(bool, enabled));
        QMetaObject::invokeMethod(button, "setChecked", Qt::QueuedConnection,
                                  Q_ARG(bool, checked));
    }
}

bool NativeToolBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_hostWindow && m_built &&
        event->type() == QEvent::ActionAdded) {
        QAction* source = static_cast<QActionEvent*>(event)->action();
        // getFullName parity: object names from the action up to
        // (but not including) the main window, dot-joined.
        QString fullName;
        for (QObject* object = source; object && object != m_hostWindow;
             object = object->parent()) {
            if (!fullName.isEmpty())
                fullName.append(QLatin1Char('.'));
            fullName.append(object->objectName());
        }
        QAction* proxy = m_impl->proxyActions.value(fullName);
        if (proxy && proxy != source &&
            !proxy->property("proxyWired").toBool()) {
            proxy->setProperty("proxyWired", true);
            proxy->setCheckable(source->isCheckable());
            QObject::connect(proxy, &QAction::triggered, source,
                             &QAction::trigger);
            QObject::connect(source, &QAction::changed, proxy,
                             [proxy, source]() {
                                 proxy->setEnabled(source->isEnabled());
                                 proxy->setChecked(source->isChecked());
                                 proxy->setVisible(source->isVisible());
                                 proxy->setIcon(source->icon());
                             });
            proxy->setEnabled(source->isEnabled());
            proxy->setChecked(source->isChecked());
            proxy->setVisible(source->isVisible());
            proxy->setIcon(source->icon());
        }
    }
    return QObject::eventFilter(watched, event);
}
