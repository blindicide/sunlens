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

    function selectSubscription(index) {
        subscriptionPicker.currentIndex = index
        subscriptionName.text = index < 0 ? "" : subscriptions[index].name
        subscriptionLink.text = index < 0 ? "" : subscriptions[index].link
        doubleProxyForm.subscriptionSettingsEdited()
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
                text: "SUNLENS не управляет системным подключением"
                font.pixelSize: 16
                Accessible.role: Accessible.StaticText
            }
            Button {
                text: "Запуск TUN из приложения недоступен"
                enabled: false
                Layout.preferredHeight: 52
                Layout.fillWidth: true
                Accessible.description: "Привилегированный сетевой помощник ещё не реализован"
            }
            Label {
                text: "Проверка прокси не меняет системные настройки и не запускает TUN."
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            TabBar {
                id: tabs
                objectName: "connectionTabs"
                Layout.fillWidth: true
                TabButton { text: "Прокси" }
                TabButton { text: "Двойной прокси" }
                TabButton { text: "Диагностика" }
            }
            Label {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 1 && text.length > 0
                wrapMode: Text.WordWrap
                text: doubleProxyController.traffic
                Accessible.role: Accessible.StaticText
            }
            StackLayout {
                currentIndex: tabs.currentIndex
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
                        readonly property bool editable: !doubleProxyController.busy && !doubleProxyController.running
                        function subscriptionSettingsEdited() {
                            doubleProxyController.clearSubscription()
                            if (rememberDoubleProxy.checked)
                                doubleProxySaveTimer.restart()
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: doubleProxyForm.editable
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
                            enabled: doubleProxyForm.editable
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
                            enabled: doubleProxyForm.editable
                            placeholderText: "HTTPS-ссылка на подписку"
                            Accessible.name: placeholderText
                            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                            echoMode: TextInput.PasswordEchoOnEdit
                            onTextEdited: {
                                subscriptionPicker.currentIndex = -1
                                doubleProxyForm.subscriptionSettingsEdited()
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
                            enabled: doubleProxyForm.editable && subscriptionLink.text.trim().length > 0
                                     && upstreamHost.text.trim().length > 0 && upstreamPort.acceptableInput
                            onClicked: doubleProxyController.load(subscriptionLink.text, upstreamHost.text,
                                                                   Number(upstreamPort.text), upstreamUser.text,
                                                                   upstreamPassword.text)
                        }
                        ComboBox {
                            id: subscriptionNode
                            Layout.fillWidth: true
                            enabled: count > 0 && !doubleProxyController.busy
                            model: doubleProxyController.nodes
                            displayText: currentIndex >= 0 ? currentText + latencySuffix(currentIndex) : "Узел подписки"
                            Accessible.name: "Узел подписки"
                            function latencySuffix(index) {
                                const result = doubleProxyController.latency[index]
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
                            readonly property bool canTest: !doubleProxyController.busy && !doubleProxyController.testing
                            Button {
                                text: "Проверить узел"
                                enabled: nodeTests.canTest && subscriptionNode.currentIndex >= 0
                                onClicked: doubleProxyController.testLatency(subscriptionNode.currentIndex)
                            }
                            Button {
                                text: "Проверить все"
                                enabled: nodeTests.canTest && subscriptionNode.count > 0
                                onClicked: doubleProxyController.testAllLatencies()
                            }
                            Button {
                                text: "Отменить"
                                visible: doubleProxyController.testing && !doubleProxyController.running
                                onClicked: doubleProxyController.stop()
                            }
                        }
                        RowLayout {
                            Label { text: "Локальный порт" }
                            ProxyPortField {
                                id: localProxyPort
                                objectName: "localProxyPort"
                                text: "1081"
                                enabled: doubleProxyForm.editable
                                placeholderText: "Локальный порт"
                                onTextEdited: if (rememberDoubleProxy.checked) doubleProxySaveTimer.restart()
                            }
                            Button {
                                text: doubleProxyController.running ? "Остановить" : "Запустить"
                                enabled: doubleProxyController.running || (doubleProxyForm.editable
                                         && subscriptionNode.currentIndex >= 0 && localProxyPort.acceptableInput)
                                onClicked: {
                                    if (doubleProxyController.running)
                                        doubleProxyController.stop()
                                    else
                                        doubleProxyController.start(subscriptionNode.currentIndex, Number(localProxyPort.text))
                                }
                            }
                        }
                        CheckBox {
                            id: rememberDoubleProxy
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
                            visible: window.doubleProxySaveStatus.length > 0
                            text: window.doubleProxySaveStatus
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Для Proxifier: SOCKS5, 127.0.0.1:" + localProxyPort.text
                                  + ". Включите разрешение имён через прокси."
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: doubleProxyController.status
                            textFormat: Text.PlainText
                            Accessible.role: Accessible.StaticText
                        }
                    }
                }
                ScrollView {
                    clip: true
                    TextArea {
                        readOnly: true
                        wrapMode: TextEdit.Wrap
                        text: "SUNLENS " + appVersion
                              + "\nTUN: ручной запуск sing-box на Windows; не проверен"
                              + "\nАвтоподключение и Xray: не реализованы"
                              + "\nСчётчики трафика: локальные сеансы двойного прокси"
                              + "\nКритерии выпуска v1.0.0 не выполнены."
                        Accessible.name: "Состояние компонентов"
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
