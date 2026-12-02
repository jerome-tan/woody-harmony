import "Theme.js" as T
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Format.js" as F

WindowBase {
    id: appWindow
    extraModalOpen: quitDialog.opened
    objectName: "mainWindow"
    // main.cpp sizes and centers the native frame before showing it.
    visible: false
    initialWidth: 1000
    initialHeight: 740
    minimumWidth: 720
    minimumHeight: 560
    mainWindow: true
    caption: "Woody"
    captionNote: backend.target ? F.device(backend.deviceInfo, backend.target) : "未连接设备"
    property string page: "watch"
    property bool quitting: false
    property var childWindows: []
    function go(next) {
        if (next === "home" || next === "tools")
            next = "watch";
        if (backend.sampling && next === (backend.recording ? "peak" : "watch"))
            next = "live";
        page = next;
        if (next === "reports")
            backend.refreshRecords();
    }
    function openReportObject(report) {
        var w = reportWindow.createObject(appWindow, {
            report: report
        });
        childWindows = childWindows.concat([w]);
        backend.showWindowCentered(w, appWindow);
    }
    function openCompareObjects(reports) {
        var w = compareWindow.createObject(appWindow, {
            reports: reports
        });
        childWindows = childWindows.concat([w]);
        backend.showWindowCentered(w, appWindow);
    }
    function forgetWindow(window) {
        childWindows = childWindows.filter(function (w) {
            return w !== window;
        });
    }
    function requestQuit() {
        if (backend.sampling || backend.snapshotting) {
            quitDialog.open();
            appWindow.raise();
            appWindow.requestActivate();
        } else
            backend.requestQuit();
    }
    WDialog {
        id: quitDialog
        objectName: "quitDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 480
        title: backend.snapshotting ? "采集尚未结束" : backend.recording ? "录制尚未结束" : "监测尚未结束"
        standardButtons: backend.snapshotting || backend.recording ? Dialog.Ok | Dialog.Cancel : Dialog.Ok | Dialog.Cancel | Dialog.Close
        acceptText: backend.snapshotting ? "取消采集并退出" : backend.recording ? "结束录制并退出" : "保存并退出"
        rejectText: backend.snapshotting ? "继续采集" : backend.recording ? "继续录制" : "取消"
        closeText: "直接退出"
        closeTone: "danger"
        WText {
            width: parent.width
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            text: backend.snapshotting ? "取消当前快照采集后退出。" : backend.recording ? "结束录制并保存报告后再退出。" : "保存本次监测数据为报告后退出；直接退出将丢弃本次数据。"
        }
        onAccepted: {
            if (backend.snapshotting)
                backend.cancelSnapshot();
            backend.requestQuitSaving();
        }
        onCloseClicked: backend.requestQuit()
    }
    onClosing: function (close) {
        if (quitting) {
            close.accepted = true;
            return;
        }
        close.accepted = false;
        appWindow.requestQuit();
    }
    Rectangle {
        id: sidebar
        objectName: "sidebar"
        width: 180
        height: parent.height
        color: T.chrome
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: T.border
        }
        Item {
            id: sidebarBrand
            objectName: "sidebarBrand"
            // Windows already has the logo and app name in its custom titlebar.
            visible: !appWindow.windowsChrome
            x: 12
            y: 14
            width: sidebar.width - 24
            height: 48
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Image {
                    id: sidebarLogo
                    objectName: "sidebarLogo"
                    width: 40
                    height: 40
                    source: "qrc:/assets/icon-win.png"
                    sourceSize.width: 80
                    sourceSize.height: 80
                    fillMode: Image.PreserveAspectFit
                    anchors.verticalCenter: parent.verticalCenter
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    WText {
                        objectName: "appBrandName"
                        text: "Woody"
                        font.pixelSize: 16
                        font.weight: Font.Bold
                        wrapMode: Text.NoWrap
                        elide: Text.ElideNone
                    }
                    WText {
                        objectName: "appBrandVersion"
                        text: "v" + buildInfo.version
                        font.pixelSize: 11
                        color: T.muted
                    }
                }
            }
        }
        Rectangle {
            objectName: "sidebarBrandDivider"
            visible: sidebarBrand.visible
            x: 12
            y: sidebarBrand.y + sidebarBrand.height + 8
            width: sidebar.width - 24
            height: 1
            color: T.border
            opacity: .65
        }
        Column {
            x: 12
            y: sidebarBrand.visible ? sidebarBrand.y + sidebarBrand.height + 16 : 24
            width: parent.width - 24
            spacing: 8
            WText {
                x: 12
                height: 28
                text: "工具"
                font.pixelSize: 12
                color: T.muted
            }
            Repeater {
                id: toolNavigation
                model: [
                    {
                        key: "watch",
                        icon: "EyeOutlined",
                        label: "内存监测"
                    },
                    {
                        key: "snap",
                        icon: "CameraOutlined",
                        label: "内存快照"
                    },
                    {
                        key: "peak",
                        icon: "LineChartOutlined",
                        label: "内存录制"
                    }
                ]
                WButton {
                    required property var modelData
                    required property int index
                    objectName: "nav-" + modelData.key
                    width: sidebar.width - 24
                    height: 42
                    text: modelData.label
                    iconName: modelData.icon
                    textAlignment: Text.AlignLeft
                    readonly property bool selected: appWindow.page === modelData.key || (appWindow.page === "live" && modelData.key === (backend.recording ? "peak" : "watch"))
                    tone: selected ? "selected" : "quiet"
                    onClicked: appWindow.go(modelData.key)
                    Item {
                        id: captureIndicator
                        objectName: "activeIndicator-" + modelData.key
                        readonly property bool active: backend.sampling && modelData.key === (backend.recording ? "peak" : "watch")
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16
                        height: 16
                        visible: active
                        Rectangle {
                            id: capturePulse
                            anchors.centerIn: parent
                            width: 10
                            height: 10
                            radius: 5
                            color: T.accent
                            opacity: 0
                            SequentialAnimation {
                                running: captureIndicator.active
                                loops: Animation.Infinite
                                ParallelAnimation {
                                    NumberAnimation { target: capturePulse; property: "scale"; from: 1; to: 1.9; duration: 1500; easing.type: Easing.OutCubic }
                                    NumberAnimation { target: capturePulse; property: "opacity"; from: .45; to: 0; duration: 1500; easing.type: Easing.OutCubic }
                                }
                                PropertyAction { target: capturePulse; property: "scale"; value: 1 }
                                PropertyAction { target: capturePulse; property: "opacity"; value: 0 }
                            }
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 9
                            height: 9
                            radius: 4.5
                            color: T.accent
                        }
                    }
                    Rectangle {
                        x: 12
                        y: parent.height + 4
                        width: parent.width - 24
                        height: 1
                        color: T.border
                        opacity: .65
                        visible: index < toolNavigation.count - 1
                    }
                }
            }
            Item {
                width: sidebar.width - 24
                height: 20
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 1
                    color: T.border
                }
            }
            WButton {
                id: reportsButton
                objectName: "nav-reports"
                width: sidebar.width - 24
                height: 42
                text: "报告库"
                iconName: "FolderOutlined"
                textAlignment: Text.AlignLeft
                rightPadding: reportCount.width + 20
                tone: appWindow.page === "reports" ? "selected" : "quiet"
                Accessible.name: "报告库，" + backend.records.length + " 份报告"
                onClicked: appWindow.go("reports")
                WTag {
                    id: reportCount
                    objectName: "reportCountBadge"
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(22, implicitWidth)
                    text: String(backend.records.length)
                    ink: reportsButton.tone === "selected" ? T.accent : T.muted
                    tint: reportsButton.tone === "selected" ? "white" : T.chrome
                }
            }
        }
        WButton {
            objectName: "nav-settings"
            x: 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            width: sidebar.width - 24
            height: 42
            text: "设置"
            iconName: "SettingOutlined"
            textAlignment: Text.AlignLeft
            tone: appWindow.page === "settings" ? "selected" : "quiet"
            onClicked: appWindow.go("settings")
        }
    }
    Item {
        x: sidebar.width + (appWindow.width < 1100 ? 16 : 24)
        y: 24
        width: parent.width - x - (appWindow.width < 1100 ? 16 : 24)
        height: parent.height - 40
        Loader {
            anchors.fill: parent
            active: ["watch", "peak", "snap"].indexOf(appWindow.page) >= 0
            sourceComponent: Component {
                ToolPage {
                    kind: appWindow.page
                }
            }
        }
        Loader {
            anchors.fill: parent
            active: appWindow.page === "live"
            sourceComponent: Component {
                LivePage {
                    watch: !backend.recording
                }
            }
        }
        Loader {
            anchors.fill: parent
            active: appWindow.page === "reports"
            sourceComponent: Component {
                ReportsPage {}
            }
        }
        Loader {
            anchors.fill: parent
            active: appWindow.page === "settings"
            sourceComponent: Component {
                SettingsPage {}
            }
        }
    }
    Component {
        id: reportWindow
        ReportWindow {
            onClosing: {
                rememberMaximizedState();
                appWindow.forgetWindow(this);
                Qt.callLater(destroy);
            }
        }
    }
    Component {
        id: compareWindow
        CompareWindow {
            onClosing: {
                rememberMaximizedState();
                appWindow.forgetWindow(this);
                Qt.callLater(destroy);
            }
        }
    }
    Connections {
        target: backend
        function onQuitRequested() {
            appWindow.requestQuit();
        }
        function onQuitReady() {
            appWindow.childWindows.forEach(function (window) {
                window.rememberMaximizedState();
            });
            appWindow.quitting = true;
        }
        function onReportOpened(report) {
            appWindow.openReportObject(report);
        }
        function onCompareOpened(reports) {
            appWindow.openCompareObjects(reports);
        }
        function onSamplingStarted() {
            appWindow.go("live");
        }
        function onSamplingFinished(persist, directory, automatic) {
            if (appWindow.page === "live")
                appWindow.go(persist ? "peak" : "watch");
            if (automatic)
                appWindow.notify("已到设定时长，内存录制报告已保存");
        }
    }
}
