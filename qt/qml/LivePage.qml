import QtQuick
import QtQuick.Layouts
import "Format.js" as F
import "Theme.js" as T

ColumnLayout {
    id: root
    objectName: "livePage"
    property bool watch: false
    readonly property var report: backend.live
    readonly property var stats: report.stats
    readonly property bool waiting: backend.sampling && !stats.currentValid
    readonly property real limit: (report.meta.config || {}).maxDurationMs || 0
    spacing: 16
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Column {
            Layout.fillWidth: true
            spacing: 8
            RowLayout {
                width: parent.width
                WText {
                    Layout.fillWidth: true
                    text: root.watch ? "内存监测" : F.title(root.report.meta)
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                }
                WTag {
                    visible: root.waiting || backend.status.state === "stopping"
                    text: root.waiting ? "等待应用" : "正在结束"
                }
            }
            WText {
                width: parent.width
                text: (root.report.meta.appLabel || root.report.meta.bundleName || "") + " · " + ((root.report.meta.device || {}).marketName || backend.target) + " · " + ((root.report.meta.config || {}).intervalMs || 1000) + " ms"
                color: T.muted
                font.pixelSize: 12
            }
        }
        WButton {
            id: saveMonitoringButton
            objectName: "saveMonitoringButton"
            visible: root.watch && root.stats.validCount > 0
            text: "保存并结束"
            hint: "保存本次监测为报告并结束监测"
            enabled: backend.status.state !== "stopping"
            contentItem: RowLayout {
                spacing: 8
                Rectangle {
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    Layout.alignment: Qt.AlignVCenter
                    color: T.successText
                    opacity: saveMonitoringButton.enabled ? 1 : .4
                }
                WText {
                    text: saveMonitoringButton.text
                    font: saveMonitoringButton.font
                    color: saveMonitoringButton.enabled ? T.text : T.disabled
                }
            }
            onClicked: backend.stopSamplingAndSave()
        }
        WButton {
            id: stopButton
            objectName: "stopButton"
            text: root.waiting ? "结束等待" : root.watch ? "结束监测" : "结束录制"
            contentItem: RowLayout {
                spacing: 8
                Rectangle {
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    Layout.alignment: Qt.AlignVCenter
                    color: T.error
                    opacity: stopButton.enabled ? 1 : .4
                }
                WText {
                    text: stopButton.text
                    font: stopButton.font
                    color: stopButton.enabled ? T.text : T.disabled
                }
            }
            enabled: backend.sampling && backend.status.state !== "stopping"
            onClicked: backend.stopSampling()
        }
    }
    WText {
        visible: root.waiting
        text: "在设备上打开应用后开始记录有效数据。"
        color: T.muted
        font.pixelSize: 12
    }
    RowLayout {
        visible: !root.watch && root.limit > 0 && !root.waiting
        Layout.fillWidth: true
        WText {
            text: F.duration(root.stats.durationMs) + " / " + F.duration(root.limit)
            font.pixelSize: 12
        }
        Rectangle {
            Layout.fillWidth: true
            height: 5
            radius: 3
            color: T.border
            Rectangle {
                width: parent.width * Math.min(1, root.stats.durationMs / Math.max(1, root.limit))
                height: 5
                radius: 3
                color: T.focus
            }
        }
        WText {
            text: Math.min(100, Math.round(root.stats.durationMs / Math.max(1, root.limit) * 100)) + "%"
            font.pixelSize: 12
            color: T.muted
        }
    }
    StatCards {
        Layout.fillWidth: true
        values: [
            {
                label: backend.totalIncludesSwap ? "当前 PSS（含 Swap）" : "当前驻留 PSS",
                value: root.waiting ? "—" : F.bytes(root.stats.last)
            },
            {
                label: backend.totalIncludesSwap ? "峰值 PSS（含 Swap）" : "峰值驻留 PSS",
                value: root.stats.validCount ? F.bytes(root.stats.peak) : "—"
            },
            {
                label: backend.totalIncludesSwap ? "最低 PSS（含 Swap）" : "最低驻留 PSS",
                value: root.stats.validCount ? F.bytes(root.stats.min) : "—"
            },
            {
                label: "增长量",
                value: root.stats.validCount ? F.delta(root.stats.growth) : "—",
                memoryDelta: root.stats.validCount ? root.stats.growth : null
            }
        ]
    }
    MemoryChart {
        Layout.fillWidth: true
        Layout.fillHeight: true
        reports: [root.report]
        live: backend.sampling
        title: "内存趋势"
    }
}
