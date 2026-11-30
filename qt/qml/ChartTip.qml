import "Theme.js" as T
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Format.js" as F

Popup {
    id: tip
    popupType: Popup.Item
    property var data: ({})
    property var retained: ({})
    readonly property bool pinned: retained.pinned === true
    property real dragX: 0
    property real dragY: 0
    // Position of the on-screen card at the moment it is pinned. Keeping this
    // avoids a jump when the pinned position is no longer clamped to the plot.
    property real lastHoverX: 0
    property real lastHoverY: 0
    property real pinnedX: 0
    property real pinnedY: 0
    onXChanged: if (!pinned)
        lastHoverX = x
    onYChanged: if (!pinned)
        lastHoverY = y
    onPinnedChanged: {
        if (pinned) {
            pinnedX = lastHoverX;
            pinnedY = lastHoverY;
        } else {
            dragX = 0;
            dragY = 0;
        }
    }
    // A pinned tooltip is cleared by X, Esc, or a press outside it.
    onSourceChanged: if (!source && !retained.pinned)
        retained = ({})
    onDataChanged: {
        if (!source) {
            retained = ({});
            leaveDelay.stop();
            return;
        }
        // Freeze an unpinned hover card while the pointer is reading it. A
        // pin transition must still reach the card even when the pointer
        // happens to remain over it.
        if (tipHover.hovered && visible && data.pinned !== true) {
            leaveDelay.stop();
            return;
        }
        if (data.heading) {
            retained = data;
            leaveDelay.stop();
        } else
            leaveDelay.restart();
    }
    Timer {
        id: leaveDelay
        interval: 220
        onTriggered: {
            // Only transient hover tips dismiss themselves. A pinned tip must
            // survive the pointer entering and then leaving it.
            if (!tipHover.hovered && !tip.pinned)
                tip.retained = ({});
        }
    }
    property Item source: null
    property real alpha: .9
    property bool allowAboveSource: false
    signal toggleRequested()
    signal unpinRequested()
    signal dismissed()
    function topBoundary() {
        if (!source || !parent)
            return 6;
        var top = allowAboveSource ? 6 : Math.max(6, source.mapToItem(parent, 0, 0).y);
        // Miniatures share the scroll viewport's space: a low chart must be
        // able to place its full tooltip above itself instead of clipping rows.
        for (var item = source.parent; item; item = item.parent)
            if (item.clip)
                top = Math.max(top, item.mapToItem(parent, 0, 0).y);
        return top;
    }
    parent: Overlay.overlay
    visible: !!retained.heading && !!source && source.visible
    closePolicy: pinned ? Popup.CloseOnPressOutside : Popup.NoAutoClose
    onVisibleChanged: if (!visible && pinned)
        dismissed()
    modal: false
    focus: false
    padding: 12
    // Keep the card close to the actual row content; a wide card leaves a
    // large empty gap between the category name and its value.
    width: Math.min(parent ? parent.width - 12 : 340, 340)
    height: Math.min(implicitHeight, parent ? parent.height * (allowAboveSource ? 1 : .6) : 500, parent && source ? Math.max(60, parent.height - topBoundary() - 6) : 500)
    implicitHeight: headRow.implicitHeight + table.implicitHeight + 38 + (toggleRow.visible ? toggleRow.height + 8 : 0)
    function hoverX() {
        if (!source || !parent)
            return 0;
        var p = source.mapToItem(parent, retained.x || 0, retained.y || 0);
        var right = Math.min(parent.width - width - 6, p.x + 16);
        var left = Math.max(6, p.x - width - 16);
        var below = Math.min(parent.height - height - 6, p.y + 20);
        // Near the bottom the card is clamped onto the cursor, which makes the
        // chart sample impossible to click. Keep the card on the other side in
        // that case.
        var overlapsY = p.y >= below - 6 && p.y <= below + height + 6;
        var preferred = p.x + width + 22 <= parent.width ? right : left;
        if (overlapsY && p.x >= preferred - 6 && p.x <= preferred + width + 6) {
            var alternate = preferred === right ? left : right;
            if (p.x < alternate - 6 || p.x > alternate + width + 6)
                preferred = alternate;
        }
        return preferred;
    }
    function hoverY() {
        if (!source || !parent)
            return 0;
        var p = source.mapToItem(parent, retained.x || 0, retained.y || 0);
        var top = topBoundary();
        var preferred = p.y - height - 16 > top ? p.y - height - 16 : p.y + 20;
        return Math.max(top, Math.min(parent.height - height - 6, preferred));
    }
    x: {
        if (!source || !parent)
            return 0;
        var base = pinned && pinnedX > 0 ? pinnedX : hoverX();
        var preferred = base + (pinned ? dragX : 0);
        return Math.max(6, Math.min(parent.width - width - 6, preferred));
    }
    y: {
        if (!source || !parent)
            return 0;
        var base = pinned && pinnedY > 0 ? pinnedY : hoverY();
        // A pinned card is a free-floating window; a hover tip stays below the
        // plot header so it never covers the report controls.
        var top = pinned ? 6 : topBoundary();
        var preferred = base + (pinned ? dragY : 0);
        return Math.max(top, Math.min(parent.height - height - 6, preferred));
    }
    background: Rectangle {
        color: Qt.rgba(1, 1, 1, tip.alpha)
        radius: 6
        border.color: T.border
    }
    contentItem: Column {
        spacing: 8
        HoverHandler {
            id: tipHover
            objectName: "tooltipHover"
            blocking: true
            onHoveredChanged: {
                if (hovered)
                    leaveDelay.stop();
                else if (!tip.pinned)
                    leaveDelay.restart();
            }
        }
        RowLayout {
            id: headRow
            objectName: "tooltipHeader"
            width: parent.width
            spacing: 6
            Item {
                id: titleDrag
                Layout.fillWidth: true
                Layout.fillHeight: true
                implicitHeight: head.implicitHeight
                WText {
                    id: head
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: tip.retained.heading || ""
                    font.pixelSize: 12
                    color: T.muted
                    elide: Text.ElideRight
                }
                // Drag by the title area only: the close button keeps its own
                // tap target instead of competing with the drag handler.
                DragHandler {
                    id: tooltipDrag
                    enabled: tip.pinned
                    target: null
                    property real startDragX: 0
                    property real startDragY: 0
                    onActiveChanged: {
                        if (active) {
                            startDragX = tip.dragX;
                            startDragY = tip.dragY;
                        }
                    }
                    onTranslationChanged: {
                        if (active) {
                            tip.dragX = startDragX + activeTranslation.x;
                            tip.dragY = startDragY + activeTranslation.y;
                        }
                    }
                }
                HoverHandler {
                    enabled: tip.pinned
                    cursorShape: tooltipDrag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                }
            }
            WIcon {
                objectName: "unpinTooltip"
                visible: !!tip.retained.pinned
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                name: "CloseOutlined"
                tone: "muted"
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: tip.unpinRequested()
                }
            }
        }
        ScrollView {
            width: parent.width
            height: tip.height - headRow.height - 32 - (toggleRow.visible ? toggleRow.height + 8 : 0)
            clip: true
            Column {
                id: table
                width: parent.width
                spacing: 6
                Repeater {
                    model: tip.retained.items || []
                    MemoryDetailRow {
                        required property var modelData
                        width: table.width
                        detail: modelData
                    }
                }
            }
        }
        Item {
            id: toggleRow
            objectName: "tooltipToggle"
            readonly property bool actionable: (tip.retained.toggle || "").length > 0
            width: parent.width
            height: visible ? 22 : 0
            visible: actionable || (tip.retained.hint || "").length > 0
            WText {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: tip.retained.toggle || tip.retained.hint || ""
                color: toggleRow.actionable ? T.accent : T.muted
                font.pixelSize: 12
                font.weight: toggleRow.actionable ? Font.DemiBold : Font.Normal
            }
            WIcon {
                objectName: "tooltipToggleIcon"
                visible: toggleRow.actionable
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                name: "DownOutlined"
                rotation: (tip.retained.toggle || "").indexOf("收起") === 0 ? 180 : 0
                tone: "accent"
            }
            HoverHandler {
                enabled: toggleRow.actionable
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                enabled: toggleRow.actionable
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: tip.toggleRequested()
            }
        }
    }
}
