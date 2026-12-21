import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

ApplicationWindow {
    id: window
    width: 1120
    height: 760
    minimumWidth: 760
    minimumHeight: 580
    visible: true
    title: "SUNLENS " + appVersion + " · 5КР001-1"
    color: palette.window
    readonly property bool decorationsReady: logo.status === Image.Ready && wallpaper.status === Image.Ready
    property string proxySaveStatus
    property string doubleProxySaveStatus
    property string subscriptionSaveStatus
    property var subscriptions: []
    readonly property bool tunMode: tabs.currentIndex === 2
    readonly property var nodeController: tunMode ? tunController : doubleProxyController
    readonly property var otherController: tunMode ? doubleProxyController : tunController

    function selectSubscription(index) {
        subscriptionPicker.currentIndex = index
        subscriptionName.text = index < 0 ? "" : subscriptions[index].name
        subscriptionLink.text = index < 0 ? "" : subscriptions[index].link
        doubleProxyForm.subscriptionLinkEdited()
    }

    function writeSubscriptions(entries) {
        if (!savedProfiles.save("subscriptions", { entries: entries })) {
            subscriptionSaveStatus = "Не удалось сохранить список подписок."
            return false
        }
        subscriptionSaveStatus = ""
        subscriptions = entries
        return true
    }

    function saveSubscription() {
        const name = subscriptionName.text.trim()
        const link = subscriptionLink.text.trim()
        if (!name || !doubleProxyController.validSubscriptionLink(link))
            return
        const entries = subscriptions.slice()
        let index = entries.findIndex(entry => entry.link === link)
        if (index < 0)
            index = entries.length
        entries[index] = { name: name, link: link }
        if (writeSubscriptions(entries))
            subscriptionPicker.currentIndex = index
    }

    function removeSubscription() {
        const index = subscriptionPicker.currentIndex
        if (index < 0)
            return
        const entries = subscriptions.slice()
        entries.splice(index, 1)
        if (writeSubscriptions(entries))
            selectSubscription(-1)
    }

    function saveProxySettings() {
        proxySaveStatus = savedProfiles.save("proxy", {
            protocol: proxyType.currentValue, host: proxyHost.text, port: proxyPort.text,
            username: proxyUsername.text, "password": proxyPassword.text
        }) ? "" : "Не удалось сохранить настройки прокси."
    }

    function saveDoubleProxySettings() {
        doubleProxySaveStatus = savedProfiles.save("double-proxy", {
            link: subscriptionLink.text, host: upstreamHost.text, port: upstreamPort.text,
            username: upstreamUser.text, "password": upstreamPassword.text, localPort: localProxyPort.text
        }) ? "" : "Не удалось сохранить подписку и настройки прокси."
    }

    Component.onCompleted: {
        const proxy = savedProfiles.load("proxy")
        rememberProxy.checked = Object.keys(proxy).length > 0
        if (rememberProxy.checked) {
            proxyType.currentIndex = proxy.protocol === "socks5" ? 1 : 0
            proxyHost.text = proxy.host || ""
            proxyPort.text = proxy.port || ""
            proxyUsername.text = proxy.username || ""
            proxyPassword.text = proxy.password || ""
        }
        const doubleProxy = savedProfiles.load("double-proxy")
        rememberDoubleProxy.checked = Object.keys(doubleProxy).length > 0
        if (rememberDoubleProxy.checked) {
            subscriptionLink.text = doubleProxy.link || ""
            upstreamHost.text = doubleProxy.host || ""
            upstreamPort.text = doubleProxy.port || ""
            upstreamUser.text = doubleProxy.username || ""
            upstreamPassword.text = doubleProxy.password || ""
            localProxyPort.text = doubleProxy.localPort || "1081"
        }
        const saved = savedProfiles.load("subscriptions")
        subscriptions = saved.entries || []
        if (!saved.entries && doubleProxyController.validSubscriptionLink(subscriptionLink.text)) {
            const legacy = [{ name: "Сохранённая подписка", link: subscriptionLink.text.trim() }]
            writeSubscriptions(legacy)
        }
        const index = subscriptions.findIndex(entry => entry.link === subscriptionLink.text.trim())
        if (index >= 0)
            selectSubscription(index)
        else if (!subscriptionLink.text && subscriptions.length > 0)
            selectSubscription(0)
        else
            subscriptionPicker.currentIndex = -1
    }

    onClosing: {
        if (proxySaveTimer.running) {
            proxySaveTimer.stop()
            saveProxySettings()
        }
        if (doubleProxySaveTimer.running) {
            doubleProxySaveTimer.stop()
            saveDoubleProxySettings()
        }
    }

    Timer {
        id: proxySaveTimer
        interval: 350
        onTriggered: window.saveProxySettings()
    }
    Timer {
        id: doubleProxySaveTimer
        interval: 350
        onTriggered: window.saveDoubleProxySettings()
    }

    background: Image {
        id: wallpaper
        source: "qrc:/qt/qml/Sunlens/assets/pattern.svg"
        fillMode: Image.Tile
    }

    FileDialog {
        id: saveTun
        title: "Сохранить конфигурацию sing-box без учётных данных"
        fileMode: FileDialog.SaveFile
        nameFilters: ["JSON (*.json)"]
        defaultSuffix: "json"
        onAccepted: proxyController.exportTun(selectedFile, proxyType.currentValue,
                                               proxyHost.text, Number(proxyPort.text))
    }

    Item {
        anchors.fill: parent
        anchors.margins: 24

        ColumnLayout {
            id: sidebar
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 190
            Image {
                id: logo
                source: "qrc:/qt/qml/Sunlens/assets/logo.svg"
                sourceSize: Qt.size(112, 112)
                Layout.preferredWidth: 112
                Layout.preferredHeight: 112
                Accessible.name: "SUNLENS"
            }
            Label { text: "5КР001-1"; opacity: 0.65 }
            Label { text: "Профили и подписки"; font.bold: true; Layout.topMargin: 24 }
            Label {
                text: "Локальное хранение\nБез передачи телеметрии"
                wrapMode: Text.WordWrap
                opacity: 0.7
                Layout.fillWidth: true
            }
            Item { Layout.fillHeight: true }
            Label { text: "Версия " + appVersion + "\nПредварительная сборка"; opacity: 0.65 }
        }

        ColumnLayout {
            objectName: "connectionPanel"
            anchors.left: sidebar.right
            anchors.leftMargin: 28
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            spacing: 16
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Ваше подключение"
                font.pixelSize: 30
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: window.tunMode ? "VPN для всего устройства"
                                     : "Режимы прокси не меняют системные маршруты"
                font.pixelSize: 16
                Accessible.role: Accessible.StaticText
            }
            TabBar {
                id: tabs
                objectName: "connectionTabs"
                Layout.fillWidth: true
                TabButton { text: "Прокси" }
                TabButton { text: "Двойной прокси" }
                TabButton { text: "VPN (TUN)"; enabled: tunController.tunAvailable }
                TabButton { text: "Диагностика" }
            }
            Label {
                Layout.fillWidth: true
                visible: (tabs.currentIndex === 1 || window.tunMode) && text.length > 0
                wrapMode: Text.WordWrap
                text: window.nodeController.traffic
                Accessible.role: Accessible.StaticText
            }
            StackLayout {
                currentIndex: tabs.currentIndex === 0 ? 0 : tabs.currentIndex === 3 ? 2 : 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                Layout.preferredWidth: 0
                Layout.preferredHeight: 0
                ScrollView {
                    id: proxyView
                    clip: true
                    contentWidth: availableWidth
                    contentHeight: proxyForm.implicitHeight
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        id: proxyForm
                        width: proxyView.availableWidth
                        spacing: 8
                        Label { text: "Вышестоящий прокси"; font.bold: true }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: !proxyController.busy
                            ComboBox {
                                id: proxyType
                                Accessible.name: "Протокол прокси"
                                textRole: "label"
                                valueRole: "kind"
                                model: [ { label: "HTTP CONNECT", kind: "http" },
                                         { label: "SOCKS5", kind: "socks5" } ]
                                onActivated: if (rememberProxy.checked) proxySaveTimer.restart()
                            }
                            TextField {
                                id: proxyHost
                                objectName: "proxyHost"
                                Layout.fillWidth: true
                                placeholderText: "Адрес прокси"
                                Accessible.name: placeholderText
                                maximumLength: 253
                                onTextEdited: if (rememberProxy.checked) proxySaveTimer.restart()
                            }
                            TextField {
                                id: proxyPort
                                objectName: "proxyPort"
                                Layout.preferredWidth: 82
                                placeholderText: "Порт"
                                Accessible.name: placeholderText
                                inputMethodHints: Qt.ImhDigitsOnly
                                maximumLength: 5
                                validator: IntValidator { bottom: 1; top: 65535 }
                                onTextEdited: if (rememberProxy.checked) proxySaveTimer.restart()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: !proxyController.busy
                            TextField {
                                id: proxyUsername
                                Layout.fillWidth: true
                                placeholderText: "Имя пользователя (необязательно)"
                                Accessible.name: placeholderText
                                inputMethodHints: Qt.ImhNoPredictiveText
                                onTextEdited: if (rememberProxy.checked) proxySaveTimer.restart()
                            }
                            TextField {
                                id: proxyPassword
                                Layout.fillWidth: true
                                placeholderText: "Пароль (необязательно)"
                                Accessible.name: placeholderText
                                echoMode: TextInput.Password
                                onTextEdited: if (rememberProxy.checked) proxySaveTimer.restart()
                            }
                        }
                        RowLayout {
                            enabled: !proxyController.busy && proxyHost.text.trim().length > 0
                                     && proxyPort.acceptableInput
                            Button {
                                objectName: "testProxyButton"
                                text: "Проверить прокси"
                                onClicked: proxyController.test(proxyType.currentValue, proxyHost.text,
                                                                Number(proxyPort.text), proxyUsername.text,
                                                                proxyPassword.text)
                            }
                            Button { text: "Сохранить TUN JSON"; onClicked: saveTun.open() }
                        }
                        CheckBox {
                            id: rememberProxy
                            text: "Запоминать прокси и данные входа"
                            onToggled: {
                                proxySaveTimer.stop()
                                if (checked)
                                    window.saveProxySettings()
                                else
                                    window.proxySaveStatus = savedProfiles.forget("proxy")
                                            ? "" : "Не удалось удалить сохранённые настройки."
                            }
                        }
                        Label {
                            visible: window.proxySaveStatus.length > 0
                            text: window.proxySaveStatus
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Тест: HTTPS-запрос к Google. Экспорт для Windows требует IP-адрес прокси и не сохраняет учётные данные."
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: proxyController.status.length > 0
                                  ? "Последний результат: " + proxyController.status : ""
                            Accessible.role: Accessible.StaticText
                        }
                    }
                }
                ScrollView {
                    id: doubleProxyView
                    objectName: "doubleProxyView"
                    clip: true
                    contentWidth: availableWidth
                    contentHeight: doubleProxyForm.implicitHeight
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        id: doubleProxyForm
                        width: doubleProxyView.availableWidth
                        spacing: 8
                        readonly property bool editable: !window.nodeController.busy && !window.nodeController.running
                        readonly property bool otherIdle: !window.otherController.busy && !window.otherController.running
                        readonly property bool subscriptionEditable: editable && otherIdle
                        function subscriptionSettingsEdited() {
                            doubleProxyController.clearSubscription()
                            if (rememberDoubleProxy.checked)
                                doubleProxySaveTimer.restart()
                        }
                        function subscriptionLinkEdited() {
                            tunController.clearSubscription()
                            subscriptionSettingsEdited()
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: window.tunMode && !tunController.tunAuthorized
                            wrapMode: Text.WordWrap
                            text: "Для подключения перезапустите SUNLENS с правами администратора."
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !doubleProxyForm.otherIdle
                            wrapMode: Text.WordWrap
                            text: "Сначала остановите другой режим подключения."
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: doubleProxyForm.subscriptionEditable
                            ComboBox {
                                id: subscriptionPicker
                                objectName: "subscriptionPicker"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                model: window.subscriptions
                                textRole: "name"
                                displayText: currentIndex < 0 ? "Сохранённые подписки" : currentText
                                Accessible.name: "Сохранённые подписки"
                                onActivated: index => window.selectSubscription(index)
                            }
                            Button {
                                text: "Удалить"
                                enabled: subscriptionPicker.currentIndex >= 0
                                onClicked: window.removeSubscription()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: doubleProxyForm.subscriptionEditable
                            TextField {
                                id: subscriptionName
                                objectName: "subscriptionName"
                                Layout.fillWidth: true
                                maximumLength: 100
                                placeholderText: "Название подписки"
                                Accessible.name: placeholderText
                            }
                            Button {
                                text: "Сохранить подписку"
                                enabled: subscriptionName.text.trim().length > 0
                                         && doubleProxyController.validSubscriptionLink(subscriptionLink.text)
                                onClicked: window.saveSubscription()
                            }
                        }
                        TextField {
                            id: subscriptionLink
                            objectName: "subscriptionLink"
                            Layout.fillWidth: true
                            enabled: doubleProxyForm.subscriptionEditable
                            placeholderText: "HTTPS-ссылка на подписку"
                            Accessible.name: placeholderText
                            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                            echoMode: TextInput.PasswordEchoOnEdit
                            onTextEdited: {
                                subscriptionPicker.currentIndex = -1
                                doubleProxyForm.subscriptionLinkEdited()
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: window.subscriptionSaveStatus.length > 0
                            wrapMode: Text.WordWrap
                            text: window.subscriptionSaveStatus
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: !window.tunMode
                            enabled: doubleProxyForm.editable
                            TextField {
                                id: upstreamHost
                                Layout.fillWidth: true
                                placeholderText: "Адрес HTTP-прокси"
                                Accessible.name: placeholderText
                                maximumLength: 253
                                onTextEdited: doubleProxyForm.subscriptionSettingsEdited()
                            }
                            ProxyPortField {
                                id: upstreamPort
                                placeholderText: "Порт"
                                onTextEdited: doubleProxyForm.subscriptionSettingsEdited()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: !window.tunMode
                            enabled: doubleProxyForm.editable
                            TextField {
                                id: upstreamUser
                                Layout.fillWidth: true
                                placeholderText: "Имя пользователя"
                                Accessible.name: placeholderText
                                inputMethodHints: Qt.ImhNoPredictiveText
                                onTextEdited: doubleProxyForm.subscriptionSettingsEdited()
                            }
                            TextField {
                                id: upstreamPassword
                                Layout.fillWidth: true
                                placeholderText: "Пароль"
                                Accessible.name: placeholderText
                                echoMode: TextInput.Password
                                onTextEdited: doubleProxyForm.subscriptionSettingsEdited()
                            }
                        }
                        Button {
                            text: "Загрузить подписку"
                            enabled: doubleProxyForm.subscriptionEditable && subscriptionLink.text.trim().length > 0
                                     && (window.tunMode || (upstreamHost.text.trim().length > 0 && upstreamPort.acceptableInput))
                            onClicked: window.nodeController.load(subscriptionLink.text, upstreamHost.text,
                                                                   Number(upstreamPort.text), upstreamUser.text,
                                                                   upstreamPassword.text)
                        }
                        ComboBox {
                            id: subscriptionNode
                            Layout.fillWidth: true
                            enabled: count > 0 && !window.nodeController.busy
                            model: window.nodeController.nodes
                            displayText: currentIndex >= 0 ? currentText + latencySuffix(currentIndex) : "Узел подписки"
                            Accessible.name: "Узел подписки"
                            function latencySuffix(index) {
                                const result = window.nodeController.latency[index]
                                return result ? " — " + result : ""
                            }
                            delegate: ItemDelegate {
                                id: nodeDelegate
                                required property int index
                                required property string modelData
                                width: subscriptionNode.width
                                text: modelData + subscriptionNode.latencySuffix(index)
                                contentItem: Label {
                                    text: nodeDelegate.text
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    verticalAlignment: Text.AlignVCenter
                                }
                                highlighted: subscriptionNode.highlightedIndex === index
                            }
                        }
                        RowLayout {
                            id: nodeTests
                            readonly property bool canTest: doubleProxyForm.otherIdle
                                && !window.nodeController.busy && !window.nodeController.testing
                            Button {
                                text: "Проверить узел"
                                enabled: nodeTests.canTest && subscriptionNode.currentIndex >= 0
                                onClicked: window.nodeController.testLatency(subscriptionNode.currentIndex)
                            }
                            Button {
                                text: "Проверить все"
                                enabled: nodeTests.canTest && subscriptionNode.count > 0
                                onClicked: window.nodeController.testAllLatencies()
                            }
                            Button {
                                text: "Отменить"
                                visible: window.nodeController.testing && !window.nodeController.running
                                onClicked: window.nodeController.stop()
                            }
                        }
                        RowLayout {
                            Label { text: "Локальный порт"; visible: !window.tunMode }
                            ProxyPortField {
                                id: localProxyPort
                                objectName: "localProxyPort"
                                text: "1081"
                                visible: !window.tunMode
                                enabled: doubleProxyForm.editable
                                placeholderText: "Локальный порт"
                                onTextEdited: if (rememberDoubleProxy.checked) doubleProxySaveTimer.restart()
                            }
                            Button {
                                objectName: "nodeConnectButton"
                                text: window.nodeController.running
                                    ? (window.tunMode ? "Отключить VPN" : "Остановить")
                                    : (window.tunMode ? "Подключить VPN" : "Запустить")
                                enabled: window.nodeController.running || (doubleProxyForm.subscriptionEditable
                                    && subscriptionNode.currentIndex >= 0
                                    && (window.tunMode ? tunController.tunAuthorized : localProxyPort.acceptableInput))
                                onClicked: {
                                    if (window.nodeController.running)
                                        window.nodeController.stop()
                                    else
                                        window.nodeController.start(subscriptionNode.currentIndex, Number(localProxyPort.text))
                                }
                            }
                            Button {
                                text: "Отменить подключение"
                                visible: window.tunMode && tunController.connecting
                                onClicked: tunController.stop()
                            }
                        }
                        CheckBox {
                            id: rememberDoubleProxy
                            visible: !window.tunMode
                            text: "Запоминать подписку, прокси и данные входа"
                            onToggled: {
                                doubleProxySaveTimer.stop()
                                if (checked)
                                    window.saveDoubleProxySettings()
                                else
                                    window.doubleProxySaveStatus = savedProfiles.forget("double-proxy")
                                            ? "" : "Не удалось удалить сохранённые настройки."
                            }
                        }
                        Label {
                            visible: !window.tunMode && window.doubleProxySaveStatus.length > 0
                            text: window.doubleProxySaveStatus
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: window.tunMode ? "Системный трафик направляется через выбранный узел. Proxifier не нужен."
                                  : "Для Proxifier: SOCKS5, 127.0.0.1:" + localProxyPort.text
                                    + ". Включите разрешение имён через прокси."
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: window.nodeController.status
                            textFormat: Text.PlainText
                            Accessible.role: Accessible.StaticText
                        }
                    }
                }
                ColumnLayout {
                    RowLayout {
                        Label { text: "Журнал" }
                        ComboBox {
                            objectName: "diagnosticLevel"
                            Accessible.name: "Уровень журнала"
                            model: ["Минимальный", "Обычный", "Отладочный"]
                            currentIndex: diagnosticLog.level
                            onActivated: index => diagnosticLog.level = index
                        }
                        Button {
                            text: "Копировать"
                            enabled: diagnosticLog.text.length > 0
                            onClicked: {
                                logText.selectAll()
                                logText.copy()
                                logText.deselect()
                            }
                        }
                        Button { text: "Очистить"; onClicked: diagnosticLog.clear() }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "Журнал остаётся в памяти приложения. Для диагностики повторите действие после смены уровня."
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        TextArea {
                            id: logText
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            text: diagnosticLog.text
                            placeholderText: "Нет событий"
                            Accessible.name: "Журнал диагностики"
                        }
                    }
                }
            }
        }
    }

    component ProxyPortField: TextField {
        Layout.preferredWidth: 100
        Accessible.name: placeholderText
        maximumLength: 5
        inputMethodHints: Qt.ImhDigitsOnly
        validator: IntValidator { bottom: 1; top: 65535 }
    }
}
