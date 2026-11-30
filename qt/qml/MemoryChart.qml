import "Theme.js" as T
import "Format.js" as F
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Woody.Native

WCard {
    id: chart
    objectName: "memoryChart"
    Layout.minimumHeight: compact ? 80 : 180
    property var reports: []
    property bool live: false
    property bool compact: false
    property bool wheelEnabled: true
    property bool comparison: false
    property string expandedTitle: ""
    property bool controls: true
    property bool legend: true
    property string metric: "Total"
    property string alignment: "start"
    property int selectedIndex: -1
    property real tooltipAlpha: .9
    property var hidden: []
    property var hiddenReports: []
    property bool smooth: false
    property bool points: true
    readonly property bool blockedByDialog: Window.window ? !!Window.window.modalDialogOpen : false
    readonly property bool narrow: width < 1000
    readonly property bool inlineOptions: controls && !narrow
    readonly property bool hasCategories: legend && reports.length === 1
    readonly property var detailReport: hasCategories ? reports[0] : null
    readonly property int detailIndex: detailReport && detailReport.count > 0 ? (selectedIndex >= 0 ? Math.min(selectedIndex, detailReport.count - 1) : detailReport.count - 1) : -1
    readonly property var detailData: {
        // Reading count keeps the default latest point reactive during recording.
        if (!detailReport || detailReport.count === 0)
            return ({});
        // Reading the mode keeps the Total row reactive when it changes.
        var includeSwap = detailReport.totalIncludesSwap;
        return detailReport.sampleDetails(detailIndex);
    }
    function selectPoint(index) {
        if (hasCategories)
            selectedIndex = index;
        pointSelected(index);
    }
    function closePinnedTooltip() {
        plot.unpinTooltip();
        chartTip.retained = ({});
        if (selectedIndex >= 0)
            selectedIndex = -1;
    }
    Shortcut {
        sequence: "Escape"
        enabled: chartTip.retained.pinned === true && !chart.blockedByDialog &&
                 !expanded.opened && !displayOptions.opened && !categoriesPopup.opened
        onActivated: chart.closePinnedTooltip()
    }
    property alias plotItem: plot
    property bool maximized: false
    function openDisplayOptions(button) {
        displayOptions.parent = button;
        displayOptions.open();
    }
    function expandChart() {
        expanded.open();
    }
    signal pointSelected(int index)
    signal restoreRequested
    title: controls ? (expandedTitle || "内存趋势") : ""
    padding: compact ? 4 : 8
    extras: Row {
        visible: chart.controls
        spacing: 8
        Row {
            visible: chart.inlineOptions
            spacing: 10
            WCheck {
                objectName: "inlinePoints"
                text: "采样点"
                checked: chart.points
                onClicked: chart.points = checked
            }
            WCheck {
                objectName: "inlineSmooth"
                text: "平滑曲线"
                checked: chart.smooth
                onClicked: chart.smooth = checked
            }
            WCheck {
                objectName: "inlineTotalSwap"
                text: "Total 含 SwapPss"
                checked: backend.totalIncludesSwap
                onClicked: backend.setTotalIncludesSwap(checked)
            }
        }
        WButton {
            id: categoriesButton
            objectName: "categoriesButton"
            visible: chart.hasCategories && chart.narrow
            text: "分类 (" + (chart.reports.length ? chart.reports[0].categories.length : 0) + ")"
            small: true
            onClicked: categoriesPopup.open()
        }
        WButton {
            id: displayButton
            objectName: "displayOptionsButton"
            text: chart.inlineOptions ? "更多" : "显示选项"
            small: true
            onClicked: displayOptions.open()
        }
        WButton {
            visible: !chart.narrow || chart.live
            text: chart.live && !plot.following ? "跟随最新" : "重置视图"
            small: true
            onClicked: chart.live && !plot.following ? plot.followLatest() : plot.resetView()
        }
        WButton {
            objectName: "maximizeChart"
            iconName: chart.maximized ? "CompressOutlined" : "ExpandOutlined"
            small: true
            hint: chart.maximized ? "还原图表" : "展开图表"
            onClicked: chart.maximized ? chart.restoreRequested() : expanded.open()
        }
    }
    Popup {
        id: displayOptions
        objectName: "displayOptions"
        margins: 8
        parent: displayButton
        x: Math.min(0, parent.width - width)
        y: parent.height + 5
        width: 260
        padding: 16
        focus: true
        background: Rectangle {
            color: "white"
            border.color: T.border
            radius: 6
        }
        Column {
            width: parent.width
            spacing: 14
            WSwitch {
                objectName: "pointsSwitch"
                visible: !chart.inlineOptions
                text: "采样点"
                checked: chart.points
                onClicked: chart.points = checked
            }
            WSwitch {
                objectName: "smoothSwitch"
                visible: !chart.inlineOptions
                text: "平滑曲线"
                checked: chart.smooth
                onClicked: chart.smooth = checked
            }
            Rectangle {
                visible: !chart.inlineOptions
                width: parent.width
                height: 1
                color: T.border
            }
            WCheck {
                objectName: "totalSwapSwitch"
                visible: !chart.inlineOptions
                text: "Total 包含 SwapPss"
                checked: backend.totalIncludesSwap
                onClicked: backend.setTotalIncludesSwap(checked)
            }
            WText {
                visible: !chart.inlineOptions
                width: parent.width
                text: backend.totalIncludesSwap ? "Total = PSS + SwapPss，包含已换出内存。" : "Total = 驻留 PSS，不包含 SwapPss。"
                color: T.muted
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
            Rectangle {
                visible: !chart.inlineOptions
                width: parent.width
                height: 1
                color: T.border
            }
            RowLayout {
                width: parent.width
                WText {
                    text: "悬浮框透明度"
                    font.pixelSize: 12
                    Layout.fillWidth: true
                }
                WText {
                    text: Math.round(chart.tooltipAlpha * 100) + "%"
                    font.pixelSize: 12
                    color: T.muted
                }
            }
            WSlider {
                objectName: "tooltipOpacity"
                width: parent.width
                from: .3
                to: 1
                value: chart.tooltipAlpha
                onMoved: chart.tooltipAlpha = value
            }
            WButton {
                visible: chart.narrow
                width: parent.width
                small: true
                text: "重置视图"
                onClicked: {
                    plot.resetView();
                    displayOptions.close();
                }
            }
        }
    }
    Component {
        id: categoryList
        ScrollView {
            id: categoryScroll
            clip: true
            Column {
                width: categoryScroll.availableWidth
                spacing: 6
                RowLayout {
                    width: parent.width
                    spacing: 6
                    WButton {
                        objectName: "selectAllCategories"
                        text: "全选"
                        small: true
                        tone: "quiet"
                        onClicked: chart.hidden = []
                    }
                    WButton {
                        objectName: "deselectAllCategories"
                        text: "全不选"
                        small: true
                        tone: "quiet"
                        onClicked: chart.hidden = (chart.detailData.items || []).map(function (item) {
                            return item.name;
                        })
                    }

                }
                Repeater {
                    model: chart.detailData.items || []
                    RowLayout {
                        id: categoryRow
                        required property var modelData
                        width: parent.width
                        spacing: 8
                        WCheck {
                            objectName: "category-" + categoryRow.modelData.name
                            Accessible.name: categoryRow.modelData.name
                            checked: chart.hidden.indexOf(categoryRow.modelData.name) < 0
                            onClicked: {
                                var a = chart.hidden.slice(), i = a.indexOf(categoryRow.modelData.name);
                                if (i < 0)
                                    a.push(categoryRow.modelData.name);
                                else
                                    a.splice(i, 1);
                                chart.hidden = a;
                            }
                        }
                        // The category panel is a compact legend and visibility
                        // switch; numeric values live in the hover tooltip.
                        Rectangle {
                            Layout.preferredWidth: 8
                            Layout.preferredHeight: 8
                            Layout.alignment: Qt.AlignVCenter
                            radius: 1
                            color: categoryRow.modelData.color
                        }
                        WText {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignVCenter
                            text: categoryRow.modelData.label || F.categoryName(categoryRow.modelData.name)
                            font.pixelSize: 12
                            font.bold: categoryRow.modelData.name === "Total"
                            elide: Text.ElideRight
                        }
                        HoverHandler {
                            onHoveredChanged: plot.highlight = hovered ? categoryRow.modelData.name : ""
                        }
                    }
                }
            }
        }
    }
    Popup {
        id: categoriesPopup
        objectName: "categoriesPopup"
        margins: 8
        parent: categoriesButton
        x: Math.min(0, categoriesButton.width - width)
        y: categoriesButton.height + 5
        width: Math.min(300, chart.Window.window ? chart.Window.window.width - 24 : 300)
        height: Math.min(360, chart.height - 8)
        padding: 14
        focus: true
        background: Rectangle {
            color: "white"
            border.color: T.border
            radius: 6
        }
        Loader {
            anchors.fill: parent
            sourceComponent: categoryList
        }
    }
    RowLayout {
        anchors.fill: parent
        spacing: 0
        MemoryPlot {
            id: plot
            objectName: "memoryPlot"
            Layout.fillWidth: true
            Layout.fillHeight: true
            reports: chart.reports
            live: chart.live
            compact: chart.compact
            wheelEnabled: chart.wheelEnabled
            comparison: chart.comparison
            metric: chart.metric
            alignment: chart.alignment
            selectedIndex: chart.hasCategories ? chart.detailIndex : chart.selectedIndex
            smooth: chart.smooth
            points: chart.points
            hiddenCategories: chart.hidden
            hiddenReports: chart.hiddenReports
            // Move the cursor in the scene graph without repainting/uploading the chart texture.
            Column {
                visible: plot.hoverX >= 0
                x: plot.hoverX
                y: 30
                spacing: 3
                Repeater {
                    model: Math.max(0, Math.floor((plot.height - (chart.compact ? 92 : 114)) / 6))
                    Rectangle {
                        width: 1
                        height: 3
                        color: T.muted
                    }
                }
            }
            onPointSelected: function (index) {
                chart.selectPoint(index);
            }
            onTooltipUnpinned: chartTip.retained = ({})
        }
        Rectangle {
            visible: chart.hasCategories && !chart.narrow
            width: 1
            Layout.fillHeight: true
            color: T.border
        }
        Loader {
            objectName: "categoryPanel"
            visible: chart.hasCategories && !chart.narrow
            active: visible
            Layout.preferredWidth: 200
            Layout.fillHeight: true
            Layout.leftMargin: visible ? 12 : 0
            sourceComponent: categoryList
        }
    }

    ChartTip {
        id: chartTip
        objectName: "chartTip"
        allowAboveSource: chart.compact
        data: plot.tooltip
        source: !chart.visible || chart.blockedByDialog || expanded.opened || displayOptions.opened || categoriesPopup.opened ? null : plot
        alpha: chart.tooltipAlpha
        onToggleRequested: {
            plot.toggleTooltipDetails();
            // The tooltip freezes while hovered; refresh it explicitly after
            // the user toggles the category list.
            chartTip.retained = plot.tooltip;
        }
        onUnpinRequested: chart.closePinnedTooltip()
        onDismissed: {
            plot.noteOutsideDismiss();
            plot.unpinTooltip();
            chartTip.retained = ({});
        }
    }
    TapHandler {
        enabled: chartTip.retained.pinned === true
        onTapped: function (eventPoint, button) {
            var p = eventPoint.scenePosition;
            var tl = chartTip.mapToItem(null, 0, 0);
            if (p.x >= tl.x && p.x <= tl.x + chartTip.width &&
                p.y >= tl.y && p.y <= tl.y + chartTip.height)
                return;
            plot.noteOutsideDismiss();
            plot.unpinTooltip();
            chartTip.retained = ({});
        }
    }
    Popup {
        id: expanded
        objectName: "expandedChart"
        popupType: Popup.Item
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? parent.width - 20 : 800
        height: parent ? parent.height - 20 : 600
        modal: true
        focus: true
        padding: 0
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            color: "white"
            radius: 8
        }
        onOpened: contentItem.forceActiveFocus()
        onAboutToHide: {
            if (!expandedLoader.item)
                return;
            if (chart.hasCategories)
                chart.selectedIndex = expandedLoader.item.selectedIndex;
            chart.hidden = expandedLoader.item.hidden;
            chart.points = expandedLoader.item.points;
            chart.smooth = expandedLoader.item.smooth;
            chart.tooltipAlpha = expandedLoader.item.tooltipAlpha;
            // Keep the window the user chose in the expanded chart, including
            // its width when it stays attached to the newest sample.
            plot.setRange(expandedLoader.item.plotItem.rangeStart, expandedLoader.item.plotItem.rangeEnd);
        }
        contentItem: Item {
            focus: true
            Keys.onEscapePressed: function (event) {
                expanded.close();
                event.accepted = true;
            }
            Loader {
                id: expandedLoader
                anchors.fill: parent
                active: expanded.opened
                source: active ? Qt.resolvedUrl("MemoryChart.qml") : ""
                onLoaded: {
                    item.reports = Qt.binding(function () {
                        return chart.reports;
                    });
                    item.live = Qt.binding(function () {
                        return chart.live;
                    });
                    item.comparison = chart.comparison;
                    item.expandedTitle = chart.expandedTitle;
                    item.metric = chart.metric;
                    item.alignment = chart.alignment;
                    item.legend = chart.legend;
                    item.hidden = chart.hidden;
                    item.hiddenReports = chart.hiddenReports;
                    item.points = chart.points;
                    item.smooth = chart.smooth;
                    item.maximized = true;
                    item.tooltipAlpha = chart.tooltipAlpha;
                    item.selectedIndex = Qt.binding(function () {
                        return chart.selectedIndex;
                    });
                    // Open with the same window as the inline chart, including
                    // the width chosen while following the newest sample.
                    item.plotItem.setRange(plot.rangeStart, plot.rangeEnd);
                    item.restoreRequested.connect(function () {
                        expanded.close();
                    });
                    item.pointSelected.connect(function (index) {
                        chart.selectPoint(index);
                    });
                }
            }
        }
    }
}
