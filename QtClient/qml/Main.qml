import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import BiliDownloader 1.0

Window {
    id: root

    width: 1060
    height: 780
    minimumWidth: 400
    minimumHeight: 560
    visible: true
    title: "B站下载器"
    color: cBg

    readonly property color cBg: "#0e1015"
    readonly property color cCard: "#161a22"
    readonly property color cCardSoft: "#12151c"
    readonly property color cInput: "#1d2230"
    readonly property color cBorder: "#252b38"
    readonly property color cText: "#e9ecf4"
    readonly property color cSub: "#8a93a8"
    readonly property color cAccent: "#fb7299"
    readonly property color cAccentDeep: "#e15f85"

    readonly property bool wide: width >= 820

    property var info: null
    property string statusText: "粘贴视频链接或 BV 号，点击解析"
    property bool statusError: false

    ListModel { id: pageModel }

    function formatDuration(seconds) {
        seconds = Math.max(0, Math.floor(seconds || 0));
        var h = Math.floor(seconds / 3600);
        var m = Math.floor((seconds % 3600) / 60);
        var s = seconds % 60;
        var pad = function (n) { return n < 10 ? "0" + n : "" + n; };
        return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : pad(m) + ":" + pad(s);
    }

    function coverUrl(pic) {
        if (!pic) return "";
        return pic.indexOf("//") === 0 ? "https:" + pic : pic;
    }

    function setStatus(text, isError) {
        root.statusText = text;
        root.statusError = !!isError;
    }

    function toast(text) {
        toastText.text = text;
        toastBox.opacity = 1;
        toastTimer.restart();
    }

    function doParse() {
        var text = urlField.text.trim();
        if (text.length === 0) {
            toast("请输入视频链接或 BV 号");
            return;
        }
        setStatus("正在解析视频信息…", false);
        BiliClient.parse(text);
    }

    function applyInfo(data) {
        root.info = data;
        pageModel.clear();
        var list = (data.series && data.series.length > 0) ? data.series : (data.pages || []);
        for (var i = 0; i < list.length; i++) {
            var p = list[i];
            pageModel.append({
                bvid: p.bvid || "",
                cid: p.cid || 0,
                part: p.part || ("P" + (i + 1)),
                duration: p.duration || 0,
                checked: true
            });
        }
        var count = list.length;
        var kind = (data.series && data.series.length > 0) ? "合集" : "分P";
        setStatus("解析成功，共 " + count + " 个" + kind + "，选择后即可开始下载", false);
    }

    function setAllChecked(checked) {
        for (var i = 0; i < pageModel.count; i++)
            pageModel.setProperty(i, "checked", checked);
    }

    Connections {
        target: BiliClient
        function onParsed(data) { root.applyInfo(data); }
        function onFailed(message) {
            root.setStatus(message, true);
            toast(message);
        }
    }

    Timer {
        id: toastTimer
        interval: 2400
        onTriggered: toastBox.opacity = 0
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ================= 顶栏 =================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 60
            color: cCardSoft

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: cBorder
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 12

                Rectangle {
                    width: 32
                    height: 32
                    radius: 10
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#fb7299" }
                        GradientStop { position: 1.0; color: "#ff9db8" }
                    }
                    Text {
                        anchors.centerIn: parent
                        text: "B"
                        color: "#ffffff"
                        font.pixelSize: 19
                        font.bold: true
                    }
                }

                ColumnLayout {
                    spacing: 0
                    Text {
                        text: "B站下载器"
                        color: cText
                        font.pixelSize: 16
                        font.bold: true
                    }
                    Text {
                        text: "Qt 重构版 2.0.0"
                        color: cSub
                        font.pixelSize: 11
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 84
                    height: 30
                    radius: 15
                    color: "#1c2130"
                    border.color: cBorder
                    Text {
                        anchors.centerIn: parent
                        text: BiliClient.busy ? "解析中…" : "在线接口"
                        color: BiliClient.busy ? cAccent : cSub
                        font.pixelSize: 11
                    }
                }
            }
        }

        // ================= 内容 =================
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                width: Math.min(scroll.availableWidth - 32, 1000)
                x: Math.max(16, (scroll.availableWidth - width) / 2)
                spacing: 14

                Item { Layout.preferredHeight: 8 }

                // ---------- 解析卡片 ----------
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: parseCol.implicitHeight + 36
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    ColumnLayout {
                        id: parseCol
                        x: 18
                        y: 18
                        width: parent.width - 36
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Rectangle {
                                Layout.fillWidth: true
                                height: 46
                                radius: 10
                                color: cInput
                                border.color: urlField.activeFocus ? cAccent : cBorder
                                border.width: 1

                                TextField {
                                    id: urlField
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 14
                                    background: null
                                    color: cText
                                    font.pixelSize: 14
                                    placeholderText: "粘贴视频链接 / BV 号 / b23.tv 短链"
                                    placeholderTextColor: cSub
                                    selectByMouse: true
                                    onAccepted: root.doParse()
                                }
                            }

                            Rectangle {
                                width: 96
                                height: 46
                                radius: 10
                                color: BiliClient.busy ? "#3a2a31" : (parseHover.hovered ? cAccentDeep : cAccent)

                                Text {
                                    anchors.centerIn: parent
                                    text: BiliClient.busy ? "解析中…" : "解析"
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                HoverHandler { id: parseHover }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !BiliClient.busy
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.doParse()
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: root.statusText
                            color: root.statusError ? "#ff7b8a" : cSub
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                    }
                }

                // ---------- 视频信息卡片 ----------
                Rectangle {
                    Layout.fillWidth: true
                    visible: root.info !== null
                    Layout.preferredHeight: visible ? infoCol.implicitHeight + 36 : 0
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    ColumnLayout {
                        id: infoCol
                        x: 18
                        y: 18
                        width: parent.width - 36
                        spacing: 16

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14

                            Rectangle {
                                Layout.preferredWidth: root.wide ? 208 : 132
                                Layout.preferredHeight: Layout.preferredWidth * 9 / 16
                                radius: 10
                                color: cInput
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    source: root.info ? root.coverUrl(root.info.pic) : ""
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: true
                                    sourceSize.width: 480
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Text {
                                    Layout.fillWidth: true
                                    text: root.info ? root.info.title : ""
                                    color: cText
                                    font.pixelSize: root.wide ? 17 : 15
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: {
                                        if (!root.info) return "";
                                        var pages = root.info.pages ? root.info.pages.length : 0;
                                        return "UP：" + (root.info.owner || "未知")
                                                + "  ·  " + root.formatDuration(root.info.duration)
                                                + "  ·  共 " + pages + " P";
                                    }
                                    color: cSub
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }

                                RowLayout {
                                    spacing: 8
                                    Rectangle {
                                        width: 56
                                        height: 22
                                        radius: 11
                                        color: "#2a1b22"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "BV 号"
                                            color: cAccent
                                            font.pixelSize: 10
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: root.info ? root.info.bvid : ""
                                        color: cSub
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        // 画质
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: "画质"
                                color: cSub
                                font.pixelSize: 12
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 8

                                Repeater {
                                    model: [
                                        { label: "8K", value: 127, vip: true },
                                        { label: "4K", value: 120, vip: true },
                                        { label: "1080P60", value: 116, vip: true },
                                        { label: "1080P", value: 80, vip: false },
                                        { label: "720P", value: 64, vip: false },
                                        { label: "480P", value: 32, vip: false },
                                        { label: "360P", value: 16, vip: false }
                                    ]

                                    delegate: Rectangle {
                                        width: chipLabel.implicitWidth + 26
                                        height: 32
                                        radius: 16
                                        color: AppSettings.quality === modelData.value ? cAccent : cInput
                                        border.color: AppSettings.quality === modelData.value ? cAccent : cBorder

                                        Text {
                                            id: chipLabel
                                            anchors.centerIn: parent
                                            text: modelData.label + (modelData.vip ? "  VIP" : "")
                                            color: AppSettings.quality === modelData.value ? "#ffffff" : (modelData.vip ? cSub : cText)
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: AppSettings.quality = modelData.value
                                        }
                                    }
                                }
                            }
                        }

                        // 下载类型
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: "下载内容"
                                color: cSub
                                font.pixelSize: 12
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 8

                                Repeater {
                                    model: [
                                        { label: "视频", value: 0 },
                                        { label: "仅音频", value: 1 },
                                        { label: "仅字幕", value: 2 },
                                        { label: "合集打包", value: 3 }
                                    ]

                                    delegate: Rectangle {
                                        width: modeLabel.implicitWidth + 30
                                        height: 32
                                        radius: 16
                                        color: AppSettings.mode === modelData.value ? "#2b2030" : cInput
                                        border.color: AppSettings.mode === modelData.value ? cAccent : cBorder

                                        Text {
                                            id: modeLabel
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: AppSettings.mode === modelData.value ? cAccent : cText
                                            font.pixelSize: 12
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: AppSettings.mode = modelData.value
                                        }
                                    }
                                }
                            }
                        }

                        // 下载按钮
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                width: 132
                                height: 44
                                radius: 12
                                color: downloadHover.hovered ? cAccentDeep : cAccent

                                Text {
                                    anchors.centerIn: parent
                                    text: "开始下载"
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                HoverHandler { id: downloadHover }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.toast("下载能力正在接入，下一步即可使用")
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: "保存到：" + AppSettings.outputDir
                                color: cSub
                                font.pixelSize: 11
                                elide: Text.ElideMiddle
                            }
                        }
                    }
                }

                // ---------- 分P / 合集 ----------
                Rectangle {
                    Layout.fillWidth: true
                    visible: pageModel.count > 1
                    Layout.preferredHeight: visible ? pageCol.implicitHeight + 32 : 0
                    color: cCard
                    radius: 14
                    border.color: cBorder
                    border.width: 1

                    ColumnLayout {
                        id: pageCol
                        x: 16
                        y: 16
                        width: parent.width - 32
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: (root.info && root.info.series && root.info.series.length > 0 ? "合集" : "分P")
                                      + "  ·  共 " + pageModel.count + " 个"
                                color: cText
                                font.pixelSize: 13
                                font.bold: true
                            }

                            Text {
                                text: "全选"
                                color: cAccent
                                font.pixelSize: 12
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.setAllChecked(true)
                                }
                            }

                            Text {
                                text: "清空"
                                color: cSub
                                font.pixelSize: 12
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.setAllChecked(false)
                                }
                            }
                        }

                        ListView {
                            id: pageList
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(pageModel.count * 50, 320)
                            clip: true
                            model: pageModel
                            spacing: 6
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                width: pageList.width
                                height: 44
                                radius: 8
                                color: checked ? "#1f2431" : cCardSoft
                                border.color: checked ? "#3a4152" : "transparent"
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Rectangle {
                                        width: 18
                                        height: 18
                                        radius: 5
                                        color: checked ? cAccent : "transparent"
                                        border.color: checked ? cAccent : "#4a5265"
                                        border.width: 1

                                        Text {
                                            anchors.centerIn: parent
                                            visible: checked
                                            text: "✓"
                                            color: "#ffffff"
                                            font.pixelSize: 11
                                            font.bold: true
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "P" + (index + 1) + "  " + part
                                        color: cText
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        text: root.formatDuration(duration)
                                        color: cSub
                                        font.pixelSize: 11
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pageModel.setProperty(index, "checked", !checked)
                                }
                            }
                        }
                    }
                }

                Item { Layout.preferredHeight: 10 }
            }
        }

        // ================= 底栏 =================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 46
            color: cCardSoft

            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 1
                color: cBorder
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: "保存目录：" + AppSettings.outputDir
                    color: cSub
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }

                Rectangle {
                    width: 78
                    height: 28
                    radius: 14
                    color: openHover.hovered ? "#252b38" : "transparent"
                    border.color: cBorder

                    Text {
                        anchors.centerIn: parent
                        text: "打开目录"
                        color: cSub
                        font.pixelSize: 11
                    }

                    HoverHandler { id: openHover }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: AppSettings.openOutputDir()
                    }
                }
            }
        }
    }

    // ================= 提示浮层 =================
    Rectangle {
        id: toastBox
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 62
        width: Math.min(560, toastText.implicitWidth + 44)
        height: 38
        radius: 19
        color: "#e6242936"
        border.color: "#323a4b"
        opacity: 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: 180 }
        }

        Text {
            id: toastText
            anchors.centerIn: parent
            color: "#ffffff"
            font.pixelSize: 12
        }
    }
}
