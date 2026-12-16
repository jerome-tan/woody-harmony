import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "Theme.js" as T

ScrollView {
    id: root
    objectName: "settingsPage"
    property string selectedDirectory: backend.sessionsDir
    property var extraDirs: []
    property var stagedCounts: ({})
    property string pendingRemove: ""
    property bool linkOnPath: false
    property bool automatic: backend.hdcPath.length === 0
    property bool automaticUpdates: updater.automatic
    property bool pathValid: automatic || backend.toolPathExists(hdc.text)
    readonly property bool compact: width < 660
    // Reserve space for the vertical scrollbar so it never covers item borders.
    rightPadding: 12
    function directoryKey(path) {
        return String(path || "").replace(/\/+$/, "");
    }
    function countFor(path) {
        var key = root.directoryKey(path);
        if (!key)
            return 0;
        var live = backend.reportCounts[key];
        if (live !== undefined)
            return live;
        return root.stagedCounts[key] !== undefined ? root.stagedCounts[key] : 0;
    }
    function rememberCount(path) {
        var key = root.directoryKey(path);
        if (!key)
            return;
        var counts = Object.assign({}, root.stagedCounts);
        counts[key] = backend.reportCount(path);
        root.stagedCounts = counts;
    }
    function removeExtra(path) {
        var list = root.extraDirs.slice();
        list.splice(list.indexOf(path), 1);
        root.extraDirs = list;
        var counts = Object.assign({}, root.stagedCounts);
        delete counts[root.directoryKey(path)];
        root.stagedCounts = counts;
    }
    function requestRemove(path) {
        if (root.countFor(path) > 0) {
            root.pendingRemove = path;
            removeDirDialog.open();
        } else {
            root.removeExtra(path);
        }
    }
    Component.onCompleted: {
        root.extraDirs = backend.extraSessionsDirs.slice();
        var counts = ({});
        var paths = root.extraDirs.slice();
        paths.push(root.selectedDirectory || backend.defaultSessionsDir);
        paths.forEach(function (path) {
            var key = root.directoryKey(path);
            if (key)
                counts[key] = backend.reportCount(path);
        });
        root.stagedCounts = counts;
        root.linkOnPath = Qt.platform.os === "windows" || backend.cliLinkOnPath();
    }
    clip: true
    ColumnLayout {
        width: root.availableWidth
        spacing: 18
        WText {
            text: "设置"
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }
        WCard {
            id: storageCard
            objectName: "storageCard"
            Layout.fillWidth: true
            Layout.maximumWidth: 840
            implicitHeight: (root.compact ? 238 : 190) + root.extraDirs.length * 44
            title: "报告存储"
            headerColor: T.sectionHeader
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                GridLayout {
                    Layout.fillWidth: true
                    columns: root.compact ? 2 : 3
                    columnSpacing: 12
                    rowSpacing: 12
                    WText {
                        objectName: "defaultDirectoryLabel"
                        text: "默认目录"
                        Layout.preferredWidth: 72
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 8
                        WField {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: root.selectedDirectory || backend.defaultSessionsDir
                            readOnly: true
                        }
                        WTag {
                            objectName: "defaultDirectoryCount"
                            width: Math.max(22, implicitWidth)
                            text: String(root.countFor(root.selectedDirectory || backend.defaultSessionsDir))
                            ink: T.muted
                            tint: T.chrome
                        }
                    }
                    RowLayout {
                        Layout.columnSpan: root.compact ? 2 : 1
                        Layout.alignment: Qt.AlignRight
                        spacing: 12
                        WButton {
                            objectName: "changeReportsDirectory"
                            text: "修改"
                            onClicked: choose.open()
                        }
                        WButton {
                            objectName: "openReportsDirectory"
                            text: "打开目录"
                            onClicked: backend.revealPath(root.selectedDirectory || backend.defaultSessionsDir)
                        }
                        WButton {
                            text: "恢复默认"
                            onClicked: root.selectedDirectory = ""
                        }
                    }
                }
                WText {
                    text: "其他报告目录"
                    color: T.muted
                    font.pixelSize: 12
                }
                Repeater {
                    model: root.extraDirs
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        WField {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: modelData
                            readOnly: true
                        }
                        WTag {
                            objectName: "extraDirectoryCount"
                            width: Math.max(22, implicitWidth)
                            text: String(root.countFor(modelData))
                            ink: T.muted
                            tint: T.chrome
                        }
                        WButton {
                            objectName: "openExtraDirectory"
                            text: "打开目录"
                            onClicked: backend.revealPath(modelData)
                        }
                        WButton {
                            objectName: "removeExtraDirectory"
                            text: "移除"
                            onClicked: root.requestRemove(modelData)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    WButton {
                        objectName: "addReportDirectory"
                        text: "添加目录…"
                        onClicked: chooseExtra.open()
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                }
            }
        }
        WCard {
            objectName: "cliCard"
            Layout.fillWidth: true
            Layout.maximumWidth: 840
            property bool linkHintVisible: Qt.platform.os !== "windows" && backend.cliLinkExists && !root.linkOnPath
            implicitHeight: (root.compact ? 150 : 142) + (linkHintVisible ? 40 : 0)
            title: "命令行 (Agent)"
            headerColor: T.sectionHeader
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                WText {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: Qt.platform.os === "windows"
                        ? "Woody 随包提供 woody-cli 命令行接口，Agent 可直接调用。安装版已自动把程序目录加入 PATH；免安装版可手动添加。"
                        : "Woody 随包提供 woody-cli 命令行接口，Agent 可直接调用。"
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    WText {
                        text: "命令行链接"
                        color: T.muted
                        Layout.preferredWidth: 72
                    }
                    WField {
                        id: cliLinkField
                        objectName: "cliLinkField"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        readOnly: true
                        text: Qt.platform.os === "windows" ? backend.cliBinaryPath() : backend.cliLinkPath
                    }
                    WText {
                        objectName: "cliLinkState"
                        text: backend.cliLinkExists ? "已创建" : "未创建"
                        color: backend.cliLinkExists ? T.accent : T.muted
                        font.pixelSize: 12
                    }
                    WButton {
                        objectName: "toggleCliLink"
                        visible: Qt.platform.os !== "windows"
                        text: backend.cliLinkExists ? "移除链接" : "创建链接"
                        onClicked: {
                            var error = backend.cliLinkExists ? backend.removeCliLink() : backend.installCliLink();
                            root.linkOnPath = Qt.platform.os === "windows" || backend.cliLinkOnPath();
                            root.Window.window.notify(error.length ? error : (backend.cliLinkExists ? "命令行链接已创建" : "命令行链接已移除"));
                        }
                    }
                }
                RowLayout {
                    objectName: "cliHintRow"
                    Layout.fillWidth: true
                    visible: Qt.platform.os !== "windows" && backend.cliLinkExists && !root.linkOnPath
                    spacing: 12
                    WText {
                        objectName: "cliLinkPathHint"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: "提示：~/.local/bin 不在 PATH 中，Agent 可能找不到 woody-cli。可执行 export PATH=\"$HOME/.local/bin:$PATH\"。"
                        color: T.muted
                        font.pixelSize: 12
                    }
                    WButton {
                        objectName: "copyCliLinkExport"
                        text: "复制命令"
                        small: true
                        onClicked: {
                            backend.copyText("export PATH=\"$HOME/.local/bin:$PATH\"");
                            root.Window.window.notify("命令已复制");
                        }
                    }
                }
            }
        }
        WCard {
            objectName: "deviceCard"
            Layout.fillWidth: true
            Layout.maximumWidth: 840
            implicitHeight: root.compact ? 258 : 211
            title: "设备工具"
            headerColor: T.sectionHeader
            Column {
                width: parent.width
                spacing: 16
                Row {
                    spacing: 0
                    WButton {
                        text: "自动查找"
                        width: 150
                        tone: root.automatic ? "selected" : "default"
                        onClicked: root.automatic = true
                    }
                    WButton {
                        text: "手动指定"
                        width: 150
                        tone: !root.automatic ? "selected" : "default"
                        onClicked: root.automatic = false
                    }
                }
                GridLayout {
                    width: parent.width
                    columns: root.compact ? 2 : 3
                    columnSpacing: 12
                    rowSpacing: 12
                    WText {
                        text: "hdc 路径"
                        Layout.preferredWidth: 72
                    }
                    WField {
                        id: hdc
                        objectName: "hdcPathField"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        enabled: !root.automatic
                        text: backend.hdcPath
                        placeholderText: root.automatic ? "启动时从 SDK 和系统路径查找" : "选择 hdc 可执行文件"
                    }
                    RowLayout {
                        Layout.columnSpan: root.compact ? 2 : 1
                        Layout.alignment: Qt.AlignRight
                        spacing: 12
                        WButton {
                            text: "浏览…"
                            enabled: !root.automatic
                            onClicked: toolFile.open()
                        }
                        WButton {
                            objectName: "openHdcDirectory"
                            text: "打开目录"
                            enabled: backend.toolPathExists(root.automatic ? backend.hdcPath : hdc.text)
                            onClicked: backend.revealFileDirectory(root.automatic ? backend.hdcPath : hdc.text)
                        }
                    }
                }
                WText {
                    visible: !root.automatic
                    x: 84
                    text: root.pathValid ? "可执行文件存在" : "请选择有效的可执行文件"
                    color: root.pathValid ? T.accent : T.error
                    font.pixelSize: 12
                }
            }
        }
        WCard {
            objectName: "displayCard"
            Layout.fillWidth: true
            Layout.maximumWidth: 840
            implicitHeight: root.compact ? 140 : 125
            title: "内存显示"
            headerColor: T.sectionHeader
            Column {
                width: parent.width
                spacing: 8
                WCheck {
                    objectName: "totalIncludesSwap"
                    text: "Total 包含 SwapPss"
                    checked: backend.totalIncludesSwap
                    onClicked: backend.setTotalIncludesSwap(checked)
                }
                WText {
                    width: parent.width
                    text: "开启：Total = PSS + SwapPss；关闭：Total 只统计驻留 PSS。"
                    color: T.muted
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }
        }
        WCard {
            objectName: "updateCard"
            Layout.fillWidth: true
            Layout.maximumWidth: 840
            implicitHeight: 112
            title: "软件更新"
            headerColor: T.sectionHeader
            RowLayout {
                anchors.fill: parent
                WCheck {
                    objectName: "automaticUpdates"
                    text: "启动时检查更新"
                    checked: root.automaticUpdates
                    onClicked: root.automaticUpdates = checked
                }
                Item {
                    Layout.fillWidth: true
                }
                WButton {
                    objectName: "checkUpdates"
                    text: "检查更新"
                    onClicked: updater.check()
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 840
            Item {
                Layout.fillWidth: true
            }
            WButton {
                text: "取消更改"
                onClicked: {
                    root.selectedDirectory = backend.sessionsDir;
                    root.extraDirs = backend.extraSessionsDirs.slice();
                    hdc.text = backend.hdcPath;
                    root.automatic = !backend.hdcPath.length;
                    root.automaticUpdates = updater.automatic;
                }
            }
            WButton {
                objectName: "saveSettingsButton"
                text: "保存设置"
                tone: "primary"
                enabled: root.pathValid
                onClicked: {
                    var path = root.automatic ? "" : hdc.text.trim();
                    if (path !== backend.hdcPath)
                        backend.saveHdcPath(path);
                    if (root.selectedDirectory !== backend.sessionsDir)
                        backend.saveSessionsDir(root.selectedDirectory);
                    if (JSON.stringify(root.extraDirs) !== JSON.stringify(backend.extraSessionsDirs))
                        backend.saveExtraSessionsDirs(root.extraDirs);
                    updater.automatic = root.automaticUpdates;
                    root.Window.window.notify("设置已保存");
                }
            }
        }
        Item {
            Layout.fillHeight: true
        }
    }
    FolderDialog {
        id: choose
        title: "选择报告存储目录"
        onAccepted: {
            var path = backend.fromFileUrl(selectedFolder);
            root.selectedDirectory = path;
            root.rememberCount(path);
        }
    }
    FolderDialog {
        id: chooseExtra
        title: "添加报告目录"
        onAccepted: {
            var path = backend.fromFileUrl(selectedFolder).replace(/\/+$/, "");
            var primary = (root.selectedDirectory || backend.defaultSessionsDir).replace(/\/+$/, "");
            var list = root.extraDirs.slice();
            if (path.length > 0 && path !== primary && list.indexOf(path) < 0) {
                list.push(path);
                root.rememberCount(path);
            }
            root.extraDirs = list;
        }
    }
    WDialog {
        id: removeDirDialog
        objectName: "removeReportDirectoryDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 460
        modal: true
        title: "移除报告目录"
        acceptText: "移除"
        acceptTone: "danger"
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: {
            root.removeExtra(root.pendingRemove);
            root.pendingRemove = "";
        }
        WText {
            width: parent.width
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            text: "该目录包含 " + root.countFor(root.pendingRemove) + " 份报告。移除后仅从报告库中取消汇总，目录中的报告文件不会被删除。"
        }
    }
    FileDialog {
        id: toolFile
        title: "选择 hdc 可执行文件"
        fileMode: FileDialog.OpenFile
        onAccepted: hdc.text = backend.fromFileUrl(selectedFile)
    }
}
