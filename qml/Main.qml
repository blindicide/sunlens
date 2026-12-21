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
                            }
                            TextField {
                                id: proxyHost
                                objectName: "proxyHost"
                                Layout.fillWidth: true
                                placeholderText: "Адрес прокси"
                                Accessible.name: placeholderText
                                maximumLength: 253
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
                            }
                            TextField {
                                id: proxyPassword
                                Layout.fillWidth: true
                                placeholderText: "Пароль (необязательно)"
                                Accessible.name: placeholderText
                                echoMode: TextInput.Password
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
                        TextField {
                            id: subscriptionLink
                            objectName: "subscriptionLink"
                            Layout.fillWidth: true
                            enabled: doubleProxyForm.editable
                            placeholderText: "HTTPS-ссылка на подписку"
                            Accessible.name: placeholderText
                            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                            echoMode: TextInput.PasswordEchoOnEdit
                            onTextEdited: doubleProxyController.clearSubscription()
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
                                onTextEdited: doubleProxyController.clearSubscription()
                            }
                            ProxyPortField {
                                id: upstreamPort
                                placeholderText: "Порт"
                                onTextEdited: doubleProxyController.clearSubscription()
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
                                onTextEdited: doubleProxyController.clearSubscription()
                            }
                            TextField {
                                id: upstreamPassword
                                Layout.fillWidth: true
                                placeholderText: "Пароль"
                                Accessible.name: placeholderText
                                echoMode: TextInput.Password
                                onTextEdited: doubleProxyController.clearSubscription()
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
                            enabled: doubleProxyForm.editable && count > 0
                            model: doubleProxyController.nodes
                            displayText: count > 0 ? currentText : "Узел подписки"
                            Accessible.name: "Узел подписки"
                        }
                        RowLayout {
                            Label { text: "Локальный порт" }
                        ProxyPortField {
                            id: localProxyPort
                            objectName: "localProxyPort"
                                text: "1081"
                                enabled: doubleProxyForm.editable
                                placeholderText: "Локальный порт"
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
                              + "\nСчётчики трафика: недоступны, измерения не ведутся"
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
